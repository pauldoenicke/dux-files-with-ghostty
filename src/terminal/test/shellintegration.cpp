#include "shellintegration.hpp"

#include <qbytearray.h>
#include <qdir.h>
#include <qfile.h>
#include <qprocess.h>
#include <qstring.h>
#include <qstringlist.h>
#include <qtemporarydir.h>
#include <qtest.h>
#include <qtestcase.h>

#include "../shellintegration.hpp"

using namespace qs::terminal;

namespace {

QString makeExecutable(const QString& path) {
	auto file = QFile(path);
	if (!file.open(QIODevice::WriteOnly)) return {};
	file.write("#!/bin/sh\n");
	file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
	return path;
}

QString makeIntegrationDir(const QTemporaryDir& root) {
	auto dir = QDir(root.path());
	dir.mkpath(QStringLiteral("shell-integration/bash"));
	dir.mkpath(QStringLiteral("shell-integration/zsh"));
	dir.mkpath(QStringLiteral("shell-integration/fish"));
	auto script = QFile(dir.filePath(QStringLiteral("shell-integration/bash/ghostty.bash")));
	if (!script.open(QIODevice::WriteOnly)) return {};
	return dir.filePath(QStringLiteral("shell-integration"));
}

} // namespace

void TestShellIntegration::pwdReports_data() {
	QTest::addColumn<QString>("report");
	QTest::addColumn<QString>("path");

	QTest::newRow("kitty raw") << "kitty-shell-cwd://box/home/me/My Files" << "/home/me/My Files";
	QTest::newRow("file encoded") << "file://box/home/me/My%20Files/%C3%A4" << "/home/me/My Files/ä";
	QTest::newRow("no host") << "file:///tmp" << "/tmp";
	QTest::newRow("localhost") << "file://localhost/tmp" << "/tmp";
	QTest::newRow("remote host") << "file://server/srv" << "";
	QTest::newRow("bare path") << "/var/log" << "/var/log";
	QTest::newRow("no path") << "file://box" << "";
	QTest::newRow("other scheme") << "https://box/tmp" << "";
	QTest::newRow("empty") << "" << "";
}

void TestShellIntegration::pwdReports() {
	QFETCH(QString, report);
	QFETCH(QString, path);
	QCOMPARE(pathFromPwdReport(report, QStringLiteral("box")), path);
}

void TestShellIntegration::cdCommands_data() {
	QTest::addColumn<int>("kind");
	QTest::addColumn<QString>("path");
	QTest::addColumn<QByteArray>("command");

	auto bash = static_cast<int>(ShellKind::Bash);
	auto fish = static_cast<int>(ShellKind::Fish);
	QTest::newRow("spaces") << bash << "/home/me/My Files" << QByteArray(" cd '/home/me/My Files'\r");
	QTest::newRow("quote") << bash << "/tmp/it's" << QByteArray(" cd '/tmp/it'\\''s'\r");
	QTest::newRow("shell chars") << bash << "/tmp/$(rm -rf ~);`x`" << QByteArray(" cd '/tmp/$(rm -rf ~);`x`'\r");
	QTest::newRow("fish quote") << fish << "/tmp/it's\\x" << QByteArray(" cd '/tmp/it\\'s\\\\x'\r");
	QTest::newRow("newline") << bash << "/tmp/a\nrm -rf ~" << QByteArray();
	QTest::newRow("escape") << bash << "/tmp/a\x1b]52" << QByteArray();
	QTest::newRow("relative") << bash << "tmp" << QByteArray();
}

void TestShellIntegration::cdCommands() {
	QFETCH(int, kind);
	QFETCH(QString, path);
	QFETCH(QByteArray, command);
	QCOMPARE(cdCommand(static_cast<ShellKind>(kind), path), command);
}

