#include "toplevel.hpp"

#include <qcoreapplication.h>
#include <qcoreevent.h>
#include <qguiapplication.h>
#include <qlist.h>
#include <qnamespace.h>
#include <qobject.h>
#include <qrect.h>
#include <qstring.h>
#include <qtmetamacros.h>
#include <qwindow.h>

#include "../../core/model.hpp"
#include "../../core/qmlglobal.hpp"
#include "../../core/qmlscreen.hpp"
#include "../../window/floatingwindow.hpp"
#include "../../window/proxywindow.hpp"

namespace qs::wayland::fallback {

namespace {

bool isToplevel(const QWindow* window) {
	if (!window->isTopLevel() || !window->isVisible()) return false;
	return window->type() == Qt::Window || window->type() == Qt::Dialog;
}

} // namespace

Toplevel::Toplevel(QWindow* window, QObject* parent)
    : QObject(parent)
    , window(window)
    , states(window->windowStates()) {
	// clang-format off
	QObject::connect(window, &QWindow::windowTitleChanged, this, &Toplevel::titleChanged);
	QObject::connect(window, &QWindow::activeChanged, this, &Toplevel::activatedChanged);
	QObject::connect(window, &QWindow::screenChanged, this, &Toplevel::screensChanged);
	QObject::connect(window, &QWindow::transientParentChanged, this, &Toplevel::parentChanged);
	QObject::connect(window, &QWindow::windowStateChanged, this, &Toplevel::onWindowStateChanged);
	// clang-format on

	if (auto* floating = this->floatingWindow()) {
		QObject::connect(floating, &ProxyFloatingWindow::appIdChanged, this, &Toplevel::appIdChanged);
	}
}

void Toplevel::activate() {
	if (!this->window) return;

	this->setState(Qt::WindowMinimized, false);
	this->window->raise();
	this->window->requestActivate();
}

void Toplevel::close() {
	if (this->window) this->window->close();
}

void Toplevel::fullscreenOn(QuickshellScreenInfo* screen) {
	if (!this->window) return;

	if (screen && screen->screen) this->window->setScreen(screen->screen);
	this->setState(Qt::WindowFullScreen, true);
}

void Toplevel::setRectangle(QObject* /*window*/, QRect /*rect*/) {}
void Toplevel::unsetRectangle() {}

QString Toplevel::appId() const {
	if (auto* floating = this->floatingWindow()) {
		const auto appId = floating->bAppId.value();
		if (!appId.isEmpty()) return appId;
	}

	return QGuiApplication::desktopFileName();
}

QString Toplevel::title() const { return this->window ? this->window->title() : QString(); }

Toplevel* Toplevel::parentToplevel() const {
	if (!this->window) return nullptr;
	return ToplevelManager::instance()->forWindow(this->window->transientParent());
}

bool Toplevel::activated() const { return this->window && this->window->isActive(); }

QList<QuickshellScreenInfo*> Toplevel::screens() const {
	if (!this->window) return {};

	auto* screen = QuickshellTracked::instance()->screenInfo(this->window->screen());
	if (!screen) return {};
	return {screen};
}

bool Toplevel::maximized() const { return this->hasState(Qt::WindowMaximized); }
void Toplevel::setMaximized(bool maximized) { this->setState(Qt::WindowMaximized, maximized); }

bool Toplevel::minimized() const { return this->hasState(Qt::WindowMinimized); }
void Toplevel::setMinimized(bool minimized) { this->setState(Qt::WindowMinimized, minimized); }

bool Toplevel::fullscreen() const { return this->hasState(Qt::WindowFullScreen); }
void Toplevel::setFullscreen(bool fullscreen) { this->setState(Qt::WindowFullScreen, fullscreen); }

void Toplevel::onWindowStateChanged() {
	if (!this->window) return;

	const auto changed = this->states ^ this->window->windowStates();
	this->states = this->window->windowStates();

	if (changed.testFlag(Qt::WindowMaximized)) emit this->maximizedChanged();
	if (changed.testFlag(Qt::WindowMinimized)) emit this->minimizedChanged();
	if (changed.testFlag(Qt::WindowFullScreen)) emit this->fullscreenChanged();
}

ProxyFloatingWindow* Toplevel::floatingWindow() const {
	auto* proxied = qobject_cast<ProxiedWindow*>(this->window.data());
	if (!proxied) return nullptr;
	return qobject_cast<ProxyFloatingWindow*>(proxied->proxy());
}

bool Toplevel::hasState(Qt::WindowState state) const {
	return this->window && this->window->windowStates().testFlag(state);
}

void Toplevel::setState(Qt::WindowState state, bool enabled) {
	if (!this->window || this->hasState(state) == enabled) return;
	this->window->setWindowStates(this->window->windowStates().setFlag(state, enabled));
}

ToplevelManager::ToplevelManager() {
	QCoreApplication::instance()->installEventFilter(this);

	QObject::connect(
	    static_cast<QGuiApplication*>(QCoreApplication::instance()), // NOLINT
	    &QGuiApplication::focusWindowChanged,
	    this,
	    &ToplevelManager::onFocusWindowChanged
	);

	for (auto* window: QGuiApplication::topLevelWindows()) this->track(window);
	this->onFocusWindowChanged(QGuiApplication::focusWindow());
}

ToplevelManager* ToplevelManager::instance() {
	static auto* instance = new ToplevelManager(); // NOLINT
	return instance;
}

Toplevel* ToplevelManager::forWindow(QWindow* window) const { return this->windows.value(window); }
ObjectModel<Toplevel>* ToplevelManager::toplevels() { return &this->mToplevels; }
Toplevel* ToplevelManager::activeToplevel() const { return this->mActiveToplevel; }

// Windows have no creation signal to follow, so they are picked up as they are shown.
bool ToplevelManager::eventFilter(QObject* object, QEvent* event) {
	if (event->type() != QEvent::Show) return false;

	if (auto* window = qobject_cast<QWindow*>(object)) this->track(window);
	return false;
}

void ToplevelManager::onWindowVisibleChanged(bool visible) {
	if (visible) return;

	auto* window = qobject_cast<QWindow*>(this->sender());
	QObject::disconnect(window, nullptr, this, nullptr);
	this->untrack(window);
}

// Only the QObject is left of the window by now, which is all the lookup needs.
void ToplevelManager::onWindowDestroyed(QObject* object) {
	this->untrack(static_cast<QWindow*>(object)); // NOLINT
}

void ToplevelManager::onFocusWindowChanged(QWindow* window) {
	// Focus in a popup leaves the toplevel it belongs to active.
	while (window && !this->windows.contains(window)) window = window->transientParent();
	this->setActiveToplevel(this->forWindow(window));
}

void ToplevelManager::track(QWindow* window) {
	if (this->windows.contains(window) || !isToplevel(window)) return;

	auto* toplevel = new Toplevel(window, this);
	this->windows.insert(window, toplevel);

	// clang-format off
	QObject::connect(window, &QWindow::visibleChanged, this, &ToplevelManager::onWindowVisibleChanged);
	QObject::connect(window, &QObject::destroyed, this, &ToplevelManager::onWindowDestroyed);
	// clang-format on

	this->mToplevels.insertObject(toplevel);
	if (toplevel->activated()) this->setActiveToplevel(toplevel);
}

void ToplevelManager::untrack(QWindow* window) {
	auto* toplevel = this->windows.take(window);
	if (!toplevel) return;

	if (toplevel == this->mActiveToplevel) this->setActiveToplevel(nullptr);

	emit toplevel->closed();
	this->mToplevels.removeObject(toplevel);
	toplevel->deleteLater();
}

void ToplevelManager::setActiveToplevel(Toplevel* toplevel) {
	if (toplevel == this->mActiveToplevel) return;
	this->mActiveToplevel = toplevel;
	emit this->activeToplevelChanged();
}

ToplevelManagerQml::ToplevelManagerQml(QObject* parent): QObject(parent) {
	QObject::connect(
	    ToplevelManager::instance(),
	    &ToplevelManager::activeToplevelChanged,
	    this,
	    &ToplevelManagerQml::activeToplevelChanged
	);
}

ObjectModel<Toplevel>* ToplevelManagerQml::toplevels() {
	return ToplevelManager::instance()->toplevels();
}

Toplevel* ToplevelManagerQml::activeToplevel() {
	return ToplevelManager::instance()->activeToplevel();
}

} // namespace qs::wayland::fallback
