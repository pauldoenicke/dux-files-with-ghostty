#pragma once

#include <qobject.h>
#include <qpointer.h>
#include <qqmlintegration.h>
#include <qtmetamacros.h>

#include "../../core/region.hpp"

namespace qs::wayland::fallback {

///! Background blur for a window.
/// The stand-in for the wayland type of the same name, so a window that sets a blur
/// region loads here too. Blur is not implemented outside of wayland and the region
/// has no effect.
class BackgroundEffect: public QObject {
	Q_OBJECT;
	// clang-format off
	/// Region to blur behind the surface. Stored and otherwise ignored.
	Q_PROPERTY(PendingRegion* blurRegion READ blurRegion WRITE setBlurRegion NOTIFY blurRegionChanged);
	// clang-format on
	QML_ELEMENT;
	QML_UNCREATABLE("BackgroundEffect can only be used as an attached object.");
	QML_ATTACHED(BackgroundEffect);

public:
	explicit BackgroundEffect(QObject* window): QObject(window) {}

	[[nodiscard]] PendingRegion* blurRegion() const;
	void setBlurRegion(PendingRegion* region);

	static BackgroundEffect* qmlAttachedProperties(QObject* object);

signals:
	void blurRegionChanged();

private slots:
	void onBlurRegionDestroyed();

private:
	QPointer<PendingRegion> mBlurRegion;
};

} // namespace qs::wayland::fallback
