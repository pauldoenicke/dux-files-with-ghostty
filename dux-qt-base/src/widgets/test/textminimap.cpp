#include "textminimap.hpp"
#include <cmath>
#include <memory>

#include <qabstracttextdocumentlayout.h>
#include <qcolor.h>
#include <qfontmetrics.h>
#include <qimage.h>
#include <qnamespace.h>
#include <qnumeric.h>
#include <qobject.h>
#include <qqmlcomponent.h>
#include <qqmlengine.h>
#include <qquickitem.h>
#include <qquicktextdocument.h>
#include <qquickwindow.h>
#include <qrgb.h>
#include <qstring.h>
#include <qtest.h>
#include <qtestcase.h>
#include <qtestsupport_gui.h>
#include <qtextcursor.h>
#include <qtextdocument.h>
#include <qtextoption.h>
#include <qtypes.h>
#include <qvariant.h>

#include "../textdecorations.hpp"
#include "../textminimap.hpp"

using qs::widgets::TextDecorations;
using qs::widgets::TextMinimap;

namespace {

constexpr QRgb WHITE = 0xffffffff;
constexpr QRgb RED = 0xffff0000;

struct Editor {
	explicit Editor(const QString& text, QQuickItem* parent = nullptr): minimap(parent) {
		auto component = QQmlComponent(&this->engine);
		component.setData(
		    "import QtQuick\nTextEdit { textFormat: TextEdit.PlainText; font.pixelSize: 10 }",
		    QUrl()
		);
		this->item.reset(qobject_cast<QQuickItem*>(component.create()));
		this->document = this->item->property("textDocument").value<QQuickTextDocument*>();
		this->text()->setPlainText(text);

		this->decorations.setDocument(this->document);
		this->minimap.setDocument(this->document);
		this->minimap.setColor(Qt::white);
		this->minimap.setSize(QSizeF(20, 20));
		this->minimap.setContentHeight(this->documentHeight());
		this->minimap.setViewportHeight(this->documentHeight());
	}

	[[nodiscard]] QTextDocument* text() const { return this->document->textDocument(); }
	[[nodiscard]] qreal documentHeight() const {
		return this->text()->documentLayout()->documentSize().height();
	}

	// The scaled row a line starts at, at 2 px per line, below the unscaled documentY.
	[[nodiscard]] qint32 rowOf(qint32 line) const {
		auto* document = this->text();
		auto top =
		    document->documentLayout()->blockBoundingRect(document->findBlockByNumber(line)).top();
		return static_cast<qint32>(
		    std::lround(this->minimap.documentY() + top * 2 / this->lineHeight())
		);
	}

	[[nodiscard]] qreal lineHeight() const {
		return this->text()->firstBlock().layout()->lineAt(0).height();
	}

	QQmlEngine engine;
	std::unique_ptr<QQuickItem> item;
	QQuickTextDocument* document = nullptr;
	TextDecorations decorations;
	TextMinimap minimap;
};

QString numberedLines(qint32 count) {
	auto text = QString();
	for (auto i = 0; i < count; i++) {
		if (i > 0) text += u'\n';
		text += QStringLiteral("line %1").arg(i);
	}
	return text;
}

} // namespace

void TestTextMinimap::drawsCharactersInFormatColors() {
	auto editor = Editor(QStringLiteral("ab c\n\tx\nkey"));
	auto entry = QVariantMap();
	entry.insert(QStringLiteral("color"), QStringLiteral("#ff0000"));
	editor.decorations.setPalette({QVariantMap(), entry});
	QVERIFY(editor.decorations.setLine(2, {0, 3, 1}, {}, {}));

	editor.minimap.paint(1);
	const auto& image = editor.minimap.mImage;
	QCOMPARE(image.size(), QSize(20, 20));
	auto pixel = [&](qint32 x, qint32 line) {
		return image.pixel(x, editor.rowOf(line) - editor.minimap.mTop);
	};

	QCOMPARE(pixel(0, 0), WHITE);
	QCOMPARE(pixel(1, 0), WHITE);
	QCOMPARE(pixel(2, 0), 0u);
	QCOMPARE(pixel(3, 0), WHITE);
	QCOMPARE(pixel(4, 0), 0u);
	// Glyphs leave the second row of a 2 px line empty.
	QCOMPARE(image.pixel(0, editor.rowOf(0) - editor.minimap.mTop + 1), 0u);

	QCOMPARE(pixel(0, 1), 0u);
	QCOMPARE(pixel(3, 1), 0u);
	QCOMPARE(pixel(4, 1), WHITE);

	QCOMPARE(pixel(0, 2), RED);
	QCOMPARE(pixel(2, 2), RED);
	QCOMPARE(pixel(3, 2), 0u);
}

