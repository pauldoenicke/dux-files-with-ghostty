#include "toplevel.hpp"

#include <qguiapplication.h>
#include <qnamespace.h>
#include <qobject.h>
#include <qpointer.h>
#include <qqml.h>
#include <qsignalspy.h>
#include <qstring.h>
#include <qtest.h>
#include <qtestcase.h>
#include <qtypes.h>
#include <qwindow.h>

#include "../../../core/region.hpp"
#include "../../../window/floatingwindow.hpp"
#include "../../../window/proxywindow.hpp"
#include "../background_effect.hpp"
#include "../toplevel.hpp"

using namespace Qt::StringLiterals;
using qs::wayland::fallback::BackgroundEffect;
using qs::wayland::fallback::Toplevel;
using qs::wayland::fallback::ToplevelManager;

namespace {
const auto APP_ID = u"dev.duxlabs.test"_s; // NOLINT

qsizetype toplevelCount() { return ToplevelManager::instance()->toplevels()->valueList().size(); }
} // namespace

void TestFallbackToplevel::initTestCase() { QGuiApplication::setDesktopFileName(APP_ID); }

// The manager is created on first use, which the calendar does long after its window is up.
void TestFallbackToplevel::picksUpShownWindows() {
	auto window = QWindow();
	window.setTitle("first");
	window.show();

	auto* manager = ToplevelManager::instance();
	QCOMPARE(toplevelCount(), 1);

	auto* toplevel = manager->forWindow(&window);
	QVERIFY(toplevel);
	QCOMPARE(toplevel->appId(), APP_ID);
	QCOMPARE(toplevel->title(), "first");
	QVERIFY(!toplevel->parentToplevel());
}

void TestFallbackToplevel::listsFloatingWindows() {
	auto window = ProxyFloatingWindow();
	window.reload(nullptr);
	QVERIFY(window.backingWindow()->isVisible());

	auto* toplevel = ToplevelManager::instance()->forWindow(window.backingWindow());
	QVERIFY(toplevel);
	QCOMPARE(toplevelCount(), 1);
	QCOMPARE(toplevel->appId(), APP_ID);

	const auto appIdChanges = QSignalSpy(toplevel, &Toplevel::appIdChanged);
	window.bAppId = u"dev.duxlabs.other"_s;
	QCOMPARE(appIdChanges.count(), 1);
	QCOMPARE(toplevel->appId(), "dev.duxlabs.other");
}

void TestFallbackToplevel::skipsPopups() {
	auto window = QWindow();
	window.show();

	auto popup = QWindow();
	popup.setFlags(Qt::ToolTip);
	popup.setTransientParent(&window);
	popup.show();

	QCOMPARE(toplevelCount(), 1);
	QVERIFY(!ToplevelManager::instance()->forWindow(&popup));
}

void TestFallbackToplevel::followsWindowState() {
	auto window = QWindow();
	window.show();

	auto* toplevel = ToplevelManager::instance()->forWindow(&window);
	QVERIFY(toplevel);

	const auto maximizedChanges = QSignalSpy(toplevel, &Toplevel::maximizedChanged);
	toplevel->setMaximized(true);
	QTRY_VERIFY(toplevel->maximized());
	QTRY_COMPARE(maximizedChanges.count(), 1);
	QVERIFY(window.windowStates().testFlag(Qt::WindowMaximized));

	const auto minimizedChanges = QSignalSpy(toplevel, &Toplevel::minimizedChanged);
	window.setWindowStates(window.windowStates() | Qt::WindowMinimized);
	QTRY_VERIFY(toplevel->minimized());
	QTRY_COMPARE(minimizedChanges.count(), 1);
	QVERIFY(toplevel->maximized());
}

void TestFallbackToplevel::activateRestores() {
	auto window = QWindow();
	window.show();

	auto* toplevel = ToplevelManager::instance()->forWindow(&window);
	QVERIFY(toplevel);

	toplevel->setMinimized(true);
	QTRY_VERIFY(toplevel->minimized());

	toplevel->activate();
	QTRY_VERIFY(!toplevel->minimized());
	QVERIFY(!window.windowStates().testFlag(Qt::WindowMinimized));
}

void TestFallbackToplevel::closesHiddenWindows() {
	auto window = QWindow();
	window.show();

	const auto toplevel = QPointer(ToplevelManager::instance()->forWindow(&window));
	QVERIFY(toplevel);

	const auto closes = QSignalSpy(toplevel, &Toplevel::closed);
	window.hide();
	QCOMPARE(closes.count(), 1);
	QCOMPARE(toplevelCount(), 0);
	QTRY_VERIFY(!toplevel);

	window.show();
	QCOMPARE(toplevelCount(), 1);
}

// A handler of closed() or a queued call still holds the toplevel after its window is gone.
void TestFallbackToplevel::survivesWindowDestruction() {
	auto* window = new QWindow();
	window->show();

	const auto toplevel = QPointer(ToplevelManager::instance()->forWindow(window));
	QVERIFY(toplevel);

	delete window;
	QCOMPARE(toplevelCount(), 0);
	QVERIFY(toplevel);

	toplevel->activate();
	toplevel->setMinimized(true);
	toplevel->close();
	QCOMPARE(toplevel->title(), QString());
	QVERIFY(!toplevel->activated());
	QVERIFY(toplevel->screens().isEmpty());
	QVERIFY(!toplevel->parentToplevel());

	QTRY_VERIFY(!toplevel);
}

void TestFallbackToplevel::storesBlurRegion() {
	auto window = ProxyWindowBase();
	const auto notAWindow = QObject();
	QVERIFY(!qmlAttachedPropertiesObject<BackgroundEffect>(&notAWindow));

	auto* effect =
	    qobject_cast<BackgroundEffect*>(qmlAttachedPropertiesObject<BackgroundEffect>(&window));
	QVERIFY(effect);

	const auto changes = QSignalSpy(effect, &BackgroundEffect::blurRegionChanged);
	auto* region = new PendingRegion();
	effect->setBlurRegion(region);
	QCOMPARE(effect->blurRegion(), region);
	QCOMPARE(changes.count(), 1);

	delete region;
	QVERIFY(!effect->blurRegion());
	QCOMPARE(changes.count(), 2);
}

QTEST_MAIN(TestFallbackToplevel);
