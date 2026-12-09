#include "dbus_item_types.hpp"
#include <limits>

#include <qdbusargument.h>
#include <qdebug.h>
#include <qendian.h>
#include <qimage.h>
#include <qlogging.h>
#include <qmetatype.h>
#include <qsize.h>
#include <qtypes.h>

bool DBusSniIconPixmap::operator==(const DBusSniIconPixmap& other) const {
	return this->width == other.width && this->height == other.height && this->data == other.data;
}

bool DBusSniTooltip::operator==(const DBusSniTooltip& other) const {
	return this->icon == other.icon && this->title == other.title
	    && this->description == other.description && this->iconPixmaps == other.iconPixmaps;
}

bool DBusSniIconPixmap::isValid() const {
	if (this->width <= 0 || this->height <= 0) return false;
	// QImage rejects rows longer than an int.
	if (this->width > std::numeric_limits<int>::max() / 4) return false;
	return this->data.size() / 4 / this->width >= this->height;
}

const DBusSniIconPixmap*
closestIconPixmap(const DBusSniIconPixmapList& pixmaps, const QSize& size) {
	const DBusSniIconPixmap* ret = nullptr;
	auto retCovers = false;

	for (const auto& pixmap: pixmaps) {
		if (!pixmap.isValid()) continue;

		const auto covers = pixmap.width >= size.width() && pixmap.height >= size.height();
		const auto area = static_cast<qint64>(pixmap.width) * pixmap.height;

		if (ret != nullptr) {
			const auto retArea = static_cast<qint64>(ret->width) * ret->height;
			const auto better = covers ? !retCovers || area < retArea : !retCovers && area > retArea;
			if (!better) continue;
		}

		ret = &pixmap;
		retCovers = covers;
	}

	return ret;
}

QImage DBusSniIconPixmap::createImage() const {
	if (!this->isValid()) return QImage();

	auto image = QImage(this->width, this->height, QImage::Format_ARGB32);
	if (image.isNull()) return image;

	// The protocol sends ARGB32 in network byte order.
	const auto pixels = static_cast<qsizetype>(this->width) * this->height;
	qFromBigEndian<quint32>(this->data.constData(), pixels, image.bits());
	return image;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, DBusSniIconPixmap& pixmap) {
	argument.beginStructure();
	argument >> pixmap.width;
	argument >> pixmap.height;
	argument >> pixmap.data;
	argument.endStructure();
	return argument;
}

const QDBusArgument& operator<<(QDBusArgument& argument, const DBusSniIconPixmap& pixmap) {
	argument.beginStructure();
	argument << pixmap.width;
	argument << pixmap.height;
	argument << pixmap.data;
	argument.endStructure();
	return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, DBusSniIconPixmapList& pixmaps) {
	argument.beginArray();
	pixmaps.clear();

	while (!argument.atEnd()) {
		pixmaps.append(qdbus_cast<DBusSniIconPixmap>(argument));
	}

	argument.endArray();
	return argument;
}

const QDBusArgument& operator<<(QDBusArgument& argument, const DBusSniIconPixmapList& pixmaps) {
	argument.beginArray(qMetaTypeId<DBusSniIconPixmap>());

	for (const auto& pixmap: pixmaps) {
		argument << pixmap;
	}

	argument.endArray();
	return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, DBusSniTooltip& tooltip) {
	argument.beginStructure();
	argument >> tooltip.icon;
	argument >> tooltip.iconPixmaps;
	argument >> tooltip.title;
	argument >> tooltip.description;
	argument.endStructure();
	return argument;
}

const QDBusArgument& operator<<(QDBusArgument& argument, const DBusSniTooltip& tooltip) {
	argument.beginStructure();
	argument << tooltip.icon;
	argument << tooltip.iconPixmaps;
	argument << tooltip.title;
	argument << tooltip.description;
	argument.endStructure();
	return argument;
}

QDebug operator<<(QDebug debug, const DBusSniIconPixmap& pixmap) {
	debug.nospace() << "DBusSniIconPixmap(width=" << pixmap.width << ", height=" << pixmap.height
	                << ")";

	return debug;
}

QDebug operator<<(QDebug debug, const DBusSniTooltip& tooltip) {
	debug.nospace() << "DBusSniTooltip(title=" << tooltip.title
	                << ", description=" << tooltip.description << ", icon=" << tooltip.icon
	                << ", iconPixmaps=" << tooltip.iconPixmaps << ")";

	return debug;
}