void TestTextMinimap::drawsFullWidthWithSurrogatePairs() {
	auto editor = Editor(QStringLiteral("\U0001f600\U0001f600abc"));
	auto entry = QVariantMap();
	entry.insert(QStringLiteral("color"), QStringLiteral("#ff0000"));
	editor.decorations.setPalette({QVariantMap(), entry});
	QVERIFY(editor.decorations.setLine(0, {4, 3, 1}, {}, {}));
	editor.minimap.setSize(QSizeF(5, 20));
	editor.minimap.paint(1);

	const auto& image = editor.minimap.mImage;
	QCOMPARE(image.pixel(0, 0), WHITE);
	QCOMPARE(image.pixel(1, 0), WHITE);
	for (auto x = 2; x < 5; x++) QCOMPARE(image.pixel(x, 0), RED);
}

void TestTextMinimap::windowFollowsScroll() {
	auto editor = Editor(numberedLines(1000));
	auto& minimap = editor.minimap;
	auto lineHeight = editor.lineHeight();
	minimap.setSize(QSizeF(20, 100));
	minimap.setViewportHeight(lineHeight * 10);

	QCOMPARE(minimap.lineAt(0), 0);
	QCOMPARE(minimap.lineAt(99), 49);
	QCOMPARE(minimap.sliderY(), 0.0);
	QCOMPARE(minimap.sliderHeight(), 20.0);

	auto range = minimap.contentHeight() - minimap.viewportHeight();
	minimap.setContentY(range);
	QCOMPARE(minimap.lineAt(99), 999);
	QCOMPARE(minimap.lineAt(0), 950);
	QCOMPARE(minimap.lineAt(200), -1);
	QCOMPARE(minimap.sliderY() + minimap.sliderHeight(), 100.0);

	QCOMPARE(minimap.contentYForSlider(minimap.sliderY()), range);
	QCOMPARE(minimap.contentYForSlider(0), 0.0);
	QCOMPARE(minimap.contentYForSlider(1000), range);

	minimap.setContentY(range / 2);
	QVERIFY(qAbs(minimap.contentYForSlider(minimap.sliderY()) - range / 2) < 0.001);
	auto centered = minimap.contentYAt(minimap.sliderY() + minimap.sliderHeight() / 2);
	QVERIFY(qAbs(centered - range / 2) < 0.001);
	QCOMPARE(minimap.contentYAt(-1e6), 0.0);
	QCOMPARE(minimap.contentYAt(1e6), range);

	minimap.paint(1);
	QCOMPARE(minimap.mPaintedFirst, minimap.lineAt(0));
	QVERIFY(minimap.mPaintedLast >= minimap.lineAt(99));
	QVERIFY(minimap.mPaintedLast - minimap.mPaintedFirst <= 51);
}

