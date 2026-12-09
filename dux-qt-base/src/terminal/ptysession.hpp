#pragma once

#include <qbytearray.h>
#include <qobject.h>
#include <qpointer.h>
#include <qsocketnotifier.h>
#include <qstring.h>
#include <qtmetamacros.h>
#include <qtypes.h>
#include <sys/types.h>

#include "shellintegration.hpp"

namespace qs::terminal {

struct GridSize {
	quint16 columns = 0;
	quint16 rows = 0;
	quint16 cellWidth = 0;
	quint16 cellHeight = 0;
};

// A shell on its own pty, in its own session. Exits are watched through a pidfd, so the
// session never needs a SIGCHLD handler and always reaps its child.
class PtySession: public QObject {
	Q_OBJECT;

public:
	explicit PtySession(QObject* parent = nullptr);
	~PtySession() override;
	Q_DISABLE_COPY_MOVE(PtySession);

	bool start(const ShellCommand& command, const QString& workingDirectory, GridSize size);
	void write(const QByteArray& data);
	void resize(GridSize size);
	void terminate();

	[[nodiscard]] bool running() const { return this->pid > 0; }
	// True when no job holds the terminal, so input reaches the shell itself.
	[[nodiscard]] bool shellInForeground() const;

signals:
	void received(const QByteArray& data);
	void finished(int exitCode);

private slots:
	void onReadable();
	void onWritable();
	void onExited();

private:
	void closeMaster();
	void reap(bool block);

	int master = -1;
	int pidfd = -1;
	pid_t pid = 0;
	QByteArray pending;
	QPointer<QSocketNotifier> readNotifier;
	QPointer<QSocketNotifier> writeNotifier;
	QPointer<QSocketNotifier> exitNotifier;
};

} // namespace qs::terminal
