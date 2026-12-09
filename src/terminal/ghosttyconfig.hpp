#pragma once

#include <optional>

#include <qprocess.h>
#include <qstring.h>
#include <qstringlist.h>
#include <qtypes.h>

namespace qs::terminal {

enum class CopyOnSelect : quint8 { None, Primary, Clipboard, Both };
enum class CursorShape : quint8 { Block, Bar, Underline, BlockHollow };

/// The behavior and font settings the terminal view takes from a Ghostty config. Colors stay
/// with the embedder so the terminal matches the app. Unset values leave its defaults alone.
struct GhosttyConfig {
	QStringList fontFamilies;
	std::optional<qreal> fontSize;
	std::optional<CursorShape> cursorStyle;
	std::optional<bool> cursorBlink;
	std::optional<size_t> scrollbackLimit;
	CopyOnSelect copyOnSelect = CopyOnSelect::Primary;
	bool pasteProtection = true;
	bool bracketedPasteSafe = true;
	bool mouseReporting = true;
	bool clipboardWrite = true;
	qreal scrollMultiplierDiscrete = 3;
	qreal scrollMultiplierPrecision = 1;
};

/// Applies one config file's text on top of @@config and returns its `config-file` entries,
/// resolved against @@directory. Optional entries keep their leading `?`.
QStringList applyConfigText(GhosttyConfig& config, const QString& text, const QString& directory);

/// Loads the user's Ghostty config the way Ghostty does: `config`, then `config.ghostty`, each
/// followed by its `config-file` includes.
GhosttyConfig loadGhosttyConfig(const QProcessEnvironment& env);

} // namespace qs::terminal
