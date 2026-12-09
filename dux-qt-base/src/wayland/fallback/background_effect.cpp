#include "background_effect.hpp"

#include <qobject.h>
#include <qtmetamacros.h>

#include "../../core/region.hpp"
#include "../../window/proxywindow.hpp"

namespace qs::wayland::fallback {

PendingRegion* BackgroundEffect::blurRegion() const { return this->mBlurRegion; }

void BackgroundEffect::setBlurRegion(PendingRegion* region) {
	if (region == this->mBlurRegion) return;

	if (this->mBlurRegion) QObject::disconnect(this->mBlurRegion, nullptr, this, nullptr);
	this->mBlurRegion = region;

	if (region) {
		QObject::connect(region, &QObject::destroyed, this, &BackgroundEffect::onBlurRegionDestroyed);
	}

	emit this->blurRegionChanged();
}

BackgroundEffect* BackgroundEffect::qmlAttachedProperties(QObject* object) {
	auto* window = ProxyWindowBase::forObject(object);
	if (!window) return nullptr;
	return new BackgroundEffect(window);
}

void BackgroundEffect::onBlurRegionDestroyed() { emit this->blurRegionChanged(); }

} // namespace qs::wayland::fallback
