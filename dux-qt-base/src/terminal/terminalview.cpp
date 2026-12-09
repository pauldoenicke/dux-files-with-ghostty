#include "terminalview.hpp"
#include <algorithm>
#include <array>
#include <cmath>

#include <ghostty/vt.h>
#include <pwd.h>
#include <qbytearray.h>
#include <qclipboard.h>
#include <qcolor.h>
#include <qevent.h>
#include <qfont.h>
#include <qfontmetrics.h>
#include <qcursor.h>
#include <qguiapplication.h>
#include <qinputmethod.h>
#include <qkeysequence.h>
#include <qlogging.h>
#include <qloggingcategory.h>
#include <qnamespace.h>
#include <qobject.h>
#include <qpainter.h>
#include <qprocess.h>
#include <qquickitem.h>
#include <qquickpainteditem.h>
#include <qrect.h>
#include <qstring.h>
#include <qstylehints.h>
#include <qsysinfo.h>
#include <qtimer.h>
#include <qtypes.h>
#include <qvariant.h>
#include <unistd.h>

#include "../core/logcat.hpp"
#include "ghosttyconfig.hpp"
#include "keymap.hpp"
#include "ptysession.hpp"
#include "shellintegration.hpp"

namespace qs::terminal {

namespace {
QS_LOGGING_CATEGORY(logTerminal, "quickshell.terminal", QtWarningMsg);

constexpr size_t SCROLLBACK_BYTES = 10'000'000;
constexpr qreal DEFAULT_PIXEL_SIZE = 14;
constexpr qreal WHEEL_STEP = 120;
constexpr int BLINK_MS = 600;
constexpr int AUTOSCROLL_MS = 15;
constexpr quint64 NS_PER_MS = 1'000'000;
constexpr qreal FAINT_ALPHA = 0.5;
constexpr int GRAPHEME_CAP = 16;

GhosttyColorRgb toRgb(const QColor& color) {
	return GhosttyColorRgb {
	    .r = static_cast<uint8_t>(color.red()),
	    .g = static_cast<uint8_t>(color.green()),
	    .b = static_cast<uint8_t>(color.blue()),
	};
}

QColor toColor(GhosttyColorRgb rgb) { return {rgb.r, rgb.g, rgb.b}; }

QString fromGhostty(GhosttyString string) {
	return QString::fromUtf8(reinterpret_cast<const char*>(string.ptr), static_cast<qsizetype>(string.len));
}

GhosttyMods modsFrom(Qt::KeyboardModifiers modifiers) {
	GhosttyMods mods = 0;
	if (modifiers & Qt::ShiftModifier) mods |= GHOSTTY_MODS_SHIFT;
	if (modifiers & Qt::ControlModifier) mods |= GHOSTTY_MODS_CTRL;
	if (modifiers & Qt::AltModifier) mods |= GHOSTTY_MODS_ALT;
	if (modifiers & Qt::MetaModifier) mods |= GHOSTTY_MODS_SUPER;
	return mods;
}

bool hasControlChars(const QString& text) {
	return std::ranges::any_of(text, [](QChar ch) { return ch.unicode() < 0x20 || ch.unicode() == 0x7f; });
}

quint32 unshiftedFor(QKeyEvent* event, GhosttyKey key) {
	auto qtKey = event->key();
	if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z) return 'a' + (qtKey - Qt::Key_A);
	if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9) return '0' + (qtKey - Qt::Key_0);

	auto text = event->text();
	auto plain = !(event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier));
	if (plain && text.size() == 1 && !hasControlChars(text)) return text.at(0).toLower().unicode();
	return unshiftedCodepoint(key);
}

GhosttyMouseButton mouseButton(Qt::MouseButton button) {
	switch (button) {
	case Qt::LeftButton: return GHOSTTY_MOUSE_BUTTON_LEFT;
	case Qt::RightButton: return GHOSTTY_MOUSE_BUTTON_RIGHT;
	case Qt::MiddleButton: return GHOSTTY_MOUSE_BUTTON_MIDDLE;
	default: return GHOSTTY_MOUSE_BUTTON_UNKNOWN;
	}
}

GhosttyCursorStyle cursorStyle(CursorShape shape) {
	switch (shape) {
	case CursorShape::Bar: return GHOSTTY_CURSOR_STYLE_BAR;
	case CursorShape::Underline: return GHOSTTY_CURSOR_STYLE_UNDERLINE;
	case CursorShape::BlockHollow: return GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW;
	case CursorShape::Block: break;
	}
	return GHOSTTY_CURSOR_STYLE_BLOCK;
}

QByteArray toBytes(const uint8_t* data, size_t len) {
	return {reinterpret_cast<const char*>(data), static_cast<qsizetype>(len)};
}

} // namespace

TerminalView::TerminalView(QQuickItem* parent): QQuickPaintedItem(parent) {
	this->setAcceptedMouseButtons(Qt::AllButtons);
	this->setAcceptHoverEvents(true);
	this->setFlag(QQuickItem::ItemAcceptsInputMethod, true);
	this->setCursor(Qt::IBeamCursor);
	this->setOpaquePainting(true);

	this->mFont.setFamily(QStringLiteral("monospace"));
	this->mFont.setStyleHint(QFont::Monospace);
	this->mFont.setFixedPitch(true);
	this->mFont.setKerning(false);
	this->mFont.setPixelSize(static_cast<int>(DEFAULT_PIXEL_SIZE));

	if (ghostty_terminal_new(nullptr, &this->terminal, 80, 24) != GHOSTTY_SUCCESS) {
		qCCritical(logTerminal) << "Could not create the terminal";
		return;
	}

	ghostty_terminal_set(this->terminal, GHOSTTY_TERMINAL_OPT_USERDATA, this);
	ghostty_terminal_set(
	    this->terminal,
	    GHOSTTY_TERMINAL_OPT_WRITE_PTY,
	    reinterpret_cast<const void*>(&TerminalView::onWritePty)
	);
	ghostty_terminal_set(
	    this->terminal,
	    GHOSTTY_TERMINAL_OPT_PWD_CHANGED,
	    reinterpret_cast<const void*>(&TerminalView::onPwdChanged)
	);
	ghostty_terminal_set(
	    this->terminal,
	    GHOSTTY_TERMINAL_OPT_TITLE_CHANGED,
	    reinterpret_cast<const void*>(&TerminalView::onTitleChanged)
	);
	ghostty_terminal_set(this->terminal, GHOSTTY_TERMINAL_OPT_BELL, reinterpret_cast<const void*>(&TerminalView::onBell));
	ghostty_terminal_set(this->terminal, GHOSTTY_TERMINAL_OPT_SIZE, reinterpret_cast<const void*>(&TerminalView::onSize));
	ghostty_terminal_set(
	    this->terminal,
	    GHOSTTY_TERMINAL_OPT_SEMANTIC_PROMPT,
	    reinterpret_cast<const void*>(&TerminalView::onSemanticPrompt)
	);

	ghostty_terminal_set(
	    this->terminal,
	    GHOSTTY_TERMINAL_OPT_CLIPBOARD_WRITE,
	    reinterpret_cast<const void*>(&TerminalView::onClipboardWrite)
	);

	ghostty_render_state_new(nullptr, &this->renderState);
	ghostty_render_state_row_iterator_new(nullptr, &this->rowIterator);
	ghostty_render_state_row_cells_new(nullptr, &this->rowCells);
	ghostty_key_encoder_new(nullptr, &this->keyEncoder);
	ghostty_key_event_new(nullptr, &this->keyEvent);

	ghostty_mouse_encoder_new(nullptr, &this->mouseEncoder);
	ghostty_mouse_event_new(nullptr, &this->mouseEvent);
	auto trackLastCell = true;
	ghostty_mouse_encoder_set(this->mouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_TRACK_LAST_CELL, &trackLastCell);

	ghostty_selection_gesture_new(nullptr, &this->gesture);
	ghostty_selection_gesture_event_new(nullptr, &this->gesturePress, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_PRESS);
	ghostty_selection_gesture_event_new(nullptr, &this->gestureDrag, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_DRAG);
	ghostty_selection_gesture_event_new(nullptr, &this->gestureRelease, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_RELEASE);
	ghostty_selection_gesture_event_new(
	    nullptr,
	    &this->gestureTick,
	    GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_AUTOSCROLL_TICK
	);

	ghostty_formatter_terminal_new(nullptr, &this->formatter, this->terminal);
	auto plain = GHOSTTY_FORMATTER_FORMAT_PLAIN;
	auto yes = true;
	ghostty_formatter_set(this->formatter, GHOSTTY_FORMATTER_OPT_EMIT, &plain);
	ghostty_formatter_set(this->formatter, GHOSTTY_FORMATTER_OPT_UNWRAP, &yes);
	ghostty_formatter_set(this->formatter, GHOSTTY_FORMATTER_OPT_TRIM, &yes);

	this->autoscrollTimer = new QTimer(this);
	this->autoscrollTimer->setInterval(AUTOSCROLL_MS);
	QObject::connect(this->autoscrollTimer, &QTimer::timeout, this, &TerminalView::autoscrollSelection);

	this->blinkTimer = new QTimer(this);
	this->blinkTimer->setInterval(BLINK_MS);
	QObject::connect(this->blinkTimer, &QTimer::timeout, this, [this]() {
		this->mBlinkOn = !this->mBlinkOn;
		this->update();
	});

	this->pty = new PtySession(this);
	QObject::connect(this->pty, &PtySession::received, this, &TerminalView::onReceived);
	QObject::connect(this->pty, &PtySession::finished, this, &TerminalView::onFinished);

	this->applySettings();
	this->updateMetrics();
}

