#include "textminimap.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include <qabstracttextdocumentlayout.h>
#include <qbrush.h>
#include <qcolor.h>
#include <qfontmetrics.h>
#include <qimage.h>
#include <qnamespace.h>
#include <qobject.h>
#include <qquickitem.h>
#include <qquickrendercontrol.h>
#include <qquickrendertarget.h>
#include <qquicktextdocument.h>
#include <qquickwindow.h>
#include <qrect.h>
#include <qrgb.h>
#include <qsgnode.h>
#include <qsgsimpletexturenode.h>
#include <qsgtexture.h>
#include <qsize.h>
#include <qstring.h>
#include <qtclasshelpermacros.h>
#include <qtextdocument.h>
#include <qtextformat.h>
#include <qtextlayout.h>
#include <qtextobject.h>
#include <qtextoption.h>
#include <qtmetamacros.h>
#include <qtypes.h>
#include <qvarlengtharray.h>
#include <qwindow.h>
#include <span>

namespace qs::widgets {

namespace {

qint32 roundToInt(qreal value) { return static_cast<qint32>(std::lround(value)); }

std::span<QRgb> rowPixels(QImage& image, qint32 row) {
	return {reinterpret_cast<QRgb*>(image.scanLine(row)), static_cast<size_t>(image.width())};
}

QWindow* presentationWindow(QQuickWindow* window) {
	auto* target = QQuickRenderControl::renderWindowFor(window);
	return target ? target : window;
}

// Qt owns this node. Its texture child can be dropped when the scene graph stops.
class TextMinimapNode: public QSGNode {
public:
	explicit TextMinimapNode(QQuickWindow* window)
	    : mStopConnection(
	          QObject::connect(
	              window,
	              &QQuickWindow::sceneGraphAboutToStop,
	              window,
	              [this] { delete this->firstChild(); },
	              Qt::DirectConnection
	          )
	      ) {}

	~TextMinimapNode() override { QObject::disconnect(this->mStopConnection); }
	Q_DISABLE_COPY_MOVE(TextMinimapNode);

