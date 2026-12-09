#pragma once

#include <qobject.h>
#include <qtmetamacros.h>

class TestPtySession: public QObject {
	Q_OBJECT;

private slots:
	static void reportsOutputAndExit();
	static void forwardsInput();
	static void appliesWindowSize();
	static void startsInDirectory();
	static void terminateReapsShell();
};