TerminalView::~TerminalView() {
	QObject::disconnect(this->pty, nullptr, this, nullptr);
	delete this->pty;

	ghostty_formatter_free(this->formatter);
	ghostty_selection_gesture_event_free(this->gestureTick);
	ghostty_selection_gesture_event_free(this->gestureRelease);
	ghostty_selection_gesture_event_free(this->gestureDrag);
	ghostty_selection_gesture_event_free(this->gesturePress);
	ghostty_selection_gesture_free(this->gesture, this->terminal);
	ghostty_mouse_event_free(this->mouseEvent);
	ghostty_mouse_encoder_free(this->mouseEncoder);
	ghostty_key_event_free(this->keyEvent);
	ghostty_key_encoder_free(this->keyEncoder);
	ghostty_render_state_row_cells_free(this->rowCells);
	ghostty_render_state_row_iterator_free(this->rowIterator);
	ghostty_render_state_free(this->renderState);
	ghostty_terminal_free(this->terminal);
}

void TerminalView::start() {
	this->mStartRequested = true;
	this->spawn();
}

void TerminalView::restart() {
	this->mStartRequested = false;
	QObject::disconnect(this->pty, &PtySession::finished, this, &TerminalView::onFinished);
	this->pty->terminate();
	QObject::connect(this->pty, &PtySession::finished, this, &TerminalView::onFinished);

	ghostty_selection_gesture_reset(this->gesture, this->terminal);
	this->autoscrollTimer->stop();
	this->mSelecting = false;
	ghostty_terminal_reset(this->terminal);
	this->refreshSelection();
	this->applySettings();
	this->mCurrentDirectory.clear();
	this->mPendingDirectory.clear();
	this->mTitle.clear();
	this->mAtInput = false;
	emit this->currentDirectoryChanged();
	emit this->titleChanged();
	emit this->runningChanged();
	this->start();
	this->update();
}

bool TerminalView::changeDirectory(const QString& path) {
	if (cdCommand(this->mShellKind, path).isEmpty()) return false;
	if (path == this->mCurrentDirectory) {
		this->mPendingDirectory.clear();
		return true;
	}

	if (!this->running()) {
		this->setInitialDirectory(path);
		return true;
	}

	if (this->mIntegrated) {
		this->mPendingDirectory = path;
		this->flushPendingDirectory();
		return true;
	}

	// Without prompt reports, clear the line first the way Dolphin does: Ctrl+E, Ctrl+U.
	if (!this->pty->shellInForeground()) return false;
	this->pty->write(QByteArrayLiteral("\x05\x15") + cdCommand(this->mShellKind, path));
	return true;
}

bool TerminalView::paste(const QString& text, bool allowUnsafe) {
	if (!this->running() || text.isEmpty()) return true;

	auto bytes = text.toUtf8();
	auto bracketed = this->modeEnabled(GHOSTTY_MODE_BRACKETED_PASTE);
	auto guarded = this->mConfig.pasteProtection && !(bracketed && this->mConfig.bracketedPasteSafe);
	if (guarded && !allowUnsafe && !ghostty_paste_is_safe(bytes.constData(), bytes.size())) return false;

	size_t needed = 0;
	auto result = ghostty_paste_encode(bytes.data(), bytes.size(), bracketed, nullptr, 0, &needed);
	if (result != GHOSTTY_OUT_OF_SPACE) return true;

	auto encoded = QByteArray(static_cast<qsizetype>(needed), '\0');
	result = ghostty_paste_encode(
	    bytes.data(),
	    bytes.size(),
	    bracketed,
	    reinterpret_cast<uint8_t*>(encoded.data()),
	    encoded.size(),
	    &needed
	);
	if (result != GHOSTTY_SUCCESS) return true;

	encoded.truncate(static_cast<qsizetype>(needed));
	this->pty->write(encoded);
	this->scrollToBottom();
	return true;
}

bool TerminalView::copy() {
	auto text = this->selectionText();
	if (text.isEmpty()) return false;
	QGuiApplication::clipboard()->setText(text, QClipboard::Clipboard);
	return true;
}

void TerminalView::selectAll() {
	auto selection = GhosttySelection();
	if (ghostty_terminal_select_all(this->terminal, &selection) != GHOSTTY_SUCCESS) return;
	this->setSelection(&selection);
}

void TerminalView::clearSelection() { this->setSelection(nullptr); }

void TerminalView::reloadConfig() {
	auto env = QProcessEnvironment::systemEnvironment();
	this->mConfig = this->mUseGhosttyConfig ? loadGhosttyConfig(env) : GhosttyConfig();
	this->applySettings();
	this->updateMetrics();
}

bool TerminalView::atPrompt() const {
	if (!this->mIntegrated || !this->mAtInput || !this->pty->shellInForeground()) return false;

	auto atPrompt = false;
	ghostty_terminal_get(this->terminal, GHOSTTY_TERMINAL_DATA_CURSOR_AT_PROMPT, &atPrompt);
	return atPrompt && this->cursorAtInputStart();
}

void TerminalView::spawn() {
	if (!this->mStartRequested || this->running() || this->grid.columns == 0) return;

	auto env = QProcessEnvironment::systemEnvironment();
	for (const auto& name: this->mUnsetEnvironment) env.remove(name);

	auto accountShell = QString();
	auto home = env.value(QStringLiteral("HOME"));
	if (auto* account = getpwuid(getuid())) {
		accountShell = QString::fromLocal8Bit(account->pw_shell);
		if (home.isEmpty()) home = QString::fromLocal8Bit(account->pw_dir);
	}

	auto program = resolveShell(this->mShell, accountShell, env.value(QStringLiteral("SHELL")));
	auto term = terminalName(env);
	auto command = shellCommand(program, env, findIntegrationDir(env), term, home, this->cursorBlinks());

	auto termName = term.toUtf8();
	auto termString = GhosttyString {
	    .ptr = reinterpret_cast<const uint8_t*>(termName.constData()),
	    .len = static_cast<size_t>(termName.size()),
	};
	ghostty_terminal_set(this->terminal, GHOSTTY_TERMINAL_OPT_TERMINFO_NAME, &termString);

	auto workdir = this->mInitialDirectory.isEmpty() ? home : this->mInitialDirectory;
	if (!this->pty->start(command, workdir, this->grid)) return;

	this->mShellKind = shellKind(program);
	this->mIntegrated = command.integrated;
	emit this->runningChanged();
}

