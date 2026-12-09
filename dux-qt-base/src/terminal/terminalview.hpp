#pragma once

#include <array>
#include <optional>

#include <ghostty/vt.h>
#include <qclipboard.h>
#include <qcolor.h>
#include <qfont.h>
#include <qobject.h>
#include <qpoint.h>
#include <qqmlintegration.h>
#include <qquickpainteditem.h>
#include <qstring.h>
#include <qstringlist.h>
#include <qtmetamacros.h>
#include <qtimer.h>
#include <qtypes.h>
#include <qvariant.h>

#include "ghosttyconfig.hpp"
#include "ptysession.hpp"
#include "shellintegration.hpp"

namespace qs::terminal {

///! A terminal running the user's shell, emulated by libghostty-vt.
/// The shell starts on @@start() and lives until the item is destroyed, so hiding the item keeps
/// the session. Ghostty's shell integration is injected for bash, zsh and fish when Ghostty is
/// installed, which reports the shell's directory through @@currentDirectory and its prompt
/// through @@atPrompt.
///
/// Keys go to the terminal except @@passKeys, which reach the window's shortcuts. With
/// @@useGhosttyConfig the user's Ghostty config sets the font and behavior. Colors always come from
/// the properties here, so the terminal matches the app.
class TerminalView: public QQuickPaintedItem {
	Q_OBJECT;
	QML_ELEMENT;
	// clang-format off
	/// Shell to run. Empty or not executable falls back to the account's login shell, $SHELL, bash, sh.
	Q_PROPERTY(QString shell READ shell WRITE setShell NOTIFY shellChanged);
	/// Directory the shell starts in.
	Q_PROPERTY(QString initialDirectory READ initialDirectory WRITE setInitialDirectory NOTIFY initialDirectoryChanged);
	/// Variables removed from the shell's environment.
	Q_PROPERTY(QStringList unsetEnvironment READ unsetEnvironment WRITE setUnsetEnvironment NOTIFY unsetEnvironmentChanged);
	/// Key sequences the terminal leaves to the window, such as the shortcut hiding it.
	Q_PROPERTY(QStringList passKeys READ passKeys WRITE setPassKeys NOTIFY passKeysChanged);
	Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontChanged);
	Q_PROPERTY(qreal fontPixelSize READ fontPixelSize WRITE setFontPixelSize NOTIFY fontChanged);
	Q_PROPERTY(QColor foregroundColor READ foregroundColor WRITE setForegroundColor NOTIFY colorsChanged);
	Q_PROPERTY(QColor backgroundColor READ backgroundColor WRITE setBackgroundColor NOTIFY colorsChanged);
	Q_PROPERTY(QColor cursorColor READ cursorColor WRITE setCursorColor NOTIFY colorsChanged);
	Q_PROPERTY(QColor selectionColor READ selectionColor WRITE setSelectionColor NOTIFY colorsChanged);
	Q_PROPERTY(QColor selectedTextColor READ selectedTextColor WRITE setSelectedTextColor NOTIFY colorsChanged);
	/// Reads the font, cursor, scrollback, clipboard and mouse settings from Ghostty's config.
	Q_PROPERTY(bool useGhosttyConfig READ useGhosttyConfig WRITE setUseGhosttyConfig NOTIFY useGhosttyConfigChanged);
	/// Space between the grid and the item's edges.
	Q_PROPERTY(qreal padding READ padding WRITE setPadding NOTIFY paddingChanged);
	Q_PROPERTY(bool running READ running NOTIFY runningChanged);
	/// The shell's directory as it last reported it (OSC 7). Empty until it does.
	Q_PROPERTY(QString currentDirectory READ currentDirectory NOTIFY currentDirectoryChanged);
	/// True while the shell waits at an empty prompt (OSC 133) with no job in the foreground.
	Q_PROPERTY(bool atPrompt READ atPrompt NOTIFY promptChanged);
	/// True when the shell reports its prompt, so @@atPrompt can be trusted.
	Q_PROPERTY(bool shellIntegrated READ shellIntegrated NOTIFY runningChanged);
	Q_PROPERTY(QString title READ title NOTIFY titleChanged);
	Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged);
	// clang-format on

