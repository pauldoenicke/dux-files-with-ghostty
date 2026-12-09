#pragma once

#include <qhash.h>
#include <qlist.h>
#include <qnamespace.h>
#include <qobject.h>
#include <qpointer.h>
#include <qqmlintegration.h>
#include <qrect.h>
#include <qstring.h>
#include <qtmetamacros.h>
#include <qwindow.h>

#include "../../core/doc.hpp"
#include "../../core/model.hpp"
#include "../../core/qmlscreen.hpp"

class ProxyFloatingWindow;

namespace qs::wayland::fallback {

///! Window of this application.
/// A window retrievable from the @@ToplevelManager. Without a toplevel management
/// protocol only the windows of this application are listed.
class Toplevel: public QObject {
	Q_OBJECT;
	/// The app id of the window, which is @@Quickshell.FloatingWindow.appId or the instance's.
	Q_PROPERTY(QString appId READ appId NOTIFY appIdChanged);
	Q_PROPERTY(QString title READ title NOTIFY titleChanged);
	/// The toplevel this one is transient for, otherwise null.
	Q_PROPERTY(qs::wayland::fallback::Toplevel* parent READ parentToplevel NOTIFY parentChanged);
	/// If the window is currently activated or focused.
	Q_PROPERTY(bool activated READ activated NOTIFY activatedChanged);
	/// The screen the window is on.
	Q_PROPERTY(QList<QuickshellScreenInfo*> screens READ screens NOTIFY screensChanged);
	Q_PROPERTY(bool maximized READ maximized WRITE setMaximized NOTIFY maximizedChanged);
	Q_PROPERTY(bool minimized READ minimized WRITE setMinimized NOTIFY minimizedChanged);
	Q_PROPERTY(bool fullscreen READ fullscreen WRITE setFullscreen NOTIFY fullscreenChanged);
	QML_ELEMENT;
	QML_UNCREATABLE("Toplevels must be acquired from the ToplevelManager.");

public:
	explicit Toplevel(QWindow* window, QObject* parent);

	/// Restores the window if it is minimized, raises it and requests focus for it.
	Q_INVOKABLE void activate();
	Q_INVOKABLE void close();
	Q_INVOKABLE void fullscreenOn(QuickshellScreenInfo* screen);
	/// Accepted for compatibility. There is nothing to hint the rectangle to.
	Q_INVOKABLE void setRectangle(QObject* window, QRect rect);
	Q_INVOKABLE void unsetRectangle();

	[[nodiscard]] QString appId() const;
	[[nodiscard]] QString title() const;
	[[nodiscard]] Toplevel* parentToplevel() const;
	[[nodiscard]] bool activated() const;
	[[nodiscard]] QList<QuickshellScreenInfo*> screens() const;

	[[nodiscard]] bool maximized() const;
	void setMaximized(bool maximized);

	[[nodiscard]] bool minimized() const;
	void setMinimized(bool minimized);

	[[nodiscard]] bool fullscreen() const;
	void setFullscreen(bool fullscreen);

signals:
	void closed();
	void appIdChanged();
	void titleChanged();
	void parentChanged();
	void activatedChanged();
	void screensChanged();
	void maximizedChanged();
	void minimizedChanged();
	void fullscreenChanged();

private slots:
	void onWindowStateChanged();

private:
	[[nodiscard]] ProxyFloatingWindow* floatingWindow() const;
	[[nodiscard]] bool hasState(Qt::WindowState state) const;
	void setState(Qt::WindowState state, bool enabled);

	QPointer<QWindow> window;
	Qt::WindowStates states;
};

class ToplevelManager: public QObject {
	Q_OBJECT;

public:
	static ToplevelManager* instance();

	[[nodiscard]] Toplevel* forWindow(QWindow* window) const;
	[[nodiscard]] ObjectModel<Toplevel>* toplevels();
	[[nodiscard]] Toplevel* activeToplevel() const;

	bool eventFilter(QObject* object, QEvent* event) override;

signals:
	void activeToplevelChanged();

private slots:
	void onWindowVisibleChanged(bool visible);
	void onWindowDestroyed(QObject* object);
	void onFocusWindowChanged(QWindow* window);

private:
	explicit ToplevelManager();

	void track(QWindow* window);
	void untrack(QWindow* window);
	void setActiveToplevel(Toplevel* toplevel);

	ObjectModel<Toplevel> mToplevels {this};
	QHash<QWindow*, Toplevel*> windows;
	Toplevel* mActiveToplevel = nullptr;
};

///! Exposes a list of Toplevels.
/// Exposes the windows of this application as @@Toplevel$s. On wayland the type of the
/// same name lists the windows of every application.
class ToplevelManagerQml: public QObject {
	Q_OBJECT;
	// clang-format off
	/// All toplevel windows of this application.
	QSDOC_TYPE_OVERRIDE(ObjectModel<qs::wayland::fallback::Toplevel>*);
	Q_PROPERTY(UntypedObjectModel* toplevels READ toplevels CONSTANT);
	/// Active toplevel or null.
	Q_PROPERTY(qs::wayland::fallback::Toplevel* activeToplevel READ activeToplevel NOTIFY activeToplevelChanged);
	// clang-format on
	QML_NAMED_ELEMENT(ToplevelManager);
	QML_SINGLETON;

public:
	explicit ToplevelManagerQml(QObject* parent = nullptr);

	[[nodiscard]] static ObjectModel<Toplevel>* toplevels();
	[[nodiscard]] static Toplevel* activeToplevel();

signals:
	void activeToplevelChanged();
};

} // namespace qs::wayland::fallback