void TestTextMinimap::editsRedrawOnlyTheirBlocks() {
	auto editor = Editor(QStringLiteral("aaaa\nbbbb\ncccc"));
	auto& minimap = editor.minimap;
	auto pixel = [&](qint32 x, qint32 line) {
		return minimap.mImage.pixel(x, editor.rowOf(line) - minimap.mTop);
	};
	minimap.paint(1);
	QVERIFY(!minimap.mDirtyAll);
	QCOMPARE(pixel(0, 1), WHITE);

	auto cursor = QTextCursor(editor.text()->findBlockByNumber(1));
	cursor.insertText(QStringLiteral(" "));
	QVERIFY(!minimap.mDirtyAll);
	QCOMPARE(minimap.mDirtyFirst, 1);
	QCOMPARE(minimap.mDirtyLast, 1);

	minimap.paint(1);
	QCOMPARE(pixel(0, 1), 0u);
	QCOMPARE(pixel(1, 1), WHITE);
	QCOMPARE(pixel(0, 0), WHITE);
	QCOMPARE(pixel(0, 2), WHITE);

	auto entry = QVariantMap();
	entry.insert(QStringLiteral("color"), QStringLiteral("#ff0000"));
	editor.decorations.setPalette({QVariantMap(), entry});
	QVERIFY(editor.decorations.setLine(2, {0, 4, 1}, {}, {}));
	QCOMPARE(minimap.mDirtyFirst, 2);
	QCOMPARE(minimap.mDirtyLast, 2);

	minimap.paint(1);
	QCOMPARE(pixel(0, 2), RED);
	QCOMPARE(pixel(1, 1), WHITE);

	cursor.insertText(QStringLiteral("\n"));
	QVERIFY(minimap.mDirtyAll);
}

void TestTextMinimap::scrollingMatchesAFullDraw() {
	auto editor = Editor(numberedLines(400));
	auto& minimap = editor.minimap;
	auto lineHeight = editor.lineHeight();
	minimap.setSize(QSizeF(20, 60));
	minimap.setViewportHeight(lineHeight * 10);
	minimap.paint(1);

	auto range = minimap.contentHeight() - minimap.viewportHeight();
	for (auto step: {0.1, 0.12, 0.5, 0.45, 0.9, 0.0}) {
		auto top = minimap.mTop;
		minimap.setContentY(range * step);
		minimap.paint(1);
		QVERIFY(minimap.mTop != top);
		auto scrolled = minimap.mImage.copy();

		minimap.invalidate();
		minimap.paint(1);
		QCOMPARE(scrolled, minimap.mImage);
	}
}

void TestTextMinimap::documentYStaysUnscaled() {
	auto editor = Editor(numberedLines(1000));
	auto& minimap = editor.minimap;
	auto lineHeight = editor.lineHeight();
	auto scale = 2 / lineHeight;
	minimap.setSize(QSizeF(20, 100));
	minimap.setDocumentY(8);
	minimap.setContentHeight(editor.documentHeight() + 16);
	minimap.setViewportHeight(lineHeight * 10);

	// The first line is drawn level with the editor's, the slider bottom with the last line in view.
	minimap.paint(1);
	QCOMPARE(editor.rowOf(0), 8);
	QCOMPARE(minimap.mImage.pixel(0, 8), WHITE);
	QCOMPARE(minimap.mImage.pixel(0, 7), 0u);
	QCOMPARE(minimap.lineAt(8), 0);
	QCOMPARE(minimap.lineAt(7), -1);
	QVERIFY(
	    qAbs(minimap.sliderY() + minimap.sliderHeight() - (8 + (lineHeight * 10 - 8) * scale)) < 0.001
	);
	QCOMPARE(minimap.contentYForSlider(minimap.sliderY()), 0.0);

	auto range = minimap.contentHeight() - minimap.viewportHeight();
	minimap.setContentY(range);
	QVERIFY(qAbs(minimap.sliderY() + minimap.sliderHeight() - 100) < 0.001);
	QVERIFY(qAbs(minimap.contentYForSlider(minimap.sliderY()) - range) < 0.001);
	// The bottom padding stays scaled, under the last line.
	QCOMPARE(minimap.lineAt(97), 999);

	minimap.setContentY(range / 3);
	QVERIFY(qAbs(minimap.contentYForSlider(minimap.sliderY()) - range / 3) < 0.001);
	auto centered = minimap.contentYAt(minimap.sliderY() + minimap.sliderHeight() / 2);
	QVERIFY(qAbs(centered - range / 3) < 0.001);
	minimap.paint(1);
	auto scrolled = minimap.mImage.copy();
	minimap.invalidate();
	minimap.paint(1);
	QCOMPARE(scrolled, minimap.mImage);
	auto line = minimap.lineAt(50);
	QCOMPARE(minimap.mImage.pixel(0, editor.rowOf(line) - minimap.mTop), WHITE);

	minimap.setContentY(0);
	editor.text()->setDocumentMargin(lineHeight);
	QCOMPARE(minimap.lineAt(8), -1);
	QCOMPARE(minimap.lineAt(10), 0);
}