void TerminalView::onReceived(const QByteArray& data) {
	auto previousDirectory = this->mCurrentDirectory;
	auto previousTitle = this->mTitle;

	ghostty_terminal_vt_write(
	    this->terminal,
	    reinterpret_cast<const uint8_t*>(data.constData()),
	    static_cast<size_t>(data.size())
	);

	if (this->mCurrentDirectory != previousDirectory) {
		if (this->mPendingDirectory == this->mCurrentDirectory) this->mPendingDirectory.clear();
		emit this->currentDirectoryChanged();
	}
	if (this->mTitle != previousTitle) emit this->titleChanged();

	this->flushPendingDirectory();
	this->refreshSelection();
	this->updateBlink();
	emit this->promptChanged();
	if (this->hasActiveFocus()) QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
	this->update();
}

void TerminalView::onFinished(int exitCode) {
	this->mAtInput = false;
	this->mIntegrated = false;
	this->mStartRequested = false;
	emit this->runningChanged();
	emit this->promptChanged();
	emit this->exited(exitCode);
}

void TerminalView::onWritePty(GhosttyTerminal /*terminal*/, void* userdata, const uint8_t* data, size_t len) {
	auto* self = static_cast<TerminalView*>(userdata);
	self->pty->write(QByteArray(reinterpret_cast<const char*>(data), static_cast<qsizetype>(len)));
}

void TerminalView::onPwdChanged(GhosttyTerminal terminal, void* userdata) {
	auto* self = static_cast<TerminalView*>(userdata);
	auto report = GhosttyString();
	if (ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_PWD, &report) != GHOSTTY_SUCCESS) return;

	auto path = pathFromPwdReport(fromGhostty(report), QSysInfo::machineHostName());
	if (!path.isEmpty()) self->mCurrentDirectory = path;
}

void TerminalView::onClipboardWrite(GhosttyTerminal /*terminal*/, void* userdata, const GhosttyClipboardWrite* write) {
	auto* self = static_cast<TerminalView*>(userdata);
	auto reply = GHOSTTY_INIT_SIZED(GhosttyClipboardWriteReply);
	reply.result = GHOSTTY_CLIPBOARD_WRITE_RESULT_DENIED;

	auto text = QString();
	auto found = write->contents_len == 0;
	for (size_t i = 0; i < write->contents_len && !found; ++i) {
		const auto& content = write->contents[i]; // NOLINT
		auto mime = fromGhostty(content.mime);
		if (mime != QLatin1String("text/plain") && !mime.startsWith(QLatin1String("text/plain;"))) continue;
		text = fromGhostty(content.data);
		found = true;
	}

	auto mode = write->location == GHOSTTY_CLIPBOARD_LOCATION_STANDARD ? QClipboard::Clipboard : QClipboard::Selection;
	auto* clipboard = QGuiApplication::clipboard();
	auto allowed = self->mConfig.clipboardWrite || write->granted;
	if (allowed && found && (mode == QClipboard::Clipboard || clipboard->supportsSelection())) {
		clipboard->setText(text, mode);
		reply.result = GHOSTTY_CLIPBOARD_WRITE_RESULT_SUCCESS;
	}
	write->reply(write, &reply);
}

void TerminalView::onTitleChanged(GhosttyTerminal terminal, void* userdata) {
	auto* self = static_cast<TerminalView*>(userdata);
	auto title = GhosttyString();
	if (ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_TITLE, &title) != GHOSTTY_SUCCESS) return;
	self->mTitle = fromGhostty(title);
}

void TerminalView::onBell(GhosttyTerminal /*terminal*/, void* userdata) {
	auto* self = static_cast<TerminalView*>(userdata);
	QMetaObject::invokeMethod(self, &TerminalView::bell, Qt::QueuedConnection);
}

bool TerminalView::onSize(GhosttyTerminal /*terminal*/, void* userdata, GhosttySizeReportSize* out) {
	auto* self = static_cast<TerminalView*>(userdata);
	out->rows = self->grid.rows;
	out->columns = self->grid.columns;
	out->cell_width = self->grid.cellWidth;
	out->cell_height = self->grid.cellHeight;
	return true;
}

void TerminalView::onSemanticPrompt(
    GhosttyTerminal terminal,
    void* userdata,
    const GhosttyTerminalSemanticPrompt* event
) {
	auto* self = static_cast<TerminalView*>(userdata);

	switch (event->kind) {
	case GHOSTTY_SEMANTIC_PROMPT_PROMPT_START:
		self->mAtInput = false;
		self->mPrimaryPrompt = event->prompt_kind == GHOSTTY_SEMANTIC_PROMPT_PROMPT_PRIMARY;
		break;
	case GHOSTTY_SEMANTIC_PROMPT_INPUT_START: {
		self->mAtInput = self->mPrimaryPrompt;
		uint16_t x = 0;
		uint16_t y = 0;
		ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_CURSOR_X, &x);
		ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_CURSOR_Y, &y);
		self->mInputStart = QPoint(x, y);
		break;
	}
	case GHOSTTY_SEMANTIC_PROMPT_OUTPUT_START:
	case GHOSTTY_SEMANTIC_PROMPT_COMMAND_END: self->mAtInput = false; break;
	default: break;
	}
}

void TerminalView::flushPendingDirectory() {
	if (this->mPendingDirectory.isEmpty() || !this->atPrompt()) return;

	auto command = cdCommand(this->mShellKind, this->mPendingDirectory);
	this->mPendingDirectory.clear();
	this->mAtInput = false;
	this->pty->write(command);
}

bool TerminalView::cursorAtInputStart() const {
	uint16_t x = 0;
	uint16_t y = 0;
	ghostty_terminal_get(this->terminal, GHOSTTY_TERMINAL_DATA_CURSOR_X, &x);
	ghostty_terminal_get(this->terminal, GHOSTTY_TERMINAL_DATA_CURSOR_Y, &y);
	return QPoint(x, y) == this->mInputStart;
}

bool TerminalView::modeEnabled(GhosttyMode mode) const {
	auto config = GhosttyTerminalModeConfig {.mode = mode, .value = false};
	return ghostty_terminal_get(this->terminal, GHOSTTY_TERMINAL_DATA_MODE, &config) == GHOSTTY_SUCCESS
	    && config.value;
}

bool TerminalView::isPassKey(QKeyEvent* event) const {
	auto pressed = QKeySequence(event->keyCombination());
	return std::ranges::any_of(this->mPassKeys, [&](const QString& key) {
		return QKeySequence(key).matches(pressed) == QKeySequence::ExactMatch;
	});
}

bool TerminalView::event(QEvent* event) {
	if (event->type() != QEvent::ShortcutOverride) return QQuickPaintedItem::event(event);

	auto* key = static_cast<QKeyEvent*>(event); // NOLINT
	if (this->isPassKey(key) || (key->key() == Qt::Key_Escape && this->atPrompt())) return false;
	key->accept();
	return true;
}

void TerminalView::keyPressEvent(QKeyEvent* event) {
	if (this->isPassKey(event)) {
		event->ignore();
		return;
	}

	if (this->handleShortcut(event)) return;

	if (event->key() == Qt::Key_Escape && this->atPrompt()) {
		event->ignore();
		return;
	}

	this->sendKey(event, event->isAutoRepeat() ? GHOSTTY_KEY_ACTION_REPEAT : GHOSTTY_KEY_ACTION_PRESS);
}

