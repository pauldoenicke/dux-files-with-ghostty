#pragma once

#include <qobject.h>
#include <qtmetamacros.h>

class TestFallbackToplevel: public QObject {
	Q_OBJECT;

private slots:
	static void initTestCase();
	static void picksUpShownWindows();
	static void listsFloatingWindows();
	static void skipsPopups();
	static void followsWindowState();
	static void activateRestores();
	static void closesHiddenWindows();
	static void survivesWindowDestruction();
	static void storesBlurRegion();
};
