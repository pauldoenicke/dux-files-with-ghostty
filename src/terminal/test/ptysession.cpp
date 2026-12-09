#include "ptysession.hpp"

#include <csignal>

#include <qbytearray.h>
#include <qprocess.h>
#include <qsignalspy.h>
#include <qstring.h>
#include <qtemporarydir.h>
#include <qtest.h>
#include <qtestcase.h>

#include "../ptysession.hpp"
#include "../shellintegration.hpp"

using namespace qs::terminal;

namespace {

constexpr GridSize GRID {.columns = 80, .rows = 24, .cellWidth = 8, .cellHeight = 16};

ShellCommand script(const QString& body) {
	return ShellCommand {
	    .program = QStringLiteral("/bin/sh"),
	    .arguments = {QStringLiteral("-c"), body},
	    .environment = QProcessEnvironment::systemEnvironment(),
	    .integrated = false,
	};
}

QByteArray collect(PtySession& session, QSignalSpy& finished) {
	auto output = QByteArray();
	QObject::connect(&session, &PtySession::received, [&](const QByteArray& data) { output.append(data); });
	finished.wait(5000);
	return output;
}

} // namespace

void TestPtySession::reportsOutputAndExit() {
	auto session = PtySession();
	auto finished = QSignalSpy(&session, &PtySession::finished);
	QVERIFY(session.start(script("printf ready; exit 3"), QString(), GRID));

	auto output = collect(session, finished);

	QCOMPARE(finished.count(), 1);
	QCOMPARE(finished.at(0).at(0).toInt(), 3);
	QVERIFY(output.contains("ready"));
	QVERIFY(!session.running());
}

void TestPtySession::forwardsInput() {
	auto session = PtySession();
	auto finished = QSignalSpy(&session, &PtySession::finished);
	QVERIFY(session.start(script("stty -echo; read line; printf '[%s]' \"$line\""), QString(), GRID));

	session.write("hello pty\r");
	auto output = collect(session, finished);

	QVERIFY2(output.contains("[hello pty]"), output.constData());
}

void TestPtySession::appliesWindowSize() {
	auto session = PtySession();
	auto finished = QSignalSpy(&session, &PtySession::finished);
	QVERIFY(session.start(script("read _; stty size"), QString(), GRID));

	session.resize(GridSize {.columns = 100, .rows = 30, .cellWidth = 8, .cellHeight = 16});
	session.write("\r");
	auto output = collect(session, finished);

	QVERIFY2(output.contains("30 100"), output.constData());
}

void TestPtySession::startsInDirectory() {
	auto dir = QTemporaryDir();
	auto session = PtySession();
	auto finished = QSignalSpy(&session, &PtySession::finished);
	QVERIFY(session.start(script("pwd -P"), dir.path(), GRID));

	auto output = collect(session, finished);

	QVERIFY2(output.contains(dir.path().toUtf8()), output.constData());
}

void TestPtySession::terminateReapsShell() {
	auto session = PtySession();
	auto finished = QSignalSpy(&session, &PtySession::finished);
	QVERIFY(session.start(script("trap '' HUP; sleep 30"), QString(), GRID));
	QVERIFY(session.running());

	session.terminate();

	QVERIFY(!session.running());
	QCOMPARE(finished.count(), 1);
}

QTEST_GUILESS_MAIN(TestPtySession);