bool TerminalView::handleShortcut(QKeyEvent* event) {
	auto mods = event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
	auto rows = static_cast<intptr_t>(this->grid.rows);

	if (mods == (Qt::ControlModifier | Qt::ShiftModifier)) {
		switch (event->key()) {
		case Qt::Key_V: this->pasteFrom(QClipboard::Clipboard); return true;
		case Qt::Key_C: return this->copy();
		case Qt::Key_A: this->selectAll(); return true;
		default: return false;
		}
	}

	if (mods == Qt::ControlModifier && event->key() == Qt::Key_Insert) return this->copy();
	if (mods != Qt::ShiftModifier) return false;

	switch (event->key()) {
	case Qt::Key_Insert: this->pasteFrom(QClipboard::Selection); return true;
	case Qt::Key_PageUp:
		this->scrollBy({.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA, .value = {.delta = -rows}});
		return true;
	case Qt::Key_PageDown:
		this->scrollBy({.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA, .value = {.delta = rows}});
		return true;
	case Qt::Key_Home: this->scrollBy({.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_TOP, .value = {}}); return true;
	case Qt::Key_End: this->scrollBy({.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_BOTTOM, .value = {}}); return true;
	default: return false;
	}
}

void TerminalView::pasteFrom(QClipboard::Mode mode) {
	auto* clipboard = QGuiApplication::clipboard();
	if (mode == QClipboard::Selection && !clipboard->supportsSelection()) return;

	auto text = clipboard->text(mode);
	if (!this->paste(text)) emit this->unsafePasteRequested(text);
}

void TerminalView::keyReleaseEvent(QKeyEvent* event) {
	if (event->isAutoRepeat() || this->isPassKey(event)) return;
	this->sendKey(event, GHOSTTY_KEY_ACTION_RELEASE);
}

void TerminalView::sendKey(QKeyEvent* event, GhosttyKeyAction action) {
	if (!this->running()) return;

	auto key = keyFromScanCode(event->nativeScanCode());
	auto text = event->text();
	if (hasControlChars(text)) text.clear();
	if (key == GHOSTTY_KEY_UNIDENTIFIED && text.isEmpty()) return;

	auto mods = modsFrom(event->modifiers());
	auto utf8 = text.toUtf8();
	auto consumed = !utf8.isEmpty() && (mods & GHOSTTY_MODS_SHIFT) ? GHOSTTY_MODS_SHIFT : 0;

	ghostty_key_event_set_action(this->keyEvent, action);
	ghostty_key_event_set_key(this->keyEvent, key);
	ghostty_key_event_set_mods(this->keyEvent, mods);
	ghostty_key_event_set_consumed_mods(this->keyEvent, static_cast<GhosttyMods>(consumed));
	ghostty_key_event_set_composing(this->keyEvent, false);
	ghostty_key_event_set_unshifted_codepoint(this->keyEvent, unshiftedFor(event, key));
	ghostty_key_event_set_utf8(
	    this->keyEvent,
	    GhosttyString {.ptr = reinterpret_cast<const uint8_t*>(utf8.constData()), .len = static_cast<size_t>(utf8.size())}
	);
	ghostty_key_encoder_set_from_terminal(this->keyEncoder, this->terminal);

	auto buffer = std::array<uint8_t, 128>();
	size_t written = 0;
	if (ghostty_key_encoder_encode(this->keyEncoder, this->keyEvent, buffer.data(), buffer.size(), &written)
	    != GHOSTTY_SUCCESS)
	{
		return;
	}
	ghostty_key_event_set_utf8(this->keyEvent, GhosttyString {});
	if (written == 0) return;

	this->pty->write(toBytes(buffer.data(), written));
	if (action == GHOSTTY_KEY_ACTION_RELEASE) return;

	this->scrollToBottom();
	this->clearSelection();
	this->mBlinkOn = true;
	if (this->blinkTimer->isActive()) this->blinkTimer->start();
}

void TerminalView::sendText(const QString& text) {
	if (!this->running() || text.isEmpty()) return;

	auto utf8 = text.toUtf8();
	ghostty_key_event_set_action(this->keyEvent, GHOSTTY_KEY_ACTION_PRESS);
	ghostty_key_event_set_key(this->keyEvent, GHOSTTY_KEY_UNIDENTIFIED);
	ghostty_key_event_set_mods(this->keyEvent, 0);
	ghostty_key_event_set_consumed_mods(this->keyEvent, 0);
	ghostty_key_event_set_composing(this->keyEvent, false);
	ghostty_key_event_set_unshifted_codepoint(this->keyEvent, 0);
	ghostty_key_event_set_utf8(
	    this->keyEvent,
	    GhosttyString {.ptr = reinterpret_cast<const uint8_t*>(utf8.constData()), .len = static_cast<size_t>(utf8.size())}
	);
	ghostty_key_encoder_set_from_terminal(this->keyEncoder, this->terminal);

	auto encoded = QByteArray(utf8.size() * 4 + 64, '\0');
	size_t written = 0;
	auto result = ghostty_key_encoder_encode(
	    this->keyEncoder,
	    this->keyEvent,
	    reinterpret_cast<uint8_t*>(encoded.data()),
	    encoded.size(),
	    &written
	);
	ghostty_key_event_set_utf8(this->keyEvent, GhosttyString {});

	this->pty->write(result == GHOSTTY_SUCCESS && written > 0 ? encoded.left(static_cast<qsizetype>(written)) : utf8);
	this->scrollToBottom();
	this->clearSelection();
}

void TerminalView::sendEncodedKey(GhosttyKey key, GhosttyMods mods) {
	ghostty_key_event_set_action(this->keyEvent, GHOSTTY_KEY_ACTION_PRESS);
	ghostty_key_event_set_key(this->keyEvent, key);
	ghostty_key_event_set_mods(this->keyEvent, mods);
	ghostty_key_event_set_consumed_mods(this->keyEvent, 0);
	ghostty_key_event_set_unshifted_codepoint(this->keyEvent, 0);
	ghostty_key_event_set_utf8(this->keyEvent, GhosttyString {});
	ghostty_key_encoder_set_from_terminal(this->keyEncoder, this->terminal);

	auto buffer = std::array<uint8_t, 64>();
	size_t written = 0;
	if (ghostty_key_encoder_encode(this->keyEncoder, this->keyEvent, buffer.data(), buffer.size(), &written)
	        == GHOSTTY_SUCCESS
	    && written > 0)
	{
		this->pty->write(QByteArray(reinterpret_cast<const char*>(buffer.data()), static_cast<qsizetype>(written)));
	}
}

void TerminalView::sendFocus(bool focused) {
	if (!this->running() || !this->modeEnabled(GHOSTTY_MODE_FOCUS_EVENT)) return;

	auto buffer = std::array<uint8_t, 8>();
	size_t written = 0;
	auto event = focused ? GHOSTTY_FOCUS_GAINED : GHOSTTY_FOCUS_LOST;
	if (ghostty_focus_encode(event, buffer.data(), buffer.size(), &written) != GHOSTTY_SUCCESS) return;
	this->pty->write(QByteArray(reinterpret_cast<const char*>(buffer.data()), static_cast<qsizetype>(written)));
}

void TerminalView::focusInEvent(QFocusEvent* event) {
	QQuickPaintedItem::focusInEvent(event);
	this->sendFocus(true);
	this->updateBlink();
	this->update();
}

void TerminalView::focusOutEvent(QFocusEvent* event) {
	QQuickPaintedItem::focusOutEvent(event);
	this->sendFocus(false);
	this->updateBlink();
	this->update();
}

bool TerminalView::reportsMouse(Qt::KeyboardModifiers modifiers) const {
	if (!this->mConfig.mouseReporting || (modifiers & Qt::ShiftModifier)) return false;

	auto tracking = false;
	ghostty_terminal_get(this->terminal, GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &tracking);
	return tracking;
}

