#include "ghosttyconfig.hpp"

#include <qdir.h>
#include <qfileinfo.h>
#include <qfile.h>
#include <qprocess.h>
#include <qstring.h>
#include <qtemporarydir.h>
#include <qtest.h>
#include <qtestcase.h>

#include "../ghosttyconfig.hpp"

using namespace qs::terminal;

namespace {

void writeFile(const QString& path, const QByteArray& content) {
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto file = QFile(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write(content);
}

GhosttyConfig parse(const QString& text) {
	auto config = GhosttyConfig();
	applyConfigText(config, text, QStringLiteral("/nowhere"));
	return config;
}

QProcessEnvironment envFor(const QTemporaryDir& root) {
	auto env = QProcessEnvironment();
	env.insert(QStringLiteral("HOME"), root.path());
	env.insert(QStringLiteral("XDG_CONFIG_HOME"), root.filePath(QStringLiteral("config")));
	return env;
}

} // namespace

void TestGhosttyConfig::readsValues() {
	auto config = parse(QStringLiteral(R"(
# comment
font-family = "JetBrains Mono"
font-family = Noto Color Emoji
font-size = 11.5
theme = Abernathy
background = #1d1f21
cursor-style = bar
cursor-style-blink = false
scrollback-limit = 10000
clipboard-paste-protection = false
mouse-reporting = false
clipboard-write = deny
)"));

	QCOMPARE(config.fontFamilies, QStringList({"JetBrains Mono", "Noto Color Emoji"}));
	QCOMPARE(config.fontSize.value_or(0), 11.5);
	QCOMPARE(config.cursorStyle.value_or(CursorShape::Block), CursorShape::Bar);
	QCOMPARE(config.cursorBlink.value_or(true), false);
	QCOMPARE(config.scrollbackLimit.value_or(0), size_t(10000));
	QVERIFY(!config.pasteProtection);
	QVERIFY(!config.mouseReporting);
	QVERIFY(!config.clipboardWrite);
}

void TestGhosttyConfig::emptyValuesReset() {
	auto config = parse(QStringLiteral(R"(
font-family = A
font-family =
font-family = B
font-size = 12
font-size =
cursor-style-blink = true
cursor-style-blink =
copy-on-select = clipboard
copy-on-select =
)"));

	QCOMPARE(config.fontFamilies, QStringList({"B"}));
	QVERIFY(!config.fontSize);
	QVERIFY(!config.cursorBlink);
	QCOMPARE(config.copyOnSelect, CopyOnSelect::Primary);
}

void TestGhosttyConfig::ignoresBadValues() {
	auto config = parse(QStringLiteral(R"(
font-size = -3
scrollback-limit = lots
cursor-style = triangle
no equals sign here
unknown-key = whatever
)"));

	QVERIFY(!config.fontSize);
	QVERIFY(!config.scrollbackLimit);
	QVERIFY(!config.cursorStyle);
}

void TestGhosttyConfig::copyOnSelect_data() {
	QTest::addColumn<QString>("value");
	QTest::addColumn<CopyOnSelect>("expected");

	QTest::addRow("true") << "true" << CopyOnSelect::Primary;
	QTest::addRow("primary") << "primary" << CopyOnSelect::Primary;
	QTest::addRow("false") << "false" << CopyOnSelect::None;
	QTest::addRow("none") << "none" << CopyOnSelect::None;
	QTest::addRow("clipboard") << "clipboard" << CopyOnSelect::Clipboard;
	QTest::addRow("both") << "both" << CopyOnSelect::Both;
	QTest::addRow("unknown keeps default") << "sometimes" << CopyOnSelect::Primary;
}

void TestGhosttyConfig::copyOnSelect() {
	QFETCH(QString, value);
	QFETCH(CopyOnSelect, expected);
	QCOMPARE(parse(QStringLiteral("copy-on-select = ") + value).copyOnSelect, expected);
}

void TestGhosttyConfig::scrollMultiplier_data() {
	QTest::addColumn<QString>("value");
	QTest::addColumn<qreal>("discrete");
	QTest::addColumn<qreal>("precision");

	QTest::addRow("both") << "2" << 2.0 << 2.0;
	QTest::addRow("prefixed") << "precision:0.5,discrete:4" << 4.0 << 0.5;
	QTest::addRow("one prefix") << "discrete:5" << 5.0 << 1.0;
	QTest::addRow("clamped") << "0" << 0.01 << 0.01;
	QTest::addRow("garbage") << "fast" << 3.0 << 1.0;
}

void TestGhosttyConfig::scrollMultiplier() {
	QFETCH(QString, value);
	QFETCH(qreal, discrete);
	QFETCH(qreal, precision);

	auto config = parse(QStringLiteral("mouse-scroll-multiplier = ") + value);
	QCOMPARE(config.scrollMultiplierDiscrete, discrete);
	QCOMPARE(config.scrollMultiplierPrecision, precision);
}

void TestGhosttyConfig::loadsFilesInOrder() {
	auto root = QTemporaryDir();
	writeFile(root.filePath("config/ghostty/config"), "font-size = 10\nscrollback-limit = 500\n");
	writeFile(root.filePath("config/ghostty/config.ghostty"), "font-size = 14\n");

	auto config = loadGhosttyConfig(envFor(root));
	QCOMPARE(config.fontSize.value_or(0), 14.0);
	QCOMPARE(config.scrollbackLimit.value_or(0), size_t(500));
}

void TestGhosttyConfig::followsIncludes() {
	auto root = QTemporaryDir();
	writeFile(root.filePath("config/ghostty/config"), "config-file = extra\nconfig-file = ?missing\nfont-size = 9\n");
	writeFile(root.filePath("config/ghostty/extra"), "font-size = 20\ncursor-style = underline\nconfig-file = extra\n");

	auto config = loadGhosttyConfig(envFor(root));
	QCOMPARE(config.fontSize.value_or(0), 20.0);
	QCOMPARE(config.cursorStyle.value_or(CursorShape::Block), CursorShape::Underline);
}

void TestGhosttyConfig::usesXdgConfigHome() {
	auto root = QTemporaryDir();
	writeFile(root.filePath(".config/ghostty/config"), "font-size = 30\n");
	writeFile(root.filePath("config/ghostty/config"), "font-size = 8\n");

	QCOMPARE(loadGhosttyConfig(envFor(root)).fontSize.value_or(0), 8.0);

	auto noXdg = envFor(root);
	noXdg.remove(QStringLiteral("XDG_CONFIG_HOME"));
	QCOMPARE(loadGhosttyConfig(noXdg).fontSize.value_or(0), 30.0);
}

QTEST_GUILESS_MAIN(TestGhosttyConfig);