void TestTextMinimap::redrawsWhenWrappingChangesAtSameHeight() {
	auto editor = Editor(QStringLiteral("aa bbbbb"));
	auto* document = editor.text();
	auto option = document->defaultTextOption();
	option.setWrapMode(QTextOption::WrapAnywhere);
	document->setDefaultTextOption(option);
	auto metrics = QFontMetricsF(document->defaultFont());
	document->setTextWidth(
	    metrics.horizontalAdvance(QStringLiteral("aa bb"))
	    + metrics.horizontalAdvance(QStringLiteral("b")) / 2
	);
	auto height = editor.documentHeight();
	editor.minimap.paint(1);
	QCOMPARE(editor.minimap.mImage.pixel(4, 2), 0u);

	option.setWrapMode(QTextOption::WordWrap);
	document->setDefaultTextOption(option);
	QCOMPARE(editor.documentHeight(), height);
	editor.minimap.paint(1);
	QCOMPARE(editor.minimap.mImage.pixel(4, 2), WHITE);
}

void TestTextMinimap::releasesWhenHiddenOrDetached() {
	auto editor = Editor(QStringLiteral("text"));
	auto& minimap = editor.minimap;
	minimap.paint(1);
	QVERIFY(!minimap.mImage.isNull());

	minimap.setVisible(false);
	QVERIFY(minimap.mImage.isNull());
	minimap.setVisible(true);

	minimap.paint(1);
	QVERIFY(!minimap.mImage.isNull());
	editor.item.reset();
	QVERIFY(minimap.mImage.isNull());
	QCOMPARE(minimap.lineAt(0), -1);
	minimap.paint(1);
	QVERIFY(minimap.mImage.isNull());
}

void TestTextMinimap::releasesWhenEditorWithExternalDocumentDies() {
	auto document = QTextDocument(QStringLiteral("external"));
	auto editor = Editor(QStringLiteral("owned"));
	editor.document->setTextDocument(&document);
	editor.minimap.paint(1);
	QVERIFY(!editor.minimap.mImage.isNull());

	editor.item.reset();
	QVERIFY(editor.minimap.mImage.isNull());
	QCOMPARE(editor.minimap.lineAt(0), -1);
	editor.minimap.paint(1);
	QVERIFY(editor.minimap.mImage.isNull());
}

void TestTextMinimap::releasesWhenWindowIsHidden() {
	auto window = QQuickWindow();
	window.resize(80, 80);
	window.setColor(Qt::black);
	auto editor = Editor(QStringLiteral("text"), window.contentItem());
	auto& minimap = editor.minimap;
	window.show();
	QVERIFY(QTest::qWaitForWindowExposed(&window));
	QTRY_VERIFY(!minimap.mImage.isNull());
	QCOMPARE(window.grabWindow().pixelColor(0, 0), QColor(Qt::white));

	window.hide();
	QVERIFY(minimap.mImage.isNull());
	editor.text()->setPlainText(QStringLiteral("new text"));
	minimap.updatePolish();
	QVERIFY(minimap.mImage.isNull());

	window.show();
	QVERIFY(QTest::qWaitForWindowExposed(&window));
	QTRY_VERIFY(!minimap.mImage.isNull());
	QCOMPARE(window.grabWindow().pixelColor(0, 0), QColor(Qt::white));
	minimap.setParentItem(nullptr);
	QVERIFY(minimap.mImage.isNull());
}

QTEST_MAIN(TestTextMinimap);
