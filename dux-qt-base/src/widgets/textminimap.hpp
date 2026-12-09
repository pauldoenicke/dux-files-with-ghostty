#pragma once

#include <qcolor.h>
#include <qfont.h>
#include <qimage.h>
#include <qmetaobject.h>
#include <qobject.h>
#include <qpointer.h>
#include <qqmlintegration.h>
#include <qquickitem.h>
#include <qquicktextdocument.h>
#include <qsgnode.h>
#include <qsize.h>
#include <qtextdocument.h>
#include <qtextobject.h>
#include <qtextoption.h>
#include <qtmetamacros.h>
#include <qtypes.h>

class TestTextMinimap;

namespace qs::widgets {

///! A scaled overview of a TextEdit's text.
/// Draws each character of a @@QtQuick.TextEdit.textDocument as a small cell in its
/// foreground format (for example from @@TextDecorations), or in @@color without one.
///
/// Only the lines inside the item are drawn, following the editor's scroll position, and an
/// edit redraws only the rows it touched. The editor's geometry is in its content
/// coordinates, as a Flickable reports them.
///
/// #### Example
/// ```qml
/// TextMinimap {
///   document: editor.textDocument
///   contentY: flickable.contentY
///   contentHeight: flickable.contentHeight
///   viewportHeight: flickable.height
///   documentY: editor.topPadding
///   color: "white"
///
///   Rectangle {
///     y: parent.sliderY
///     width: parent.width
///     height: parent.sliderHeight
///     color: "#40ffffff"
///   }
/// }
/// ```
class TextMinimap: public QQuickItem {
	Q_OBJECT;
	QML_ELEMENT;
	/// The @@QtQuick.TextEdit.textDocument to draw.
	Q_PROPERTY(QQuickTextDocument* document READ document WRITE setDocument NOTIFY documentChanged);
	/// Color of characters without a foreground format.
	Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged);
	/// Height of one line of text, in pixels. Defaults to 2.
	Q_PROPERTY(qreal lineHeight READ lineHeight WRITE setLineHeight NOTIFY lineHeightChanged);
	/// Width of one character, in pixels. Defaults to 1.
	Q_PROPERTY(qreal charWidth READ charWidth WRITE setCharWidth NOTIFY charWidthChanged);
	/// Columns between tab stops. Defaults to 4.
	Q_PROPERTY(qint32 tabWidth READ tabWidth WRITE setTabWidth NOTIFY tabWidthChanged);
	/// The editor's scroll position.
	Q_PROPERTY(qreal contentY READ contentY WRITE setContentY NOTIFY contentYChanged);
	// clang-format off
	/// The height of the editor's content.
	Q_PROPERTY(qreal contentHeight READ contentHeight WRITE setContentHeight NOTIFY contentHeightChanged);
	/// The height of the editor's visible area.
	Q_PROPERTY(qreal viewportHeight READ viewportHeight WRITE setViewportHeight NOTIFY viewportHeightChanged);
	// clang-format on
	/// Where the top of the document sits in the editor's content, such as its top padding.
	/// The minimap keeps this gap unscaled, so its first line sits level with the editor's.
	Q_PROPERTY(qreal documentY READ documentY WRITE setDocumentY NOTIFY documentYChanged);
	/// Top of the editor's visible area, in this item.
	Q_PROPERTY(qreal sliderY READ sliderY NOTIFY sliderChanged);
	/// Height of the editor's visible area, in this item.
	Q_PROPERTY(qreal sliderHeight READ sliderHeight NOTIFY sliderChanged);

public:
	explicit TextMinimap(QQuickItem* parent = nullptr);
	~TextMinimap() override = default;
	Q_DISABLE_COPY_MOVE(TextMinimap);

	/// The @@contentY that centers the editor's visible area on `y`, within the scroll range.
	Q_INVOKABLE [[nodiscard]] qreal contentYAt(qreal y) const;
	/// The @@contentY that puts the top of the slider at `sliderY`, within the scroll range.
	Q_INVOKABLE [[nodiscard]] qreal contentYForSlider(qreal sliderY) const;
	/// The line (text block) drawn at `y`, or -1 when no line is there.
	Q_INVOKABLE [[nodiscard]] qint32 lineAt(qreal y) const;

	[[nodiscard]] QQuickTextDocument* document() const { return this->mDocument; }
	void setDocument(QQuickTextDocument* document);

	[[nodiscard]] QColor color() const { return this->mColor; }
	void setColor(const QColor& color);

	[[nodiscard]] qreal lineHeight() const { return this->mLineHeight; }
	void setLineHeight(qreal lineHeight);

