#include "ptysession.hpp"
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <vector>

#include <fcntl.h>
#include <qbytearray.h>
#include <qfile.h>
#include <qlogging.h>
#include <qloggingcategory.h>
#include <qobject.h>
#include <qsocketnotifier.h>
#include <qstring.h>
#include <qthread.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "../core/logcat.hpp"

namespace qs::terminal {

namespace {
QS_LOGGING_CATEGORY(logPty, "quickshell.terminal.pty", QtWarningMsg);

constexpr qsizetype READ_CHUNK = 64 * 1024;
constexpr qsizetype READ_BUDGET = 1024 * 1024;
constexpr int HANGUP_WAIT_STEPS = 10;
constexpr unsigned long HANGUP_WAIT_STEP_MS = 10;

winsize toWinsize(GridSize size) {
	return winsize {
	    .ws_row = size.rows,
	    .ws_col = size.columns,
	    .ws_xpixel = static_cast<unsigned short>(size.columns * size.cellWidth),
	    .ws_ypixel = static_cast<unsigned short>(size.rows * size.cellHeight),
	};
}

std::vector<char*> pointers(std::vector<QByteArray>& strings) {
	auto result = std::vector<char*>();
	result.reserve(strings.size() + 1);
	for (auto& string: strings) result.push_back(string.data());
	result.push_back(nullptr);
	return result;
}

int exitCode(int status) {
	if (WIFEXITED(status)) return WEXITSTATUS(status);
	if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
	return -1;
}

// Runs in the forked child, so only async-signal-safe calls are allowed.
[[noreturn]] void execShell(const char* slavePath, const char* workdir, char** argv, char** envp) {
	sigset_t mask;
	sigemptyset(&mask);
	sigprocmask(SIG_SETMASK, &mask, nullptr);
	for (int sig = 1; sig < NSIG; ++sig) signal(sig, SIG_DFL); // NOLINT

	setsid();
	auto slave = open(slavePath, O_RDWR); // NOLINT
	if (slave < 0) _exit(127);
	ioctl(slave, TIOCSCTTY, 0); // NOLINT

	dup2(slave, STDIN_FILENO);
	dup2(slave, STDOUT_FILENO);
	dup2(slave, STDERR_FILENO);
	if (slave > STDERR_FILENO) close(slave);
	close_range(STDERR_FILENO + 1, ~0U, 0);

	if (workdir[0] != '\0' && chdir(workdir) != 0) chdir("/");

	execve(argv[0], argv, envp);
	_exit(127);
}

} // namespace

PtySession::PtySession(QObject* parent): QObject(parent) {}

PtySession::~PtySession() { this->terminate(); }

bool PtySession::start(const ShellCommand& command, const QString& workingDirectory, GridSize size) {
	if (this->running()) return false;

	this->master = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
	if (this->master < 0 || grantpt(this->master) != 0 || unlockpt(this->master) != 0) {
		qCWarning(logPty) << "Could not open a pty:" << qt_error_string(errno);
		this->closeMaster();
		return false;
	}

	auto slavePath = std::array<char, 128>();
	if (ptsname_r(this->master, slavePath.data(), slavePath.size()) != 0) {
		qCWarning(logPty) << "Could not name the pty:" << qt_error_string(errno);
		this->closeMaster();
		return false;
	}

	termios attrs {};
	if (tcgetattr(this->master, &attrs) == 0) {
		attrs.c_iflag |= IUTF8;
		tcsetattr(this->master, TCSANOW, &attrs);
	}
	auto ws = toWinsize(size);
	ioctl(this->master, TIOCSWINSZ, &ws); // NOLINT
	fcntl(this->master, F_SETFL, fcntl(this->master, F_GETFL) | O_NONBLOCK); // NOLINT

	auto args = std::vector<QByteArray> {QFile::encodeName(command.program)};
	for (const auto& arg: command.arguments) args.push_back(arg.toLocal8Bit());
	auto env = std::vector<QByteArray>();
	for (const auto& entry: command.environment.toStringList()) env.push_back(entry.toLocal8Bit());
	auto workdir = QFile::encodeName(workingDirectory);
	auto argv = pointers(args);
	auto envp = pointers(env);

	this->pid = fork();
	if (this->pid < 0) {
		qCWarning(logPty) << "Could not fork the shell:" << qt_error_string(errno);
		this->pid = 0;
		this->closeMaster();
		return false;
	}
	if (this->pid == 0) execShell(slavePath.data(), workdir.constData(), argv.data(), envp.data());

	this->pidfd = static_cast<int>(syscall(SYS_pidfd_open, this->pid, 0));
	if (this->pidfd >= 0) {
		fcntl(this->pidfd, F_SETFD, FD_CLOEXEC); // NOLINT
		this->exitNotifier = new QSocketNotifier(this->pidfd, QSocketNotifier::Read, this);
		QObject::connect(this->exitNotifier, &QSocketNotifier::activated, this, &PtySession::onExited);
	}

	this->readNotifier = new QSocketNotifier(this->master, QSocketNotifier::Read, this);
	QObject::connect(this->readNotifier, &QSocketNotifier::activated, this, &PtySession::onReadable);
	this->writeNotifier = new QSocketNotifier(this->master, QSocketNotifier::Write, this);
	this->writeNotifier->setEnabled(false);
	QObject::connect(this->writeNotifier, &QSocketNotifier::activated, this, &PtySession::onWritable);
	return true;
}

void PtySession::write(const QByteArray& data) {
	if (this->master < 0 || data.isEmpty()) return;

	this->pending.append(data);
	this->onWritable();
}

void PtySession::resize(GridSize size) {
	if (this->master < 0 || size.columns == 0 || size.rows == 0) return;

	auto ws = toWinsize(size);
	ioctl(this->master, TIOCSWINSZ, &ws); // NOLINT
}

bool PtySession::shellInForeground() const {
	if (this->master < 0) return false;
	return tcgetpgrp(this->master) == this->pid;
}

void PtySession::terminate() {
	if (!this->running()) {
		this->closeMaster();
		return;
	}

	kill(-this->pid, SIGHUP);
	this->closeMaster();
	this->reap(true);
}

void PtySession::onReadable() {
	auto data = QByteArray();
	auto chunk = std::array<char, READ_CHUNK>();

	while (data.size() < READ_BUDGET) {
		auto count = read(this->master, chunk.data(), chunk.size());
		if (count > 0) {
			data.append(chunk.data(), count);
			continue;
		}
		if (count < 0 && errno == EINTR) continue;
		if (count < 0 && errno == EAGAIN) break;

		// EIO or EOF: every slave fd is closed, the shell is gone or going.
		if (this->readNotifier) this->readNotifier->setEnabled(false);
		if (this->pidfd < 0) QMetaObject::invokeMethod(this, &PtySession::onExited, Qt::QueuedConnection);
		break;
	}

	if (!data.isEmpty()) emit this->received(data);
}

void PtySession::onWritable() {
	while (!this->pending.isEmpty()) {
		auto count = ::write(this->master, this->pending.constData(), this->pending.size());
		if (count > 0) {
			this->pending.remove(0, count);
			continue;
		}
		if (count < 0 && errno == EINTR) continue;
		if (count < 0 && errno != EAGAIN) {
			qCWarning(logPty) << "Could not write to the pty:" << qt_error_string(errno);
			this->pending.clear();
		}
		break;
	}

	if (this->writeNotifier) this->writeNotifier->setEnabled(!this->pending.isEmpty());
}

void PtySession::onExited() {
	if (!this->running()) return;
	if (this->master >= 0) this->onReadable();
	this->reap(this->pidfd < 0);
}

void PtySession::reap(bool block) {
	auto status = 0;
	auto result = waitpid(this->pid, &status, WNOHANG);

	for (auto step = 0; block && result == 0 && step < HANGUP_WAIT_STEPS; ++step) {
		QThread::msleep(HANGUP_WAIT_STEP_MS);
		result = waitpid(this->pid, &status, WNOHANG);
	}
	if (block && result == 0) {
		kill(-this->pid, SIGKILL);
		kill(this->pid, SIGKILL);
		result = waitpid(this->pid, &status, 0);
	}
	if (result == 0) return;

	this->pid = 0;
	delete this->exitNotifier;
	if (this->pidfd >= 0) close(this->pidfd);
	this->pidfd = -1;
	this->closeMaster();
	emit this->finished(result > 0 ? exitCode(status) : -1);
}

void PtySession::closeMaster() {
	delete this->readNotifier;
	delete this->writeNotifier;
	this->pending.clear();
	if (this->master >= 0) close(this->master);
	this->master = -1;
}

} // namespace qs::terminal