public:
	explicit TerminalView(QQuickItem* parent = nullptr);
	~TerminalView() override;
	Q_DISABLE_COPY_MOVE(TerminalView);

	/// Starts the shell once the item has a size. Does nothing while it runs.
	Q_INVOKABLE void start();
	/// Ends the shell, clears the screen and starts a new one in @@initialDirectory.
	Q_INVOKABLE void restart();
	/// Changes the shell's directory once it waits at an empty prompt, now if it does.
	/// Returns false for a path that can't be typed safely or a shell without integration
	/// that is busy.
	Q_INVOKABLE bool changeDirectory(const QString& path);
	/// Pastes text the way a clipboard paste does. Returns false when the text could run
	/// commands outside a bracketed paste and @@allowUnsafe is false.
	Q_INVOKABLE bool paste(const QString& text, bool allowUnsafe = false);
	/// Copies the selection to the clipboard. Returns false without a selection.
	Q_INVOKABLE bool copy();
	Q_INVOKABLE void selectAll();
	Q_INVOKABLE void clearSelection();
	/// Rereads the Ghostty config.
	Q_INVOKABLE void reloadConfig();

	void paint(QPainter* painter) override;

	[[nodiscard]] QString shell() const { return this->mShell; }
	void setShell(const QString& shell);
	[[nodiscard]] QString initialDirectory() const { return this->mInitialDirectory; }
	void setInitialDirectory(const QString& directory);
	[[nodiscard]] QStringList unsetEnvironment() const { return this->mUnsetEnvironment; }
	void setUnsetEnvironment(const QStringList& names);
	[[nodiscard]] QStringList passKeys() const { return this->mPassKeys; }
	void setPassKeys(const QStringList& keys);
	[[nodiscard]] QString fontFamily() const { return this->mFont.family(); }
	void setFontFamily(const QString& family);
	[[nodiscard]] qreal fontPixelSize() const { return this->mFont.pixelSize(); }
	void setFontPixelSize(qreal size);
	[[nodiscard]] QColor foregroundColor() const { return this->mForeground; }
	void setForegroundColor(const QColor& color);
	[[nodiscard]] QColor backgroundColor() const { return this->mBackground; }
	void setBackgroundColor(const QColor& color);
	[[nodiscard]] QColor cursorColor() const { return this->mCursor; }
	void setCursorColor(const QColor& color);
	[[nodiscard]] bool useGhosttyConfig() const { return this->mUseGhosttyConfig; }
	void setUseGhosttyConfig(bool use);
	[[nodiscard]] QColor selectionColor() const { return this->mSelection; }
	void setSelectionColor(const QColor& color);
	[[nodiscard]] QColor selectedTextColor() const { return this->mSelectedText; }
	void setSelectedTextColor(const QColor& color);
	[[nodiscard]] qreal padding() const { return this->mPadding; }
	void setPadding(qreal padding);
	[[nodiscard]] bool running() const { return this->pty->running(); }
	[[nodiscard]] QString currentDirectory() const { return this->mCurrentDirectory; }
	[[nodiscard]] bool atPrompt() const;
	[[nodiscard]] bool shellIntegrated() const { return this->mIntegrated; }
	[[nodiscard]] QString title() const { return this->mTitle; }
	[[nodiscard]] bool hasSelection() const { return this->mHasSelection; }

	QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

signals:
	void shellChanged();
	void initialDirectoryChanged();
	void unsetEnvironmentChanged();
	void passKeysChanged();
	void fontChanged();
	void colorsChanged();
	void useGhosttyConfigChanged();
	void selectionChanged();
	void paddingChanged();
	void runningChanged();
	void currentDirectoryChanged();
	void promptChanged();
	void titleChanged();
	void exited(int exitCode);
	void bell();
	/// A paste that could run commands was held back. Call @@paste() with allowUnsafe to send it.
	void unsafePasteRequested(const QString& text);