void TerminalView::sendMouse(
    GhosttyMouseAction action,
    GhosttyMouseButton button,
    QPointF position,
    Qt::KeyboardModifiers modifiers,
    Qt::MouseButtons held
) {
	if (!this->running() || this->grid.columns == 0) return;

	auto gridWidth = this->grid.columns * this->cellWidth;
	auto gridHeight = this->grid.rows * this->cellHeight;
	auto size = GHOSTTY_INIT_SIZED(GhosttyMouseEncoderSize);
	size.screen_width = static_cast<uint32_t>(this->width());
	size.screen_height = static_cast<uint32_t>(this->height());
	size.cell_width = this->grid.cellWidth;
	size.cell_height = this->grid.cellHeight;
	size.padding_left = static_cast<uint32_t>(this->mPadding);
	size.padding_top = static_cast<uint32_t>(this->mPadding);
	size.padding_right = static_cast<uint32_t>(std::max(0.0, this->width() - this->mPadding - gridWidth));
	size.padding_bottom = static_cast<uint32_t>(std::max(0.0, this->height() - this->mPadding - gridHeight));

	auto anyPressed = held != Qt::NoButton;
	ghostty_mouse_encoder_set_from_terminal(this->mouseEncoder, this->terminal);
	ghostty_mouse_encoder_set(this->mouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_SIZE, &size);
	ghostty_mouse_encoder_set(this->mouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_ANY_BUTTON_PRESSED, &anyPressed);

	ghostty_mouse_event_set_action(this->mouseEvent, action);
	if (button == GHOSTTY_MOUSE_BUTTON_UNKNOWN) ghostty_mouse_event_clear_button(this->mouseEvent);
	else ghostty_mouse_event_set_button(this->mouseEvent, button);
	ghostty_mouse_event_set_mods(this->mouseEvent, modsFrom(modifiers));
	ghostty_mouse_event_set_position(
	    this->mouseEvent,
	    GhosttyMousePosition {.x = static_cast<float>(position.x()), .y = static_cast<float>(position.y())}
	);

	auto buffer = std::array<uint8_t, 64>();
	size_t written = 0;
	if (ghostty_mouse_encoder_encode(this->mouseEncoder, this->mouseEvent, buffer.data(), buffer.size(), &written)
	        == GHOSTTY_SUCCESS
	    && written > 0)
	{
		this->pty->write(toBytes(buffer.data(), written));
	}
}

GhosttyPointCoordinate TerminalView::cellAt(QPointF position) const {
	auto column = std::floor((position.x() - this->mPadding) / this->cellWidth);
	auto row = std::floor((position.y() - this->mPadding) / this->cellHeight);
	return GhosttyPointCoordinate {
	    .x = static_cast<uint16_t>(std::clamp(column, 0.0, std::max(0.0, this->grid.columns - 1.0))),
	    .y = static_cast<uint32_t>(std::clamp(row, 0.0, std::max(0.0, this->grid.rows - 1.0))),
	};
}

std::optional<GhosttyGridRef> TerminalView::refAt(QPointF position) const {
	auto point = GhosttyPoint {.tag = GHOSTTY_POINT_TAG_VIEWPORT, .value = {.coordinate = this->cellAt(position)}};
	auto ref = GhosttyGridRef();
	if (ghostty_terminal_grid_ref(this->terminal, point, &ref) != GHOSTTY_SUCCESS) return std::nullopt;
	return ref;
}

GhosttySelectionGestureGeometry TerminalView::gestureGeometry() const {
	return GhosttySelectionGestureGeometry {
	    .columns = std::max<uint32_t>(1, this->grid.columns),
	    .cell_width = std::max<uint32_t>(1, this->grid.cellWidth),
	    .padding_left = static_cast<uint32_t>(this->mPadding),
	    .screen_height = std::max<uint32_t>(1, static_cast<uint32_t>(this->height())),
	};
}

void TerminalView::pressSelection(QMouseEvent* event) {
	auto ref = this->refAt(event->position());
	if (!ref) return;

	auto* hints = QGuiApplication::styleHints();
	auto position = GhosttySurfacePosition {.x = event->position().x(), .y = event->position().y()};
	auto time = static_cast<uint64_t>(event->timestamp()) * NS_PER_MS;
	auto interval = static_cast<uint64_t>(hints->mouseDoubleClickInterval()) * NS_PER_MS;
	auto distance = static_cast<double>(hints->mouseDoubleClickDistance());
	ghostty_selection_gesture_event_set(this->gesturePress, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &*ref);
	ghostty_selection_gesture_event_set(this->gesturePress, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &position);
	ghostty_selection_gesture_event_set(this->gesturePress, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_TIME_NS, &time);
	ghostty_selection_gesture_event_set(
	    this->gesturePress,
	    GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REPEAT_INTERVAL_NS,
	    &interval
	);
	ghostty_selection_gesture_event_set(
	    this->gesturePress,
	    GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REPEAT_DISTANCE,
	    &distance
	);

	auto selection = GhosttySelection();
	auto result = ghostty_selection_gesture_event(this->gesture, this->terminal, this->gesturePress, &selection);
	this->setSelection(result == GHOSTTY_SUCCESS ? &selection : nullptr);
	this->mSelecting = true;
	this->mPointer = event->position();
}

void TerminalView::dragSelection(QPointF position, Qt::KeyboardModifiers modifiers) {
	auto ref = this->refAt(position);
	if (!ref) return;
	this->mPointer = position;

	auto surface = GhosttySurfacePosition {.x = position.x(), .y = position.y()};
	auto geometry = this->gestureGeometry();
	auto rectangle = (modifiers & Qt::ControlModifier) && (modifiers & Qt::AltModifier);
	ghostty_selection_gesture_event_set(this->gestureDrag, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &*ref);
	ghostty_selection_gesture_event_set(this->gestureDrag, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &surface);
	ghostty_selection_gesture_event_set(this->gestureDrag, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_GEOMETRY, &geometry);
	ghostty_selection_gesture_event_set(this->gestureDrag, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_RECTANGLE, &rectangle);
	ghostty_selection_gesture_event_set(this->gestureTick, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_RECTANGLE, &rectangle);

	auto selection = GhosttySelection();
	if (ghostty_selection_gesture_event(this->gesture, this->terminal, this->gestureDrag, &selection)
	    == GHOSTTY_SUCCESS)
	{
		this->setSelection(&selection);
	}
	this->updateAutoscroll();
}

void TerminalView::releaseSelection(QPointF position) {
	this->mSelecting = false;
	this->autoscrollTimer->stop();

	auto ref = this->refAt(position);
	auto inside = this->contains(position);
	ghostty_selection_gesture_event_set(
	    this->gestureRelease,
	    GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF,
	    ref && inside ? &*ref : nullptr
	);
	ghostty_selection_gesture_event(this->gesture, this->terminal, this->gestureRelease, nullptr);

	if (this->mHasSelection) this->copyTo(this->mConfig.copyOnSelect);
}

void TerminalView::updateAutoscroll() {
	auto direction = GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_NONE;
	ghostty_selection_gesture_get(this->gesture, this->terminal, GHOSTTY_SELECTION_GESTURE_DATA_AUTOSCROLL, &direction);

	if (direction == GHOSTTY_SELECTION_GESTURE_AUTOSCROLL_NONE) this->autoscrollTimer->stop();
	else if (!this->autoscrollTimer->isActive()) this->autoscrollTimer->start();
}

void TerminalView::autoscrollSelection() {
	auto viewport = this->cellAt(this->mPointer);
	auto surface = GhosttySurfacePosition {.x = this->mPointer.x(), .y = this->mPointer.y()};
	auto geometry = this->gestureGeometry();
	ghostty_selection_gesture_event_set(this->gestureTick, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_VIEWPORT, &viewport);
	ghostty_selection_gesture_event_set(this->gestureTick, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &surface);
	ghostty_selection_gesture_event_set(this->gestureTick, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_GEOMETRY, &geometry);

	auto selection = GhosttySelection();
	if (ghostty_selection_gesture_event(this->gesture, this->terminal, this->gestureTick, &selection)
	    != GHOSTTY_SUCCESS)
	{
		this->autoscrollTimer->stop();
		return;
	}
	this->setSelection(&selection);
	this->updateAutoscroll();
}

void TerminalView::setSelection(const GhosttySelection* selection) {
	if (!selection && !this->mHasSelection) return;
	ghostty_terminal_set(this->terminal, GHOSTTY_TERMINAL_OPT_SELECTION, selection);
	this->refreshSelection();
	this->update();
}