	void setImage(QSGTexture* texture, const QRectF& rect) {
		auto* attached = static_cast<QSGSimpleTextureNode*>(this->firstChild()); // NOLINT
		auto* image = attached ? attached : new QSGSimpleTextureNode();
		image->setOwnsTexture(true);
		image->setFiltering(QSGTexture::Nearest);
		image->setTexture(texture);
		image->setRect(rect);

		// The software renderer reads the texture as soon as a node joins a live tree.
		if (!attached) this->appendChildNode(image);
	}

private:
	QMetaObject::Connection mStopConnection;
};

} // namespace

TextMinimap::TextMinimap(QQuickItem* parent): QQuickItem(parent) {
	this->setFlag(QQuickItem::ItemHasContents);
	this->watchWindow(this->window());
}

void TextMinimap::setDocument(QQuickTextDocument* document) {
	if (document == this->mDocument) return;

	if (this->mDocument) QObject::disconnect(this->mDocument, nullptr, this, nullptr);
	this->mDocument = document;

	if (document) {
		QObject::connect(
		    document,
		    &QQuickTextDocument::textDocumentChanged,
		    this,
		    &TextMinimap::onTextDocumentChanged
		);
		QObject::connect(document, &QObject::destroyed, this, [this] {
			this->attach(nullptr);
			emit this->documentChanged();
		});
	}

	this->attach(document ? document->textDocument() : nullptr);
	emit this->documentChanged();
}

void TextMinimap::onTextDocumentChanged() {
	this->attach(this->mDocument ? this->mDocument->textDocument() : nullptr);
}

void TextMinimap::attach(QTextDocument* textDocument) {
	if (textDocument == this->mTextDocument) return;

	if (this->mTextDocument) QObject::disconnect(this->mTextDocument, nullptr, this, nullptr);
	this->mTextDocument = textDocument;

	if (textDocument) {
		QObject::connect(
		    textDocument,
		    &QTextDocument::contentsChange,
		    this,
		    &TextMinimap::onContentsChange
		);

		QObject::connect(
		    textDocument,
		    &QTextDocument::documentLayoutChanged,
		    this,
		    &TextMinimap::onLayoutChanged
		);

		QObject::connect(textDocument, &QObject::destroyed, this, [this] {
			this->attachLayout();
			this->mTextLineHeight = 0;
			this->release();
			this->updateSlider();
		});
	}

	this->attachLayout();
	this->mTextLineHeight = this->textLineHeight();
	this->updateSlider();
	this->release();
	this->schedule();
}

void TextMinimap::onLayoutChanged() {
	this->attachLayout();
	this->mTextLineHeight = this->textLineHeight();
	this->updateSlider();
	this->invalidate();
}

void TextMinimap::attachLayout() {
	if (this->mLayout) QObject::disconnect(this->mLayout, nullptr, this, nullptr);
	this->mLayout = nullptr;
	if (!this->mTextDocument) return;

	auto* layout = this->mTextDocument->documentLayout();
	this->mLayout = layout;
	this->onLayoutUpdate();

	QObject::connect(
	    layout,
	    &QAbstractTextDocumentLayout::update,
	    this,
	    &TextMinimap::onLayoutUpdate
	);

	QObject::connect(
	    layout,
	    &QAbstractTextDocumentLayout::updateBlock,
	    this,
	    &TextMinimap::onUpdateBlock
	);

	QObject::connect(
	    layout,
	    &QAbstractTextDocumentLayout::documentSizeChanged,
	    this,
	    &TextMinimap::onDocumentSizeChanged
	);
}

void TextMinimap::onLayoutUpdate() {
	if (!this->mTextDocument) return;

	auto font = this->mTextDocument->defaultFont();
	const auto& option = this->mTextDocument->defaultTextOption();
	if (font == this->mTextFont && option.wrapMode() == this->mWrapMode
	    && option.tabStopDistance() == this->mTabStopDistance)
		return;

	this->mTextFont = std::move(font);
	this->mWrapMode = option.wrapMode();
	this->mTabStopDistance = option.tabStopDistance();
	this->invalidate();
}

void TextMinimap::onContentsChange(qint32 position, qint32 /*removed*/, qint32 added) {
	if (this->mDirtyAll || !this->mTextDocument) return;

	auto* document = this->mTextDocument.data();
	if (document->blockCount() != this->mBlockCount) {
		this->invalidate();
		return;
	}

	auto first = document->findBlock(position).blockNumber();
	auto last = document->findBlock(position + added).blockNumber();
	if (last < 0) last = document->blockCount() - 1;
	this->markBlocks(std::max(first, 0), std::max(first, last));
}

void TextMinimap::onUpdateBlock(const QTextBlock& block) {
	if (this->mDirtyAll || !block.isValid()) return;

	auto number = block.blockNumber();
	this->markBlocks(number, number);
}

void TextMinimap::onDocumentSizeChanged(const QSizeF& size) {
	if (!this->mTextDocument) return;

	auto lineHeight = this->textLineHeight();
	auto textWidth = this->mTextDocument->textWidth();
	if (size.height() == this->mDocumentHeight && textWidth == this->mTextWidth
	    && lineHeight == this->mTextLineHeight)
		return;

	this->mDocumentHeight = size.height();
	this->mTextWidth = textWidth;

	if (lineHeight != this->mTextLineHeight) {
		this->mTextLineHeight = lineHeight;
		this->updateSlider();
	}

	this->invalidate();
}

void TextMinimap::markBlocks(qint32 first, qint32 last) {
	// Blocks outside the drawn window are drawn fresh when they scroll in.
	if (last < this->mPaintedFirst || first > this->mPaintedLast) return;

	this->mDirtyFirst = this->mDirtyFirst < 0 ? first : std::min(this->mDirtyFirst, first);
	this->mDirtyLast = std::max(this->mDirtyLast, last);
	this->schedule();
}

void TextMinimap::invalidate() {
	this->mDirtyAll = true;
	this->schedule();
}

void TextMinimap::schedule() {
	if (this->mTextDocument && this->canRender()) this->polish();
}

bool TextMinimap::canRender() const {
	auto* window = this->window();
	if (!window || !this->isVisible()) return false;
	if (window->isVisible()) return true;

	auto* target = QQuickRenderControl::renderWindowFor(window);
	if (target) return target->isVisible();
	return !window->renderTarget().isNull();
}

void TextMinimap::watchWindow(QQuickWindow* window) {
	QObject::disconnect(this->mWindowVisibilityConnection);
	QObject::disconnect(this->mSceneStopConnection);
	if (!window) return;

	this->mWindowVisibilityConnection = QObject::connect(
	    presentationWindow(window),
	    &QWindow::visibleChanged,
	    this,
	    &TextMinimap::onWindowVisibilityChanged
	);

	// An obscured window may retain its scene graph and still be marked visible.
	this->mSceneStopConnection = QObject::connect(
	    window,
	    &QQuickWindow::sceneGraphAboutToStop,
	    this,
	    [this] {
		    if (this->canRender() && !this->mImage.isNull()) this->update();
	    },
	    Qt::QueuedConnection
	);
}

void TextMinimap::onWindowVisibilityChanged() {
	if (this->canRender()) this->schedule();
	else this->release();
}

void TextMinimap::release() {
	this->mDirtyAll = true;
	this->mDirtyFirst = -1;
	this->mDirtyLast = -1;
	this->mPaintedFirst = -1;
	this->mPaintedLast = -1;
	this->mTop = 0;
	this->mBlockCount = -1;
	if (this->mImage.isNull()) return;

	this->mImage = QImage();
	this->mImageChanged = true;
	this->update();
}

qreal TextMinimap::textLineHeight() const {
	if (!this->mTextDocument) return 0;

	auto* layout = this->mTextDocument->firstBlock().layout();
	if (layout && layout->lineCount() > 0) return layout->lineAt(0).height();
	return QFontMetricsF(this->mTextDocument->defaultFont()).height();
}

qreal TextMinimap::scale() const {
	return this->mTextLineHeight > 0 ? this->mLineHeight / this->mTextLineHeight : 0;
}

qreal TextMinimap::topOffset() const { return this->mDocumentY * (1 - this->scale()); }

qreal TextMinimap::scrollRange() const {
	return std::max(0.0, this->mContentHeight - this->mViewportHeight);
}

qreal TextMinimap::windowTop() const {
	auto total = this->topOffset() + this->mContentHeight * this->scale();
	auto range = this->scrollRange();
	if (total <= this->height() || range <= 0) return 0;
	return std::clamp(this->mContentY, 0.0, range) / range * (total - this->height());
}

void TextMinimap::updateSlider() {
	auto scale = this->scale();
	auto top = this->windowTop();
	auto sliderY = this->topOffset() + this->mContentY * scale - top;
	auto sliderHeight = this->mViewportHeight * scale;

	if (sliderY != this->mSliderY || sliderHeight != this->mSliderHeight) {
		this->mSliderY = sliderY;
		this->mSliderHeight = sliderHeight;
		emit this->sliderChanged();
	}

	auto* window = this->window();
	if (window && roundToInt(top * window->effectiveDevicePixelRatio()) != this->mTop)
		this->schedule();
}

qreal TextMinimap::contentYAt(qreal y) const {
	auto scale = this->scale();
	if (scale <= 0) return this->mContentY;

	auto target = (y + this->windowTop() - this->topOffset()) / scale - this->mViewportHeight / 2;
	return std::clamp(target, 0.0, this->scrollRange());
}

qreal TextMinimap::contentYForSlider(qreal sliderY) const {
	auto scale = this->scale();
	auto offset = this->topOffset();
	auto travel = std::min(offset + this->mContentHeight * scale, this->height()) - offset
	            - this->mViewportHeight * scale;
	if (travel <= 0) return 0;

	auto range = this->scrollRange();
	return std::clamp((sliderY - offset) / travel * range, 0.0, range);
}

qint32 TextMinimap::lineAt(qreal y) const {
	auto scale = this->scale();
	if (!this->mTextDocument || scale <= 0) return -1;

	auto documentY = (y + this->windowTop() - this->mDocumentY) / scale;
	if (documentY < 0) return -1;

	auto block = this->blockAt(documentY);
	auto rect = this->mTextDocument->documentLayout()->blockBoundingRect(block);
	if (documentY < rect.top() || documentY >= rect.bottom()) return -1;
	return block.blockNumber();
}

QTextBlock TextMinimap::blockAt(qreal y) const {
	auto* document = this->mTextDocument.data();
	auto* layout = document->documentLayout();

	auto low = 0;
	auto high = document->blockCount() - 1;
	while (low < high) {
		auto mid = low + (high - low + 1) / 2;
		if (layout->blockBoundingRect(document->findBlockByNumber(mid)).top() <= y) low = mid;
		else high = mid - 1;
	}

	return document->findBlockByNumber(low);
}

void TextMinimap::updatePolish() {
	if (!this->mTextDocument || !this->canRender() || this->width() < 1 || this->height() < 1) {
		this->release();
		return;
	}

	this->paint(this->window()->effectiveDevicePixelRatio());
}

void TextMinimap::paint(qreal dpr) {
	if (!this->mTextDocument) return;

	auto size = QSize(
	    static_cast<qint32>(std::ceil(this->width() * dpr)),
	    static_cast<qint32>(std::ceil(this->height() * dpr))
	);
	if (size.isEmpty()) return;

	if (this->mImage.size() != size || this->mImage.devicePixelRatio() != dpr) {
		auto image = QImage(size, QImage::Format_ARGB32_Premultiplied);
		if (image.isNull()) {
			this->release();
			return;
		}

		this->mImage = std::move(image);
		this->mImage.setDevicePixelRatio(dpr);
		this->mDirtyAll = true;
	}

	auto blockCount = this->mTextDocument->blockCount();
	if (blockCount != this->mBlockCount) {
		this->mBlockCount = blockCount;
		this->mDirtyAll = true;
	}

	this->mDocumentHeight = this->mTextDocument->documentLayout()->documentSize().height();
	this->mTextWidth = this->mTextDocument->textWidth();

	auto top = roundToInt(this->windowTop() * dpr);
	auto rows = size.height();
	auto delta = top - this->mTop;

	if (this->mDirtyAll || std::abs(delta) >= rows) {
		this->mTop = top;
		this->paintRows(0, rows, dpr);
	} else {
		if (delta != 0) {
			// Scrolling keeps the rows still in view and draws only those that came in.
			auto bytes = std::span(this->mImage.bits(), static_cast<size_t>(this->mImage.sizeInBytes()));
			auto shift = static_cast<qsizetype>(std::abs(delta)) * this->mImage.bytesPerLine();
			if (delta > 0) std::copy(bytes.begin() + shift, bytes.end(), bytes.begin());
			else std::copy_backward(bytes.begin(), bytes.end() - shift, bytes.end());

			this->mTop = top;
			if (delta > 0) this->paintRows(rows - delta, rows, dpr);
			else this->paintRows(0, -delta, dpr);
		}

		if (this->mDirtyFirst >= 0) {
			auto* document = this->mTextDocument.data();
			auto* layout = document->documentLayout();
			auto first = std::max(this->mDirtyFirst, this->mPaintedFirst);
			auto last = std::min(this->mDirtyLast, this->mPaintedLast);

			if (first <= last) {
				auto scale = this->scale() * dpr;
				auto from = layout->blockBoundingRect(document->findBlockByNumber(first)).top();
				auto to = layout->blockBoundingRect(document->findBlockByNumber(last)).bottom();
				auto rowStart = roundToInt(this->mDocumentY * dpr + from * scale) - top;
				auto rowEnd = roundToInt(this->mDocumentY * dpr + to * scale) - top + 1;
				this->paintRows(std::max(rowStart, 0), std::min(rowEnd, rows), dpr);
			}
		}
	}

	this->mDirtyAll = false;
	this->mDirtyFirst = -1;
	this->mDirtyLast = -1;

	auto scale = this->scale() * dpr;
	if (scale > 0) {
		auto offset = this->mDocumentY * dpr;
		this->mPaintedFirst = this->blockAt((top - offset) / scale).blockNumber();
		this->mPaintedLast = this->blockAt((top + rows - offset) / scale).blockNumber();
	}

	this->mImageChanged = true;
	this->update();
}

void TextMinimap::paintRows(qint32 rowStart, qint32 rowEnd, qreal dpr) {
	for (auto row = rowStart; row < rowEnd; row++) std::ranges::fill(rowPixels(this->mImage, row), 0);

	auto scale = this->scale() * dpr;
	if (rowStart >= rowEnd || scale <= 0) return;

	auto* layout = this->mTextDocument->documentLayout();
	auto cellWidth = std::max(1, roundToInt(this->mCharWidth * dpr));
	auto offset = this->mDocumentY * dpr;
	auto rowOf = [this, scale, offset](qreal y) {
		return roundToInt(offset + y * scale) - this->mTop;
	};

	auto block = this->blockAt((rowStart + this->mTop - offset) / scale);
	for (; block.isValid(); block = block.next()) {
		if (!block.isVisible()) continue;

		auto rect = layout->blockBoundingRect(block);
		if (rowOf(rect.top()) >= rowEnd) break;
		if (rowOf(rect.bottom()) <= rowStart) continue;

		const auto* textLayout = block.layout();
		auto lineCount = textLayout ? textLayout->lineCount() : 0;
		if (lineCount == 0) continue;

		// Long wrapped blocks: start at the first line inside the rows.
		auto low = 0;
		auto high = lineCount - 1;
		while (low < high) {
			auto mid = (low + high) / 2;
			auto line = textLayout->lineAt(mid);
			if (rowOf(rect.top() + line.y() + line.height()) <= rowStart) low = mid + 1;
			else high = mid;
		}

		auto text = block.text();
		for (auto i = low; i < lineCount; i++) {
			auto line = textLayout->lineAt(i);
			auto rowTop = rowOf(rect.top() + line.y());
			if (rowTop >= rowEnd) break;

			auto rowBottom = std::max(rowOf(rect.top() + line.y() + line.height()), rowTop + 1);
			this->paintLine(text, textLayout, line, rowTop, rowBottom, rowStart, rowEnd, cellWidth);
		}
	}
}

void TextMinimap::paintLine(
    const QString& text,
    const QTextLayout* layout,
    const QTextLine& line,
    qint32 rowTop,
    qint32 rowBottom,
    qint32 rowStart,
    qint32 rowEnd,
    qint32 cellWidth
) {
	auto width = this->mImage.width();
	auto columns = (width + cellWidth - 1) / cellWidth;
	auto start = line.textStart();
	auto end = std::min(start + line.textLength(), static_cast<qint32>(text.size()));
	if (end <= start) return;

	// Glyphs leave a gap under them so lines read apart.
	auto height = rowBottom - rowTop;
	auto ink = height > 1 ? height - std::max(1, height / 3) : 1;
	auto inkStart = std::max(rowTop, rowStart);
	auto inkEnd = std::min(rowTop + ink, rowEnd);
	if (inkStart >= inkEnd) return;

	// Format offsets stay in UTF-16; only drawn columns count toward the width.
	auto count = 0;
	auto tabWidth = std::max(1, this->mTabWidth);
	auto column = 0;
	while (start + count < end && column < columns) {
		auto ch = text.at(start + count++);
		if (!ch.isLowSurrogate())
			column = ch == u'\t' ? (column / tabWidth + 1) * tabWidth : column + 1;
	}
	end = start + count;

	auto colors = QVarLengthArray<QRgb, 256>(count, qPremultiply(this->mColor.rgba()));
	auto colorSpan = std::span(colors.data(), static_cast<size_t>(count));

	for (const auto& range: layout->formats()) {
		auto from = std::max(range.start, start);
		auto to = std::min(range.start + range.length, end);
		if (from >= to) continue;

		auto foreground = range.format.foreground();
		if (foreground.style() == Qt::NoBrush) continue;
		std::ranges::fill(
		    colorSpan.subspan(from - start, to - from),
		    qPremultiply(foreground.color().rgba())
		);
	}

	column = 0;
	for (auto i = start; i < end; i++) {
		auto ch = text.at(i);
		if (ch.isLowSurrogate()) continue;

		if (!ch.isSpace()) {
			auto x = column * cellWidth;
			auto cells = std::min(cellWidth, width - x);
			for (auto row = inkStart; row < inkEnd; row++)
				std::ranges::fill(rowPixels(this->mImage, row).subspan(x, cells), colors.at(i - start));
		}

		column = ch == u'\t' ? (column / tabWidth + 1) * tabWidth : column + 1;
	}
}

QSGNode* TextMinimap::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* /*data*/) {
	// Qt blocks the GUI thread during scene-graph synchronization.
	auto* node = static_cast<TextMinimapNode*>(oldNode); // NOLINT
	auto* window = this->window();

	if (this->mImage.isNull() || !window) {
		delete node;
		return nullptr;
	}

	if (!node || !node->firstChild() || this->mImageChanged) {
		auto* texture = window->createTextureFromImage(this->mImage);
		if (!texture) {
			delete node;
			return nullptr;
		}

		if (!node) node = new TextMinimapNode(window);

		auto dpr = this->mImage.devicePixelRatio();
		node->setImage(texture, QRectF(0, 0, this->mImage.width() / dpr, this->mImage.height() / dpr));
		this->mImageChanged = false;
	}
	return node;
}