protected:
	bool event(QEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;
	void keyReleaseEvent(QKeyEvent* event) override;
	void focusInEvent(QFocusEvent* event) override;
	void focusOutEvent(QFocusEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;
	void mouseDoubleClickEvent(QMouseEvent* event) override;
	void hoverMoveEvent(QHoverEvent* event) override;
	void wheelEvent(QWheelEvent* event) override;
	void inputMethodEvent(QInputMethodEvent* event) override;
	void itemChange(ItemChange change, const ItemChangeData& value) override;
	void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

private slots:
	void onReceived(const QByteArray& data);
	void onFinished(int exitCode);

private:
	static void onWritePty(GhosttyTerminal terminal, void* userdata, const uint8_t* data, size_t len);
	static void onPwdChanged(GhosttyTerminal terminal, void* userdata);
	static void onTitleChanged(GhosttyTerminal terminal, void* userdata);
	static void onBell(GhosttyTerminal terminal, void* userdata);
	static bool onSize(GhosttyTerminal terminal, void* userdata, GhosttySizeReportSize* out);
	static void
	onSemanticPrompt(GhosttyTerminal terminal, void* userdata, const GhosttyTerminalSemanticPrompt* event);
	static void onClipboardWrite(GhosttyTerminal terminal, void* userdata, const GhosttyClipboardWrite* write);

	void spawn();
	void updateMetrics();
	void updateGrid();
	void applySettings();
	void sendKey(QKeyEvent* event, GhosttyKeyAction action);
	void sendEncodedKey(GhosttyKey key, GhosttyMods mods);
	void sendFocus(bool focused);
	void sendText(const QString& text);
	void scrollToBottom();
	void scrollBy(GhosttyTerminalScrollViewport scroll);
	bool handleShortcut(QKeyEvent* event);

	[[nodiscard]] bool reportsMouse(Qt::KeyboardModifiers modifiers) const;
	void sendMouse(
	    GhosttyMouseAction action,
	    GhosttyMouseButton button,
	    QPointF position,
	    Qt::KeyboardModifiers modifiers,
	    Qt::MouseButtons held
	);
	[[nodiscard]] GhosttyPointCoordinate cellAt(QPointF position) const;
	[[nodiscard]] std::optional<GhosttyGridRef> refAt(QPointF position) const;
	[[nodiscard]] GhosttySelectionGestureGeometry gestureGeometry() const;
	void pressSelection(QMouseEvent* event);
	void dragSelection(QPointF position, Qt::KeyboardModifiers modifiers);
	void releaseSelection(QPointF position);
	void autoscrollSelection();
	void updateAutoscroll();
	void setSelection(const GhosttySelection* selection);
	void refreshSelection();
	[[nodiscard]] QString selectionText() const;
	void copyTo(CopyOnSelect target);
	void pasteFrom(QClipboard::Mode mode);

	void updateBlink();
	[[nodiscard]] QFont configuredFont() const;
	[[nodiscard]] bool cursorBlinks() const;
	[[nodiscard]] QRectF cursorRect() const;
	void flushPendingDirectory();
	[[nodiscard]] bool modeEnabled(GhosttyMode mode) const;
	[[nodiscard]] bool cursorAtInputStart() const;
	[[nodiscard]] bool isPassKey(QKeyEvent* event) const;

	GhosttyTerminal terminal = nullptr;
	GhosttyRenderState renderState = nullptr;
	GhosttyRenderStateRowIterator rowIterator = nullptr;
	GhosttyRenderStateRowCells rowCells = nullptr;
	GhosttyKeyEncoder keyEncoder = nullptr;
	GhosttyKeyEvent keyEvent = nullptr;
	GhosttyMouseEncoder mouseEncoder = nullptr;
	GhosttyMouseEvent mouseEvent = nullptr;
	GhosttySelectionGesture gesture = nullptr;
	GhosttySelectionGestureEvent gesturePress = nullptr;
	GhosttySelectionGestureEvent gestureDrag = nullptr;
	GhosttySelectionGestureEvent gestureRelease = nullptr;
	GhosttySelectionGestureEvent gestureTick = nullptr;
	GhosttyFormatter formatter = nullptr;
	PtySession* pty = nullptr;
	QTimer* autoscrollTimer = nullptr;
	QTimer* blinkTimer = nullptr;

	QString mShell;
	QString mInitialDirectory;
	QStringList mUnsetEnvironment;
	QStringList mPassKeys;
	QFont mFont;
	QColor mForeground = Qt::white;
	QColor mBackground = Qt::black;
	QColor mCursor = Qt::white;
	qreal mPadding = 0;
	bool mUseGhosttyConfig = false;
	QColor mSelection = Qt::white;
	QColor mSelectedText = Qt::black;
	GhosttyConfig mConfig;
	QString mCurrentDirectory;
	QString mTitle;
	QString mPendingDirectory;
	ShellKind mShellKind = ShellKind::Other;
	bool mIntegrated = false;
	bool mStartRequested = false;
	bool mAtInput = false;
	bool mPrimaryPrompt = true;
	bool mHasSelection = false;
	bool mSelecting = false;
	bool mBlinkOn = true;
	Qt::MouseButtons mReportedButtons;
	QPointF mPointer;
	QString mPreedit;
	qreal mWheelRemainder = 0;
	QPoint mInputStart {-1, -1};

	GridSize grid;
	qreal cellWidth = 0;
	qreal cellHeight = 0;
	qreal baseline = 0;
	std::array<QFont, 4> fonts;
};

} // namespace qs::terminal