void TerminalView::refreshSelection() {
	auto selection = GhosttySelection();
	auto has = ghostty_terminal_get(this->terminal, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) == GHOSTTY_SUCCESS;
	if (has == this->mHasSelection) return;
	this->mHasSelection = has;
	emit this->selectionChanged();
}

QString TerminalView::selectionText() const {
	auto selection = GhosttySelection();
	if (ghostty_terminal_get(this->terminal, GHOSTTY_TERMINAL_DATA_SELECTION, &selection) != GHOSTTY_SUCCESS) {
		return {};
	}
	if (ghostty_formatter_set(this->formatter, GHOSTTY_FORMATTER_OPT_SELECTION, &selection) != GHOSTTY_SUCCESS) {
		return {};
	}

	uint8_t* buffer = nullptr;
	size_t length = 0;
	auto result = ghostty_formatter_format_alloc(this->formatter, nullptr, &buffer, &length);
	ghostty_formatter_set(this->formatter, GHOSTTY_FORMATTER_OPT_SELECTION, nullptr);
	if (result != GHOSTTY_SUCCESS) return {};

	auto text = QString::fromUtf8(reinterpret_cast<const char*>(buffer), static_cast<qsizetype>(length));
	ghostty_free(nullptr, buffer, length);
	return text;
}

void TerminalView::copyTo(CopyOnSelect target) {
	if (target == CopyOnSelect::None) return;
	auto text = this->selectionText();
	if (text.isEmpty()) return;

	auto* clipboard = QGuiApplication::clipboard();
	auto primary = target == CopyOnSelect::Primary || target == CopyOnSelect::Both;
	auto standard = target == CopyOnSelect::Clipboard || target == CopyOnSelect::Both;
	if (primary && clipboard->supportsSelection()) clipboard->setText(text, QClipboard::Selection);
	if (standard) clipboard->setText(text, QClipboard::Clipboard);
}

void TerminalView::mousePressEvent(QMouseEvent* event) {
	this->forceActiveFocus(Qt::MouseFocusReason);
	event->accept();

	if (this->reportsMouse(event->modifiers())) {
		this->mReportedButtons |= event->button();
		this->sendMouse(GHOSTTY_MOUSE_ACTION_PRESS, mouseButton(event->button()), event->position(), event->modifiers(), event->buttons());
		return;
	}

	switch (event->button()) {
	case Qt::LeftButton: this->pressSelection(event); break;
	case Qt::MiddleButton: this->pasteFrom(QClipboard::Selection); break;
	default: break;
	}
}

void TerminalView::mouseMoveEvent(QMouseEvent* event) {
	event->accept();
	if (this->mReportedButtons != Qt::NoButton) {
		auto button = event->buttons() & Qt::LeftButton ? Qt::LeftButton
		            : event->buttons() & Qt::MiddleButton ? Qt::MiddleButton
		            : event->buttons() & Qt::RightButton ? Qt::RightButton
		                                                 : Qt::NoButton;
		this->sendMouse(GHOSTTY_MOUSE_ACTION_MOTION, mouseButton(button), event->position(), event->modifiers(), event->buttons());
		return;
	}
	if (this->mSelecting && (event->buttons() & Qt::LeftButton)) this->dragSelection(event->position(), event->modifiers());
}

void TerminalView::mouseReleaseEvent(QMouseEvent* event) {
	event->accept();
	if (this->mReportedButtons & event->button()) {
		this->mReportedButtons &= ~event->button();
		this->sendMouse(GHOSTTY_MOUSE_ACTION_RELEASE, mouseButton(event->button()), event->position(), event->modifiers(), event->buttons());
		return;
	}
	if (event->button() == Qt::LeftButton && this->mSelecting) this->releaseSelection(event->position());
}

// The second press of a double click already reached mousePressEvent.
void TerminalView::mouseDoubleClickEvent(QMouseEvent* event) { event->accept(); }

void TerminalView::hoverMoveEvent(QHoverEvent* event) {
	if (!this->reportsMouse(event->modifiers())) return;
	this->sendMouse(
	    GHOSTTY_MOUSE_ACTION_MOTION,
	    GHOSTTY_MOUSE_BUTTON_UNKNOWN,
	    event->position(),
	    event->modifiers(),
	    Qt::NoButton
	);
}

void TerminalView::wheelEvent(QWheelEvent* event) {
	event->accept();
	auto precise = !event->pixelDelta().isNull() && this->cellHeight > 0;
	auto rows = precise ? event->pixelDelta().y() / this->cellHeight * this->mConfig.scrollMultiplierPrecision
	                    : event->angleDelta().y() / WHEEL_STEP * this->mConfig.scrollMultiplierDiscrete;
	this->mWheelRemainder += rows;
	auto lines = static_cast<int>(this->mWheelRemainder);
	this->mWheelRemainder -= lines;
	if (lines == 0) return;

	if (this->reportsMouse(event->modifiers())) {
		auto button = lines > 0 ? GHOSTTY_MOUSE_BUTTON_FOUR : GHOSTTY_MOUSE_BUTTON_FIVE;
		for (auto i = 0; i < std::abs(lines); ++i) {
			this->sendMouse(GHOSTTY_MOUSE_ACTION_PRESS, button, event->position(), event->modifiers(), event->buttons());
		}
		return;
	}

	auto screen = GHOSTTY_TERMINAL_SCREEN_PRIMARY;
	ghostty_terminal_get(this->terminal, GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN, &screen);
	if (screen == GHOSTTY_TERMINAL_SCREEN_ALTERNATE) {
		if (!this->modeEnabled(GHOSTTY_MODE_MOUSE_ALTERNATE_SCROLL)) return;
		auto key = lines > 0 ? GHOSTTY_KEY_ARROW_UP : GHOSTTY_KEY_ARROW_DOWN;
		for (auto i = 0; i < std::abs(lines); ++i) this->sendEncodedKey(key, 0);
		return;
	}

	this->scrollBy({.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA, .value = {.delta = -lines}});
}

void TerminalView::scrollBy(GhosttyTerminalScrollViewport scroll) {
	ghostty_terminal_scroll_viewport(this->terminal, scroll);
	this->update();
}

QRectF TerminalView::cursorRect() const {
	uint16_t x = 0;
	uint16_t y = 0;
	ghostty_terminal_get(this->terminal, GHOSTTY_TERMINAL_DATA_CURSOR_X, &x);
	ghostty_terminal_get(this->terminal, GHOSTTY_TERMINAL_DATA_CURSOR_Y, &y);
	return {this->mPadding + x * this->cellWidth, this->mPadding + y * this->cellHeight, this->cellWidth, this->cellHeight};
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery query) const {
	switch (query) {
	case Qt::ImEnabled: return true;
	case Qt::ImCursorRectangle: return this->cursorRect();
	case Qt::ImFont: return this->fonts.at(0);
	case Qt::ImHints: return static_cast<int>(Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase);
	case Qt::ImCursorPosition:
	case Qt::ImAnchorPosition: return static_cast<int>(this->mPreedit.size());
	case Qt::ImSurroundingText:
	case Qt::ImCurrentSelection: return QString();
	default: return QQuickPaintedItem::inputMethodQuery(query);
	}
}

void TerminalView::inputMethodEvent(QInputMethodEvent* event) {
	event->accept();
	this->sendText(event->commitString());
	if (event->preeditString() == this->mPreedit) return;
	this->mPreedit = event->preeditString();
	this->update();
}

void TerminalView::itemChange(ItemChange change, const ItemChangeData& value) {
	QQuickPaintedItem::itemChange(change, value);
	if (change == ItemVisibleHasChanged) this->updateBlink();
}

void TerminalView::updateBlink() {
	auto blinking = this->hasActiveFocus() && this->isVisible() && this->running()
	             && this->modeEnabled(GHOSTTY_MODE_CURSOR_BLINKING);
	if (blinking) {
		if (!this->blinkTimer->isActive()) this->blinkTimer->start();
		return;
	}
	this->blinkTimer->stop();
	this->mBlinkOn = true;
}