void TestShellIntegration::shellFallsBack() {
	auto dir = QTemporaryDir();
	auto account = makeExecutable(dir.filePath(QStringLiteral("account")));
	auto preferred = makeExecutable(dir.filePath(QStringLiteral("preferred")));
	auto missing = dir.filePath(QStringLiteral("missing"));
	auto plain = dir.filePath(QStringLiteral("plain"));
	auto plainFile = QFile(plain);
	QVERIFY(plainFile.open(QIODevice::WriteOnly));
	plainFile.close();

	QCOMPARE(resolveShell(preferred, account, missing), preferred);
	QCOMPARE(resolveShell(missing, account, preferred), account);
	QCOMPARE(resolveShell(plain, missing, preferred), preferred);
	QVERIFY(!resolveShell(missing, missing, missing).isEmpty());
}

void TestShellIntegration::bashGetsInjected() {
	auto root = QTemporaryDir();
	auto integration = makeIntegrationDir(root);
	auto env = QProcessEnvironment();
	env.insert(QStringLiteral("ENV"), QStringLiteral("/home/me/.shrc"));

	auto cmd = shellCommand(QStringLiteral("/usr/bin/bash"), env, integration, QStringLiteral("xterm-ghostty"), "/home/me");

	QVERIFY(cmd.integrated);
	QCOMPARE(cmd.arguments, QStringList {QStringLiteral("--posix")});
	QCOMPARE(cmd.environment.value("ENV"), integration + "/bash/ghostty.bash");
	QCOMPARE(cmd.environment.value("GHOSTTY_BASH_ENV"), QStringLiteral("/home/me/.shrc"));
	QCOMPARE(cmd.environment.value("GHOSTTY_BASH_INJECT"), QStringLiteral("1"));
	QCOMPARE(cmd.environment.value("HISTFILE"), QStringLiteral("/home/me/.bash_history"));
	QCOMPARE(cmd.environment.value("TERM"), QStringLiteral("xterm-ghostty"));
}

void TestShellIntegration::zshKeepsZdotdir() {
	auto root = QTemporaryDir();
	auto integration = makeIntegrationDir(root);
	auto env = QProcessEnvironment();
	env.insert(QStringLiteral("ZDOTDIR"), QStringLiteral("/home/me/.config/zsh"));

	auto cmd = shellCommand(QStringLiteral("/bin/zsh"), env, integration, QStringLiteral("xterm-256color"), "/home/me");

	QVERIFY(cmd.integrated);
	QVERIFY(cmd.arguments.isEmpty());
	QCOMPARE(cmd.environment.value("ZDOTDIR"), integration + "/zsh");
	QCOMPARE(cmd.environment.value("GHOSTTY_ZSH_ZDOTDIR"), QStringLiteral("/home/me/.config/zsh"));
}

void TestShellIntegration::fishGetsDataDir() {
	auto root = QTemporaryDir();
	auto integration = makeIntegrationDir(root);

	auto cmd = shellCommand(
	    QStringLiteral("/usr/bin/fish"),
	    QProcessEnvironment(),
	    integration,
	    QStringLiteral("xterm-256color"),
	    "/home/me"
	);

	QVERIFY(cmd.integrated);
	QCOMPARE(cmd.environment.value("XDG_DATA_DIRS"), integration + ":/usr/local/share:/usr/share");
	QCOMPARE(cmd.environment.value("GHOSTTY_SHELL_INTEGRATION_XDG_DIR"), integration);
}

void TestShellIntegration::otherShellsRunPlain() {
	auto root = QTemporaryDir();
	auto integration = makeIntegrationDir(root);
	auto env = QProcessEnvironment();
	env.insert(QStringLiteral("TERM_PROGRAM"), QStringLiteral("ghostty"));

	auto cmd = shellCommand(QStringLiteral("/bin/dash"), env, integration, QStringLiteral("xterm-256color"), "/home/me");

	QVERIFY(!cmd.integrated);
	QVERIFY(cmd.arguments.isEmpty());
	QVERIFY(!cmd.environment.contains("TERM_PROGRAM"));
	QVERIFY(!cmd.environment.contains("GHOSTTY_SHELL_FEATURES"));
	QCOMPARE(cmd.environment.value("TERM"), QStringLiteral("xterm-256color"));
}

QTEST_GUILESS_MAIN(TestShellIntegration);
