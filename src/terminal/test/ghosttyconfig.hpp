#pragma once

#include <qobject.h>
#include <qtmetamacros.h>

class TestGhosttyConfig: public QObject {
	Q_OBJECT;

private slots:
	static void readsValues();
	static void emptyValuesReset();
	static void ignoresBadValues();
	static void copyOnSelect_data();
	static void copyOnSelect();
	static void scrollMultiplier_data();
	static void scrollMultiplier();
	static void loadsFilesInOrder();
	static void followsIncludes();
	static void usesXdgConfigHome();
};
