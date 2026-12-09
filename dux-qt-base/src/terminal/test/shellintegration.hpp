#pragma once

#include <qobject.h>
#include <qtmetamacros.h>

class TestShellIntegration: public QObject {
	Q_OBJECT;

private slots:
	static void pwdReports_data();
	static void pwdReports();
	static void cdCommands_data();
	static void cdCommands();
	static void shellFallsBack();
	static void bashGetsInjected();
	static void zshKeepsZdotdir();
	static void fishGetsDataDir();
	static void otherShellsRunPlain();
};
