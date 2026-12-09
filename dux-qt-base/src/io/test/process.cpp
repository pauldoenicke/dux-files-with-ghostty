#include "process.hpp"

#include <qlist.h>
#include <qsignalspy.h>
#include <qstring.h>
#include <qsystemdetection.h>
#include <qtest.h>
#include <qtestcase.h>
#include <qtypes.h>

#include "../process.hpp"

namespace {
QList<QString> exitCommand() {
#ifdef Q_OS_WIN
	return {"cmd", "/c", "exit"};
#else
	return {"true"};
#endif
}

QList<QString> waitCommand() {
#ifdef Q_OS_WIN
	return {"ping", "-n", "30", "127.0.0.1"};
#else
	return {"sleep", "30"};
#endif
}

// QProcess emits started() from inside start() on windows and from the event loop elsewhere.
bool waitForStarts(QSignalSpy& spy, qsizetype count) {
	return spy.count() == count || spy.wait(100);
}
} // namespace

void TestProcess::startAfterReload() {
	auto process = Process();
	auto startedSpy = QSignalSpy(&process, &Process::started);
	auto exitedSpy = QSignalSpy(&process, &Process::exited);

	process.setCommand(exitCommand());
	process.setRunning(true);

	QVERIFY(!process.isRunning());
	QCOMPARE(startedSpy.count(), 0);

	process.postReload();

	QVERIFY(process.isRunning());
	QVERIFY(waitForStarts(startedSpy, 1));
}

void TestProcess::testExec() {
	auto process = Process();
	auto startedSpy = QSignalSpy(&process, &Process::started);
	auto exitedSpy = QSignalSpy(&process, &Process::exited);

	process.postReload();

	process.setCommand(waitCommand());
	process.setRunning(true);

	QVERIFY(process.isRunning());
	QVERIFY(waitForStarts(startedSpy, 1));

	process.exec(exitCommand());

	QVERIFY(exitedSpy.wait(100));
	QVERIFY(waitForStarts(startedSpy, 2));
	QVERIFY(process.isRunning());
}

QTEST_MAIN(TestProcess);
