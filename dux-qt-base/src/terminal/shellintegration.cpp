#include "shellintegration.hpp"

#include <qbytearray.h>
#include <qdir.h>
#include <qfileinfo.h>
#include <qprocess.h>
#include <qstandardpaths.h>
#include <qstring.h>
#include <qstringlist.h>
#include <qurl.h>

namespace qs::terminal {

namespace {

const QString DEFAULT_DATA_DIRS = QStringLiteral("/usr/local/share:/usr/share");

QString executable(const QString& candidate) {
	if (candidate.isEmpty()) return {};

	auto path = QDir::isAbsolutePath(candidate) ? candidate : QStandardPaths::findExecutable(candidate);
	if (path.isEmpty()) return {};

	auto info = QFileInfo(path);
	return info.isFile() && info.isExecutable() ? path : QString();
}

QStringList dataDirs(const QProcessEnvironment& env) {
	auto dirs = env.value(QStringLiteral("XDG_DATA_DIRS"));
	if (dirs.isEmpty()) dirs = DEFAULT_DATA_DIRS;
	return dirs.split(QLatin1Char(':'), Qt::SkipEmptyParts);
}

void injectBash(ShellCommand& cmd, const QString& integrationDir, const QString& home) {
	auto script = integrationDir + QStringLiteral("/bash/ghostty.bash");
	if (!QFileInfo::exists(script)) return;

	auto& env = cmd.environment;
	if (env.contains(QStringLiteral("ENV"))) {
		env.insert(QStringLiteral("GHOSTTY_BASH_ENV"), env.value(QStringLiteral("ENV")));
	}
	env.insert(QStringLiteral("ENV"), script);
	env.insert(QStringLiteral("GHOSTTY_BASH_INJECT"), QStringLiteral("1"));

	// POSIX mode defaults HISTFILE to ~/.sh_history; the script unexports this again.
	if (!env.contains(QStringLiteral("HISTFILE")) && !home.isEmpty()) {
		env.insert(QStringLiteral("HISTFILE"), home + QStringLiteral("/.bash_history"));
		env.insert(QStringLiteral("GHOSTTY_BASH_UNEXPORT_HISTFILE"), QStringLiteral("1"));
	}

	cmd.arguments = {QStringLiteral("--posix")};
	cmd.integrated = true;
}

void injectZsh(ShellCommand& cmd, const QString& integrationDir) {
	auto dir = integrationDir + QStringLiteral("/zsh");
	if (!QFileInfo(dir).isDir()) return;

	auto& env = cmd.environment;
	if (env.contains(QStringLiteral("ZDOTDIR"))) {
		env.insert(QStringLiteral("GHOSTTY_ZSH_ZDOTDIR"), env.value(QStringLiteral("ZDOTDIR")));
	}
	env.insert(QStringLiteral("ZDOTDIR"), dir);
	cmd.integrated = true;
}

void injectFish(ShellCommand& cmd, const QString& integrationDir) {
	if (!QFileInfo(integrationDir + QStringLiteral("/fish")).isDir()) return;

	auto& env = cmd.environment;
	auto dirs = env.value(QStringLiteral("XDG_DATA_DIRS"));
	if (dirs.isEmpty()) dirs = DEFAULT_DATA_DIRS;
	env.insert(QStringLiteral("GHOSTTY_SHELL_INTEGRATION_XDG_DIR"), integrationDir);
	env.insert(QStringLiteral("XDG_DATA_DIRS"), integrationDir + QLatin1Char(':') + dirs);
	cmd.integrated = true;
}

QString singleQuoted(const QString& path) {
	auto quoted = path;
	quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
	return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

QString fishQuoted(const QString& path) {
	auto quoted = path;
	quoted.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
	quoted.replace(QLatin1Char('\''), QStringLiteral("\\'"));
	return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

} // namespace

ShellKind shellKind(const QString& program) {
	auto name = QFileInfo(program).fileName();
	if (name == QStringLiteral("bash")) return ShellKind::Bash;
	if (name == QStringLiteral("zsh")) return ShellKind::Zsh;
	if (name == QStringLiteral("fish")) return ShellKind::Fish;
	return ShellKind::Other;
}

QString resolveShell(const QString& preferred, const QString& accountShell, const QString& envShell) {
	for (const auto& candidate:
	     {preferred, accountShell, envShell, QStringLiteral("/bin/bash"), QStringLiteral("/bin/sh")})
	{
		auto path = executable(candidate);
		if (!path.isEmpty()) return path;
	}
	return QStringLiteral("/bin/sh");
}

QString findIntegrationDir(const QProcessEnvironment& env) {
	auto resources = env.value(QStringLiteral("GHOSTTY_RESOURCES_DIR"));
	if (!resources.isEmpty()) {
		auto dir = resources + QStringLiteral("/shell-integration");
		if (QFileInfo(dir).isDir()) return dir;
	}

	for (const auto& base: dataDirs(env)) {
		auto dir = base + QStringLiteral("/ghostty/shell-integration");
		if (QFileInfo(dir).isDir()) return dir;
	}
	return {};
}

QString terminalName(const QProcessEnvironment& env) {
	auto dirs = env.value(QStringLiteral("TERMINFO_DIRS")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
	auto home = env.value(QStringLiteral("HOME"));
	if (!home.isEmpty()) dirs.prepend(home + QStringLiteral("/.terminfo"));
	for (const auto& base: dataDirs(env)) dirs.append(base + QStringLiteral("/terminfo"));
	dirs.append(QStringLiteral("/usr/share/terminfo"));

	for (const auto& dir: dirs) {
		if (QFileInfo::exists(dir + QStringLiteral("/x/xterm-ghostty"))) return QStringLiteral("xterm-ghostty");
	}
	return QStringLiteral("xterm-256color");
}

ShellCommand shellCommand(
    const QString& program,
    QProcessEnvironment env,
    const QString& integrationDir,
    const QString& term,
    const QString& home,
    bool cursorBlink
) {
	env.insert(QStringLiteral("TERM"), term);
	env.insert(QStringLiteral("COLORTERM"), QStringLiteral("truecolor"));
	env.remove(QStringLiteral("TERM_PROGRAM"));
	env.remove(QStringLiteral("TERM_PROGRAM_VERSION"));

	auto cmd = ShellCommand {.program = program, .arguments = {}, .environment = env};
	if (integrationDir.isEmpty()) return cmd;

	switch (shellKind(program)) {
	case ShellKind::Bash: injectBash(cmd, integrationDir, home); break;
	case ShellKind::Zsh: injectZsh(cmd, integrationDir); break;
	case ShellKind::Fish: injectFish(cmd, integrationDir); break;
	case ShellKind::Other: break;
	}

	if (cmd.integrated) {
		auto cursor = cursorBlink ? QStringLiteral("cursor:blink") : QStringLiteral("cursor:steady");
		cmd.environment.insert(QStringLiteral("GHOSTTY_SHELL_FEATURES"), cursor + QStringLiteral(",sudo,title"));
	}
	return cmd;
}

QString pathFromPwdReport(const QString& report, const QString& localHost) {
	auto decode = false;
	QStringView rest;

	if (report.startsWith(QStringLiteral("file://"))) {
		rest = QStringView(report).mid(7);
		decode = true;
	} else if (report.startsWith(QStringLiteral("kitty-shell-cwd://"))) {
		rest = QStringView(report).mid(18);
	} else if (report.startsWith(QLatin1Char('/'))) {
		return report;
	} else {
		return {};
	}

	auto slash = rest.indexOf(QLatin1Char('/'));
	if (slash < 0) return {};

	auto host = rest.left(slash);
	if (!host.isEmpty() && host != QStringLiteral("localhost") && host != localHost) return {};

	auto path = rest.mid(slash).toString();
	return decode ? QUrl::fromPercentEncoding(path.toUtf8()) : path;
}

QByteArray cdCommand(ShellKind kind, const QString& path) {
	if (!QDir::isAbsolutePath(path)) return {};
	for (auto ch: path) {
		if (ch.unicode() < 0x20 || ch.unicode() == 0x7f) return {};
	}

	auto quoted = kind == ShellKind::Fish ? fishQuoted(path) : singleQuoted(path);
	return (QStringLiteral(" cd ") + quoted + QLatin1Char('\r')).toUtf8();
}

} // namespace qs::terminal