	[[nodiscard]] qreal charWidth() const { return this->mCharWidth; }
	void setCharWidth(qreal charWidth);

	[[nodiscard]] qint32 tabWidth() const { return this->mTabWidth; }
	void setTabWidth(qint32 tabWidth);

	[[nodiscard]] qreal contentY() const { return this->mContentY; }
	void setContentY(qreal contentY);

	[[nodiscard]] qreal contentHeight() const { return this->mContentHeight; }
	void setContentHeight(qreal contentHeight);

	[[nodiscard]] qreal viewportHeight() const { return this->mViewportHeight; }
	void setViewportHeight(qreal viewportHeight);

	[[nodiscard]] qreal documentY() const { return this->mDocumentY; }
	void setDocumentY(qreal documentY);

	[[nodiscard]] qreal sliderY() const { return this->mSliderY; }
	[[nodiscard]] qreal sliderHeight() const { return this->mSliderHeight; }

signals:
	void documentChanged();
	void colorChanged();
	void lineHeightChanged();
	void charWidthChanged();
	void tabWidthChanged();
	void contentYChanged();
	void contentHeightChanged();
	void viewportHeightChanged();
	void documentYChanged();
	void sliderChanged();

protected:
	void updatePolish() override;
	QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
	void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
	void itemChange(ItemChange change, const ItemChangeData& value) override;
	void releaseResources() override;

private slots:
	void onTextDocumentChanged();
	void onContentsChange(qint32 position, qint32 removed, qint32 added);
	void onUpdateBlock(const QTextBlock& block);
	void onDocumentSizeChanged(const QSizeF& size);
	void onLayoutChanged();
	void onLayoutUpdate();
	void onWindowVisibilityChanged();

private:
	void attach(QTextDocument* textDocument);
	void attachLayout();
	void watchWindow(QQuickWindow* window);
	void invalidate();
	void markBlocks(qint32 first, qint32 last);
	void schedule();
	void release();
	void updateSlider();
	void paint(qreal dpr);
	void paintRows(qint32 rowStart, qint32 rowEnd, qreal dpr);
	void paintLine(
	    const QString& text,
	    const QTextLayout* layout,
	    const QTextLine& line,
	    qint32 rowTop,
	    qint32 rowBottom,
	    qint32 rowStart,
	    qint32 rowEnd,
	    qint32 cellWidth
	);

	[[nodiscard]] qreal scale() const;
	// Content y maps to topOffset() + y * scale(), which puts the document's top at documentY.
	[[nodiscard]] qreal topOffset() const;
	[[nodiscard]] qreal windowTop() const;
	[[nodiscard]] qreal scrollRange() const;
	[[nodiscard]] QTextBlock blockAt(qreal y) const;
	[[nodiscard]] qreal textLineHeight() const;
	[[nodiscard]] bool canRender() const;

	// The TextEdit owns its wrapper and normally owns the document. External documents are borrowed.
	QPointer<QQuickTextDocument> mDocument;
	QPointer<QTextDocument> mTextDocument;
	// The document owns its current layout and can replace it.
	QPointer<QObject> mLayout;
	QMetaObject::Connection mWindowVisibilityConnection;
	QMetaObject::Connection mSceneStopConnection;

	QColor mColor = Qt::white;
	qreal mLineHeight = 2;
	qreal mCharWidth = 1;
	qint32 mTabWidth = 4;
	qreal mContentY = 0;
	qreal mContentHeight = 0;
	qreal mViewportHeight = 0;
	qreal mDocumentY = 0;
	qreal mSliderY = 0;
	qreal mSliderHeight = 0;

	// Layout facts the image was drawn with; a change in any of them redraws it all.
	qreal mTextLineHeight = 0;
	qreal mDocumentHeight = -1;
	qreal mTextWidth = -1;
	qint32 mBlockCount = -1;
	QFont mTextFont;
	QTextOption::WrapMode mWrapMode = QTextOption::NoWrap;
	qreal mTabStopDistance = -1;

	// The image covers rows [mTop, mTop + height) of the scaled content, in device pixels.
	QImage mImage;
	qint32 mTop = 0;
	bool mDirtyAll = true;
	qint32 mDirtyFirst = -1;
	qint32 mDirtyLast = -1;
	qint32 mPaintedFirst = -1;
	qint32 mPaintedLast = -1;
	bool mImageChanged = false;

#ifdef QS_TEST
	friend class ::TestTextMinimap;
#endif
};

} // namespace qs::widgets