void TextMinimap::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
	this->QQuickItem::geometryChange(newGeometry, oldGeometry);
	if (newGeometry.size() == oldGeometry.size()) return;

	this->updateSlider();
	this->invalidate();
}

void TextMinimap::itemChange(ItemChange change, const ItemChangeData& value) {
	this->QQuickItem::itemChange(change, value);

	switch (change) {
	case QQuickItem::ItemVisibleHasChanged:
		if (value.boolValue) this->invalidate();
		else this->release();
		break;
	case QQuickItem::ItemSceneChange:
		this->release();
		this->watchWindow(value.window);
		if (value.window) this->schedule();
		break;
	case QQuickItem::ItemDevicePixelRatioHasChanged: this->invalidate(); break;
	default: break;
	}
}

void TextMinimap::releaseResources() {
	this->QQuickItem::releaseResources();
	this->release();
}

void TextMinimap::setColor(const QColor& color) {
	if (color == this->mColor) return;
	this->mColor = color;
	this->invalidate();
	emit this->colorChanged();
}

void TextMinimap::setLineHeight(qreal lineHeight) {
	lineHeight = std::max(lineHeight, 1.0);
	if (lineHeight == this->mLineHeight) return;
	this->mLineHeight = lineHeight;
	this->updateSlider();
	this->invalidate();
	emit this->lineHeightChanged();
}

