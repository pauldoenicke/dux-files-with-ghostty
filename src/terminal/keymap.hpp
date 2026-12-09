#pragma once

#include <ghostty/vt.h>
#include <qtypes.h>

namespace qs::terminal {

// The physical key for an XKB keycode, as Qt reports it in QKeyEvent::nativeScanCode().
GhosttyKey keyFromScanCode(quint32 scanCode);

// The character a letter, digit or punctuation key types without modifiers on a US layout.
quint32 unshiftedCodepoint(GhosttyKey key);

} // namespace qs::terminal