void TerminalView::scrollToBottom() {
	auto active = true;
	ghostty_terminal_get(this->terminal, GHOSTTY_TERMINAL_DATA_VIEWPORT_ACTIVE, &active);
	if (active) return;

	auto scroll = GhosttyTerminalScrollViewport {.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_BOTTOM, .value = {}};
	ghostty_terminal_scroll_viewport(this->terminal, scroll);
	this->update();
}

void TerminalView::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
	QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
	if (newGeometry.size() != oldGeometry.size()) this->updateGrid();
}

QFont TerminalView::configuredFont() const {
	auto font = this->mFont;
	if (!this->mConfig.fontFamilies.isEmpty()) font.setFamilies(this->mConfig.fontFamilies + QStringList {this->mFont.family()});
	if (this->mConfig.fontSize) font.setPointSizeF(*this->mConfig.fontSize);
	return font;
}

bool TerminalView::cursorBlinks() const {
	return this->mUseGhosttyConfig && this->mConfig.cursorBlink.value_or(true);
}

void TerminalView::updateMetrics() {
	auto base = this->configuredFont();
	auto metrics = QFontMetricsF(base);
	this->cellWidth = std::ceil(metrics.horizontalAdvance(QLatin1Char('M')));
	this->cellHeight = std::ceil(metrics.height());
	this->baseline = std::round(metrics.ascent());

	// Runs are drawn as one string, so every variant advances exactly one cell per character.
	for (auto i = 0; i < 4; ++i) {
		auto& font = this->fonts.at(i);
		font = base;
		font.setBold(i & 1);
		font.setItalic(i & 2);
		auto advance = QFontMetricsF(font).horizontalAdvance(QLatin1Char('M'));
		font.setLetterSpacing(QFont::AbsoluteSpacing, this->cellWidth - advance);
	}

	this->grid = GridSize();
	this->updateGrid();
}

void TerminalView::updateGrid() {
	if (this->cellWidth <= 0 || this->cellHeight <= 0 || this->width() <= 0 || this->height() <= 0) return;

	auto columns = std::max(1, static_cast<int>((this->width() - 2 * this->mPadding) / this->cellWidth));
	auto rows = std::max(1, static_cast<int>((this->height() - 2 * this->mPadding) / this->cellHeight));
	auto size = GridSize {
	    .columns = static_cast<quint16>(std::min(columns, 0xffff)),
	    .rows = static_cast<quint16>(std::min(rows, 0xffff)),
	    .cellWidth = static_cast<quint16>(this->cellWidth),
	    .cellHeight = static_cast<quint16>(this->cellHeight),
	};

	if (size.columns != this->grid.columns || size.rows != this->grid.rows
	    || size.cellWidth != this->grid.cellWidth || size.cellHeight != this->grid.cellHeight)
	{
		this->grid = size;
		ghostty_terminal_resize(this->terminal, size.columns, size.rows, size.cellWidth, size.cellHeight);
		this->pty->resize(size);
		this->update();
	}

	this->spawn();
}

void TerminalView::applySettings() {
	auto scrollback = this->mConfig.scrollbackLimit.value_or(SCROLLBACK_BYTES);
	ghostty_terminal_set(this->terminal, GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_BYTES, &scrollback);

	auto foreground = toRgb(this->mForeground);
	auto background = toRgb(this->mBackground);
	auto cursor = toRgb(this->mCursor);
	ghostty_terminal_set(this->terminal, GHOSTTY_TERMINAL_OPT_COLOR_FOREGROUND, &foreground);
	ghostty_terminal_set(this->terminal, GHOSTTY_TERMINAL_OPT_COLOR_BACKGROUND, &background);
	ghostty_terminal_set(this->terminal, GHOSTTY_TERMINAL_OPT_COLOR_CURSOR, &cursor);

	auto style = cursorStyle(this->mConfig.cursorStyle.value_or(CursorShape::Block));
	auto blink = this->cursorBlinks();
	auto blinkMode = GhosttyTerminalModeConfig {.mode = GHOSTTY_MODE_CURSOR_BLINKING, .value = blink};
	ghostty_terminal_set(this->terminal, GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_STYLE, &style);
	ghostty_terminal_set(this->terminal, GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_BLINK, &blink);
	ghostty_terminal_set(this->terminal, GHOSTTY_TERMINAL_OPT_MODE_DEFAULT, &blinkMode);

	this->updateBlink();
	this->update();
}

