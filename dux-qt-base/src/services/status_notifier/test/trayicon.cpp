#include "trayicon.hpp"

#include <qbytearray.h>
#include <qimage.h>
#include <qlist.h>
#include <qobject.h>
#include <qrgb.h>
#include <qsize.h>
#include <qtest.h>
#include <qtestcase.h>
#include <qtypes.h>

#include "../dbus_item_types.hpp"

namespace {
DBusSniIconPixmap pixmapOf(const QSize& size) {
	return {
	    .width = size.width(),
	    .height = size.height(),
	    .data = QByteArray(static_cast<qsizetype>(size.width()) * size.height() * 4, '\0'),
	};
}
} // namespace

void TestTrayIcon::choosesPixmap_data() {
	QTest::addColumn<QList<QSize>>("sizes");
	QTest::addColumn<QSize>("requested");
	QTest::addColumn<QSize>("expected");

	// clang-format off
	QTest::newRow("smallest covering") << QList<QSize>({{16, 16}, {128, 128}, {64, 64}, {32, 32}}) << QSize(48, 48) << QSize(64, 64);
	QTest::newRow("larger after covering") << QList<QSize>({{64, 64}, {128, 128}}) << QSize(48, 48) << QSize(64, 64);
	QTest::newRow("covering after small") << QList<QSize>({{16, 16}, {22, 22}, {64, 64}}) << QSize(48, 48) << QSize(64, 64);
	QTest::newRow("exact") << QList<QSize>({{128, 128}, {48, 48}, {64, 64}}) << QSize(48, 48) << QSize(48, 48);
	QTest::newRow("largest when none cover") << QList<QSize>({{16, 16}, {32, 32}, {22, 22}}) << QSize(96, 96) << QSize(32, 32);
	QTest::newRow("only one") << QList<QSize>({{16, 16}}) << QSize(96, 96) << QSize(16, 16);
	QTest::newRow("none") << QList<QSize>() << QSize(48, 48) << QSize();
	QTest::newRow("wide one covers one side") << QList<QSize>({{64, 16}, {48, 48}}) << QSize(48, 48) << QSize(48, 48);
	QTest::newRow("wide request") << QList<QSize>({{32, 32}, {64, 32}, {128, 64}}) << QSize(64, 24) << QSize(64, 32);
	QTest::newRow("largest area when none cover") << QList<QSize>({{40, 8}, {24, 24}}) << QSize(48, 48) << QSize(24, 24);
	// clang-format on
}

void TestTrayIcon::choosesPixmap() {
	QFETCH(const QList<QSize>, sizes);
	QFETCH(const QSize, requested);
	QFETCH(const QSize, expected);

	DBusSniIconPixmapList pixmaps;
	for (const auto& size: sizes) pixmaps.append(pixmapOf(size));

	const auto* pixmap = closestIconPixmap(pixmaps, requested);
	QCOMPARE(pixmap == nullptr ? QSize() : QSize(pixmap->width, pixmap->height), expected);
}

void TestTrayIcon::validates_data() {
	QTest::addColumn<qint32>("width");
	QTest::addColumn<qint32>("height");
	QTest::addColumn<qsizetype>("bytes");
	QTest::addColumn<bool>("valid");

	// clang-format off
	QTest::newRow("exact data") << 16 << 8 << static_cast<qsizetype>(16 * 8 * 4) << true;
	QTest::newRow("extra data") << 16 << 8 << static_cast<qsizetype>(16 * 8 * 4 + 3) << true;
	QTest::newRow("short data") << 16 << 8 << static_cast<qsizetype>(16 * 8 * 4 - 1) << false;
	QTest::newRow("zero width") << 0 << 8 << static_cast<qsizetype>(64) << false;
	QTest::newRow("negative height") << 8 << -1 << static_cast<qsizetype>(64) << false;
	QTest::newRow("product overflows") << 1600000000 << 1600000000 << static_cast<qsizetype>(16) << false;
	QTest::newRow("tall") << 1 << 2147483647 << static_cast<qsizetype>(16) << false;
	QTest::newRow("row overflows") << 2147483647 << 1 << static_cast<qsizetype>(16) << false;
	// clang-format on
}

// Another process sends the data, so a pixmap is only read when it holds enough bytes.
void TestTrayIcon::validates() {
	QFETCH(const qint32, width);
	QFETCH(const qint32, height);
	QFETCH(const qsizetype, bytes);
	QFETCH(const bool, valid);

	const auto pixmap = DBusSniIconPixmap {
	    .width = width,
	    .height = height,
	    .data = QByteArray(bytes, '\0'),
	};

	QCOMPARE(pixmap.isValid(), valid);
	QCOMPARE(pixmap.createImage().isNull(), !valid);
}

void TestTrayIcon::skipsInvalid() {
	auto truncated = pixmapOf(QSize(64, 64));
	truncated.data.truncate(4096);

	const auto pixmaps = DBusSniIconPixmapList({truncated, pixmapOf(QSize(16, 16))});
	const auto* pixmap = closestIconPixmap(pixmaps, QSize(48, 48));
	QVERIFY(pixmap != nullptr);
	QCOMPARE(pixmap->width, 16);
}

// The protocol sends ARGB32 in network byte order.
void TestTrayIcon::swapsByteOrder() {
	const auto pixmap = DBusSniIconPixmap {
	    .width = 2,
	    .height = 1,
	    .data = QByteArray::fromHex(
	        "ff102030"
	        "80405060"
	    ),
	};

	const auto image = pixmap.createImage();
	QCOMPARE(image.size(), QSize(2, 1));
	QCOMPARE(image.pixel(0, 0), qRgba(0x10, 0x20, 0x30, 0xff));
	QCOMPARE(image.pixel(1, 0), qRgba(0x40, 0x50, 0x60, 0x80));
}

QTEST_MAIN(TestTrayIcon);