void TextMinimap::setCharWidth(qreal charWidth) {
	charWidth = std::max(charWidth, 1.0);
	if (charWidth == this->mCharWidth) return;
	this->mCharWidth = charWidth;
	this->invalidate();
	emit this->charWidthChanged();
}

void TextMinimap::setTabWidth(qint32 tabWidth) {
	tabWidth = std::max(tabWidth, 1);
	if (tabWidth == this->mTabWidth) return;
	this->mTabWidth = tabWidth;
	this->invalidate();
	emit this->tabWidthChanged();
}

void TextMinimap::setContentY(qreal contentY) {
	if (contentY == this->mContentY) return;
	this->mContentY = contentY;
	this->updateSlider();
	emit this->contentYChanged();
}

void TextMinimap::setContentHeight(qreal contentHeight) {
	if (contentHeight == this->mContentHeight) return;
	this->mContentHeight = contentHeight;
	this->updateSlider();
	emit this->contentHeightChanged();
}

void TextMinimap::setViewportHeight(qreal viewportHeight) {
	if (viewportHeight == this->mViewportHeight) return;
	this->mViewportHeight = viewportHeight;
	this->updateSlider();
	emit this->viewportHeightChanged();
}

void TextMinimap::setDocumentY(qreal documentY) {
	if (documentY == this->mDocumentY) return;
	this->mDocumentY = documentY;
	this->updateSlider();
	this->invalidate();
	emit this->documentYChanged();
}

} // namespace qs::widgets