void TerminalView::paint(QPainter* painter) {
	if (ghostty_render_state_update(this->renderState, this->terminal) != GHOSTTY_SUCCESS) return;

	auto colors = GHOSTTY_INIT_SIZED(GhosttyRenderStateColors);
	ghostty_render_state_get(this->renderState, GHOSTTY_RENDER_STATE_DATA_COLORS, &colors);
	auto cursor = GHOSTTY_INIT_SIZED(GhosttyRenderStateCursor);
	ghostty_render_state_get(this->renderState, GHOSTTY_RENDER_STATE_DATA_CURSOR, &cursor);

	auto background = toColor(colors.background);
	auto foreground = toColor(colors.foreground);
	painter->fillRect(QRectF(0, 0, this->width(), this->height()), background);
	painter->translate(this->mPadding, this->mPadding);

	auto primary = QFontMetricsF(this->fonts.at(0));
	auto cursorText = QString();
	auto cursorWide = false;
	auto codepoints = std::array<uint32_t, GRAPHEME_CAP>();

	ghostty_render_state_get(this->renderState, GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR, &this->rowIterator);
	for (auto row = 0; ghostty_render_state_row_iterator_next(this->rowIterator); ++row) {
		ghostty_render_state_row_get(this->rowIterator, GHOSTTY_RENDER_STATE_ROW_DATA_CELLS, &this->rowCells);
		auto y = row * this->cellHeight;
		auto rowSelection = GHOSTTY_INIT_SIZED(GhosttyRenderStateRowSelection);
		auto rowSelected =
		    ghostty_render_state_row_get(this->rowIterator, GHOSTTY_RENDER_STATE_ROW_DATA_SELECTION, &rowSelection)
		    == GHOSTTY_SUCCESS;

		auto run = QString();
		qreal runX = 0;
		auto runFont = -1;
		auto runColor = QColor();
		auto runCells = 0;
		auto flushRun = [&]() {
			if (run.isEmpty()) return;
			painter->setFont(this->fonts.at(runFont));
			painter->setPen(runColor);
			painter->drawText(QPointF(runX, y + this->baseline), run);
			run.clear();
		};

		for (auto column = 0; ghostty_render_state_row_cells_next(this->rowCells); ++column) {
			GhosttyCell raw = 0;
			ghostty_render_state_row_cells_get(this->rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_RAW, &raw);
			auto wide = GHOSTTY_CELL_WIDE_NARROW;
			ghostty_cell_get(raw, GHOSTTY_CELL_DATA_WIDE, &wide);
			if (wide == GHOSTTY_CELL_WIDE_SPACER_TAIL || wide == GHOSTTY_CELL_WIDE_SPACER_HEAD) continue;

			auto style = GhosttyStyle();
			ghostty_render_state_row_cells_get(this->rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_STYLE, &style);
			auto fgRgb = GhosttyColorRgb();
			auto bgRgb = GhosttyColorRgb();
			auto hasFg =
			    ghostty_render_state_row_cells_get(this->rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_FG_COLOR, &fgRgb)
			    == GHOSTTY_SUCCESS;
			auto hasBg =
			    ghostty_render_state_row_cells_get(this->rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_BG_COLOR, &bgRgb)
			    == GHOSTTY_SUCCESS;

			auto fg = hasFg ? toColor(fgRgb) : foreground;
			auto bg = hasBg ? toColor(bgRgb) : background;
			if (style.flags & GHOSTTY_STYLE_FLAG_INVERSE) {
				std::swap(fg, bg);
				hasBg = true;
			}
			if (rowSelected && column >= rowSelection.start_x && column <= rowSelection.end_x) {
				fg = this->mSelectedText;
				bg = this->mSelection;
				hasBg = true;
			}
			if (style.flags & GHOSTTY_STYLE_FLAG_FAINT) fg.setAlphaF(FAINT_ALPHA);

			auto x = column * this->cellWidth;
			auto span = wide == GHOSTTY_CELL_WIDE_WIDE ? 2 : 1;
			if (hasBg) painter->fillRect(QRectF(x, y, this->cellWidth * span, this->cellHeight), bg);

			uint32_t length = 0;
			ghostty_render_state_row_cells_get(
			    this->rowCells,
			    GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_LEN,
			    &length
			);
			auto text = QString();
			if (length > 0) {
				auto buffer = GhosttyCodepointBuffer {.ptr = codepoints.data(), .cap = codepoints.size(), .len = 0};
				ghostty_render_state_row_cells_get(
				    this->rowCells,
				    GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_BUF,
				    &buffer
				);
				text = QString::fromUcs4(
				    reinterpret_cast<const char32_t*>(codepoints.data()),
				    static_cast<qsizetype>(std::min(buffer.len, buffer.cap))
				);
			}

			if (cursor.viewport_has_value && cursor.viewport_y == row && cursor.viewport_x == column) {
				cursorText = text;
				cursorWide = span == 2;
			}

			auto decorated = (style.flags & GHOSTTY_STYLE_FLAG_STRIKETHROUGH) || GHOSTTY_STYLE_UNDERLINE(style) != 0;
			if (decorated) {
				painter->setPen(fg);
				auto underlineY = y + this->baseline + 2;
				auto strikeY = y + this->cellHeight / 2;
				if (GHOSTTY_STYLE_UNDERLINE(style) != 0) {
					painter->drawLine(QPointF(x, underlineY), QPointF(x + this->cellWidth * span, underlineY));
				}
				if (style.flags & GHOSTTY_STYLE_FLAG_STRIKETHROUGH) {
					painter->drawLine(QPointF(x, strikeY), QPointF(x + this->cellWidth * span, strikeY));
				}
			}

			if (text.isEmpty() || (style.flags & GHOSTTY_STYLE_FLAG_INVISIBLE)) {
				flushRun();
				continue;
			}

			auto font = ((style.flags & GHOSTTY_STYLE_FLAG_BOLD) ? 1 : 0)
			          | ((style.flags & GHOSTTY_STYLE_FLAG_ITALIC) ? 2 : 0);
			auto inRun = span == 1 && length == 1 && primary.inFontUcs4(codepoints.at(0));
			auto contiguous = !run.isEmpty() && runX + runCells * this->cellWidth == x;
			if (!inRun || font != runFont || fg != runColor || !contiguous) flushRun();

			if (!inRun) {
				painter->setFont(this->fonts.at(font));
				painter->setPen(fg);
				painter->drawText(QPointF(x, y + this->baseline), text);
				continue;
			}

			if (run.isEmpty()) {
				runX = x;
				runFont = font;
				runColor = fg;
				runCells = 0;
			}
			run.append(text);
			++runCells;
		}
		flushRun();
	}

	if (!this->mPreedit.isEmpty() && cursor.viewport_has_value) {
		auto origin = QPointF(cursor.viewport_x * this->cellWidth, cursor.viewport_y * this->cellHeight);
		auto width = QFontMetricsF(this->fonts.at(0)).horizontalAdvance(this->mPreedit);
		auto rect = QRectF(origin, QSizeF(width, this->cellHeight));
		painter->fillRect(rect, background);
		painter->setFont(this->fonts.at(0));
		painter->setPen(foreground);
		painter->drawText(QPointF(origin.x(), origin.y() + this->baseline), this->mPreedit);
		painter->drawLine(QPointF(rect.left(), rect.bottom() - 1), QPointF(rect.right(), rect.bottom() - 1));
	}

	auto focused = this->hasActiveFocus();
	auto blinkedOff = focused && cursor.blinking && !this->mBlinkOn;
	auto showCursor = cursor.visible && cursor.viewport_has_value && !cursor.wide_tail && !blinkedOff;
	if (showCursor && this->mPreedit.isEmpty()) {
		auto cursorColor = colors.cursor_has_value ? toColor(colors.cursor) : foreground;
		auto rect = QRectF(
		    cursor.viewport_x * this->cellWidth,
		    cursor.viewport_y * this->cellHeight,
		    this->cellWidth * (cursorWide ? 2 : 1),
		    this->cellHeight
		);

		auto style = focused ? cursor.visual_style : GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW;
		switch (style) {
		case GHOSTTY_CURSOR_STYLE_BAR: painter->fillRect(QRectF(rect.topLeft(), QSizeF(2, rect.height())), cursorColor); break;
		case GHOSTTY_CURSOR_STYLE_UNDERLINE:
			painter->fillRect(QRectF(rect.left(), rect.bottom() - 2, rect.width(), 2), cursorColor);
			break;
		case GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW:
			painter->setPen(cursorColor);
			painter->drawRect(rect.adjusted(0.5, 0.5, -0.5, -0.5));
			break;
		default:
			painter->fillRect(rect, cursorColor);
			if (!cursorText.isEmpty()) {
				painter->setFont(this->fonts.at(0));
				painter->setPen(background);
				painter->drawText(QPointF(rect.left(), rect.top() + this->baseline), cursorText);
			}
			break;
		}
	}

	ghostty_render_state_clean(this->renderState);
}

void TerminalView::setShell(const QString& shell) {
	if (shell == this->mShell) return;
	this->mShell = shell;
	emit this->shellChanged();
}

void TerminalView::setInitialDirectory(const QString& directory) {
	if (directory == this->mInitialDirectory) return;
	this->mInitialDirectory = directory;
	emit this->initialDirectoryChanged();
}

void TerminalView::setUnsetEnvironment(const QStringList& names) {
	if (names == this->mUnsetEnvironment) return;
	this->mUnsetEnvironment = names;
	emit this->unsetEnvironmentChanged();
}

void TerminalView::setPassKeys(const QStringList& keys) {
	if (keys == this->mPassKeys) return;
	this->mPassKeys = keys;
	emit this->passKeysChanged();
}

void TerminalView::setFontFamily(const QString& family) {
	if (family.isEmpty() || family == this->mFont.family()) return;
	this->mFont.setFamily(family);
	this->updateMetrics();
	emit this->fontChanged();
}

void TerminalView::setFontPixelSize(qreal size) {
	auto pixels = static_cast<int>(std::round(size));
	if (pixels <= 0 || pixels == this->mFont.pixelSize()) return;
	this->mFont.setPixelSize(pixels);
	this->updateMetrics();
	emit this->fontChanged();
}

void TerminalView::setForegroundColor(const QColor& color) {
	if (color == this->mForeground) return;
	this->mForeground = color;
	this->applySettings();
	emit this->colorsChanged();
}

void TerminalView::setBackgroundColor(const QColor& color) {
	if (color == this->mBackground) return;
	this->mBackground = color;
	this->applySettings();
	emit this->colorsChanged();
}

void TerminalView::setCursorColor(const QColor& color) {
	if (color == this->mCursor) return;
	this->mCursor = color;
	this->applySettings();
	emit this->colorsChanged();
}

void TerminalView::setUseGhosttyConfig(bool use) {
	if (use == this->mUseGhosttyConfig) return;
	this->mUseGhosttyConfig = use;
	this->reloadConfig();
	emit this->useGhosttyConfigChanged();
}

void TerminalView::setSelectionColor(const QColor& color) {
	if (color == this->mSelection) return;
	this->mSelection = color;
	this->update();
	emit this->colorsChanged();
}

void TerminalView::setSelectedTextColor(const QColor& color) {
	if (color == this->mSelectedText) return;
	this->mSelectedText = color;
	this->update();
	emit this->colorsChanged();
}

void TerminalView::setPadding(qreal padding) {
	if (qFuzzyCompare(padding, this->mPadding)) return;
	this->mPadding = padding;
	this->updateGrid();
	emit this->paddingChanged();
}

} // namespace qs::terminal
