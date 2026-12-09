#pragma once

#include <qobject.h>
#include <qtmetamacros.h>

class TestTrayIcon: public QObject {
	Q_OBJECT;

private slots:
	static void choosesPixmap_data(); // NOLINT(readability-identifier-naming)
	static void choosesPixmap();
	static void validates_data(); // NOLINT(readability-identifier-naming)
	static void validates();
	static void skipsInvalid();
	static void swapsByteOrder();
};
