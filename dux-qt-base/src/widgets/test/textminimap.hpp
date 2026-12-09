#pragma once

#include <qobject.h>
#include <qtmetamacros.h>

class TestTextMinimap: public QObject {
	Q_OBJECT;

private slots:
	static void drawsCharactersInFormatColors();
	static void drawsFullWidthWithSurrogatePairs();
	static void windowFollowsScroll();
	static void editsRedrawOnlyTheirBlocks();
	static void scrollingMatchesAFullDraw();
	static void documentYStaysUnscaled();
	static void redrawsWhenWrappingChangesAtSameHeight();
	static void releasesWhenHiddenOrDetached();
	static void releasesWhenEditorWithExternalDocumentDies();
	static void releasesWhenWindowIsHidden();
};
