#include "keymap.hpp"

#include <ghostty/vt.h>
#include <linux/input-event-codes.h>
#include <qtypes.h>

namespace qs::terminal {

namespace {
constexpr quint32 XKB_EVDEV_OFFSET = 8;
} // namespace

GhosttyKey keyFromScanCode(quint32 scanCode) {
	if (scanCode < XKB_EVDEV_OFFSET) return GHOSTTY_KEY_UNIDENTIFIED;

	switch (scanCode - XKB_EVDEV_OFFSET) {
	case KEY_ESC: return GHOSTTY_KEY_ESCAPE;
	case KEY_1: return GHOSTTY_KEY_DIGIT_1;
	case KEY_2: return GHOSTTY_KEY_DIGIT_2;
	case KEY_3: return GHOSTTY_KEY_DIGIT_3;
	case KEY_4: return GHOSTTY_KEY_DIGIT_4;
	case KEY_5: return GHOSTTY_KEY_DIGIT_5;
	case KEY_6: return GHOSTTY_KEY_DIGIT_6;
	case KEY_7: return GHOSTTY_KEY_DIGIT_7;
	case KEY_8: return GHOSTTY_KEY_DIGIT_8;
	case KEY_9: return GHOSTTY_KEY_DIGIT_9;
	case KEY_0: return GHOSTTY_KEY_DIGIT_0;
	case KEY_MINUS: return GHOSTTY_KEY_MINUS;
	case KEY_EQUAL: return GHOSTTY_KEY_EQUAL;
	case KEY_BACKSPACE: return GHOSTTY_KEY_BACKSPACE;
	case KEY_TAB: return GHOSTTY_KEY_TAB;
	case KEY_Q: return GHOSTTY_KEY_Q;
	case KEY_W: return GHOSTTY_KEY_W;
	case KEY_E: return GHOSTTY_KEY_E;
	case KEY_R: return GHOSTTY_KEY_R;
	case KEY_T: return GHOSTTY_KEY_T;
	case KEY_Y: return GHOSTTY_KEY_Y;
	case KEY_U: return GHOSTTY_KEY_U;
	case KEY_I: return GHOSTTY_KEY_I;
	case KEY_O: return GHOSTTY_KEY_O;
	case KEY_P: return GHOSTTY_KEY_P;
	case KEY_LEFTBRACE: return GHOSTTY_KEY_BRACKET_LEFT;
	case KEY_RIGHTBRACE: return GHOSTTY_KEY_BRACKET_RIGHT;
	case KEY_ENTER: return GHOSTTY_KEY_ENTER;
	case KEY_LEFTCTRL: return GHOSTTY_KEY_CONTROL_LEFT;
	case KEY_A: return GHOSTTY_KEY_A;
	case KEY_S: return GHOSTTY_KEY_S;
	case KEY_D: return GHOSTTY_KEY_D;
	case KEY_F: return GHOSTTY_KEY_F;
	case KEY_G: return GHOSTTY_KEY_G;
	case KEY_H: return GHOSTTY_KEY_H;
	case KEY_J: return GHOSTTY_KEY_J;
	case KEY_K: return GHOSTTY_KEY_K;
	case KEY_L: return GHOSTTY_KEY_L;
	case KEY_SEMICOLON: return GHOSTTY_KEY_SEMICOLON;
	case KEY_APOSTROPHE: return GHOSTTY_KEY_QUOTE;
	case KEY_GRAVE: return GHOSTTY_KEY_BACKQUOTE;
	case KEY_LEFTSHIFT: return GHOSTTY_KEY_SHIFT_LEFT;
	case KEY_BACKSLASH: return GHOSTTY_KEY_BACKSLASH;
	case KEY_Z: return GHOSTTY_KEY_Z;
	case KEY_X: return GHOSTTY_KEY_X;
	case KEY_C: return GHOSTTY_KEY_C;
	case KEY_V: return GHOSTTY_KEY_V;
	case KEY_B: return GHOSTTY_KEY_B;
	case KEY_N: return GHOSTTY_KEY_N;
	case KEY_M: return GHOSTTY_KEY_M;
	case KEY_COMMA: return GHOSTTY_KEY_COMMA;
	case KEY_DOT: return GHOSTTY_KEY_PERIOD;
	case KEY_SLASH: return GHOSTTY_KEY_SLASH;
	case KEY_RIGHTSHIFT: return GHOSTTY_KEY_SHIFT_RIGHT;
	case KEY_KPASTERISK: return GHOSTTY_KEY_NUMPAD_MULTIPLY;
	case KEY_LEFTALT: return GHOSTTY_KEY_ALT_LEFT;
	case KEY_SPACE: return GHOSTTY_KEY_SPACE;
	case KEY_CAPSLOCK: return GHOSTTY_KEY_CAPS_LOCK;
	case KEY_F1: return GHOSTTY_KEY_F1;
	case KEY_F2: return GHOSTTY_KEY_F2;
	case KEY_F3: return GHOSTTY_KEY_F3;
	case KEY_F4: return GHOSTTY_KEY_F4;
	case KEY_F5: return GHOSTTY_KEY_F5;
	case KEY_F6: return GHOSTTY_KEY_F6;
	case KEY_F7: return GHOSTTY_KEY_F7;
	case KEY_F8: return GHOSTTY_KEY_F8;
	case KEY_F9: return GHOSTTY_KEY_F9;
	case KEY_F10: return GHOSTTY_KEY_F10;
	case KEY_NUMLOCK: return GHOSTTY_KEY_NUM_LOCK;
	case KEY_SCROLLLOCK: return GHOSTTY_KEY_SCROLL_LOCK;
	case KEY_KP7: return GHOSTTY_KEY_NUMPAD_7;
	case KEY_KP8: return GHOSTTY_KEY_NUMPAD_8;
	case KEY_KP9: return GHOSTTY_KEY_NUMPAD_9;
	case KEY_KPMINUS: return GHOSTTY_KEY_NUMPAD_SUBTRACT;
	case KEY_KP4: return GHOSTTY_KEY_NUMPAD_4;
	case KEY_KP5: return GHOSTTY_KEY_NUMPAD_5;
	case KEY_KP6: return GHOSTTY_KEY_NUMPAD_6;
	case KEY_KPPLUS: return GHOSTTY_KEY_NUMPAD_ADD;
	case KEY_KP1: return GHOSTTY_KEY_NUMPAD_1;
	case KEY_KP2: return GHOSTTY_KEY_NUMPAD_2;
	case KEY_KP3: return GHOSTTY_KEY_NUMPAD_3;
	case KEY_KP0: return GHOSTTY_KEY_NUMPAD_0;
	case KEY_KPDOT: return GHOSTTY_KEY_NUMPAD_DECIMAL;
	case KEY_102ND: return GHOSTTY_KEY_INTL_BACKSLASH;
	case KEY_F11: return GHOSTTY_KEY_F11;
	case KEY_F12: return GHOSTTY_KEY_F12;
	case KEY_RO: return GHOSTTY_KEY_INTL_RO;
	case KEY_KPENTER: return GHOSTTY_KEY_NUMPAD_ENTER;
	case KEY_RIGHTCTRL: return GHOSTTY_KEY_CONTROL_RIGHT;
	case KEY_KPSLASH: return GHOSTTY_KEY_NUMPAD_DIVIDE;
	case KEY_RIGHTALT: return GHOSTTY_KEY_ALT_RIGHT;
	case KEY_HOME: return GHOSTTY_KEY_HOME;
	case KEY_UP: return GHOSTTY_KEY_ARROW_UP;
	case KEY_PAGEUP: return GHOSTTY_KEY_PAGE_UP;
	case KEY_LEFT: return GHOSTTY_KEY_ARROW_LEFT;
	case KEY_RIGHT: return GHOSTTY_KEY_ARROW_RIGHT;
	case KEY_END: return GHOSTTY_KEY_END;
	case KEY_DOWN: return GHOSTTY_KEY_ARROW_DOWN;
	case KEY_PAGEDOWN: return GHOSTTY_KEY_PAGE_DOWN;
	case KEY_INSERT: return GHOSTTY_KEY_INSERT;
	case KEY_DELETE: return GHOSTTY_KEY_DELETE;
	case KEY_KPEQUAL: return GHOSTTY_KEY_NUMPAD_EQUAL;
	case KEY_PAUSE: return GHOSTTY_KEY_PAUSE;
	case KEY_KPCOMMA: return GHOSTTY_KEY_NUMPAD_COMMA;
	case KEY_YEN: return GHOSTTY_KEY_INTL_YEN;
	case KEY_LEFTMETA: return GHOSTTY_KEY_META_LEFT;
	case KEY_RIGHTMETA: return GHOSTTY_KEY_META_RIGHT;
	case KEY_COMPOSE: return GHOSTTY_KEY_CONTEXT_MENU;
	case KEY_SYSRQ: return GHOSTTY_KEY_PRINT_SCREEN;
	default: return GHOSTTY_KEY_UNIDENTIFIED;
	}
}

quint32 unshiftedCodepoint(GhosttyKey key) {
	if (key >= GHOSTTY_KEY_A && key <= GHOSTTY_KEY_Z) return 'a' + (key - GHOSTTY_KEY_A);
	if (key >= GHOSTTY_KEY_DIGIT_0 && key <= GHOSTTY_KEY_DIGIT_9) return '0' + (key - GHOSTTY_KEY_DIGIT_0);

	switch (key) {
	case GHOSTTY_KEY_BACKQUOTE: return '`';
	case GHOSTTY_KEY_BACKSLASH: return '\\';
	case GHOSTTY_KEY_BRACKET_LEFT: return '[';
	case GHOSTTY_KEY_BRACKET_RIGHT: return ']';
	case GHOSTTY_KEY_COMMA: return ',';
	case GHOSTTY_KEY_EQUAL: return '=';
	case GHOSTTY_KEY_MINUS: return '-';
	case GHOSTTY_KEY_PERIOD: return '.';
	case GHOSTTY_KEY_QUOTE: return '\'';
	case GHOSTTY_KEY_SEMICOLON: return ';';
	case GHOSTTY_KEY_SLASH: return '/';
	case GHOSTTY_KEY_SPACE: return ' ';
	default: return 0;
	}
}

} // namespace qs::terminal
