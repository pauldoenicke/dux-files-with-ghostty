#include "ghosttyconfig.hpp"
#include <algorithm>

#include <qdir.h>
#include <qfile.h>
#include <qfileinfo.h>
#include <qprocess.h>
#include <qset.h>
#include <qstring.h>
#include <qstringlist.h>

namespace qs::terminal {

namespace {

constexpr int MAX_INCLUDE_DEPTH = 8;

std::optional<bool> parseBool(const QString& value) {
	if (value == QLatin1String("true")) return true;
	if (value == QLatin1String("false")) return false;
	return std::nullopt;
}

QString expandPath(QString path, const QString& directory) {
	if (path.startsWith(QLatin1String("~/"))) path = QDir::homePath() + path.mid(1);
	if (QDir::isRelativePath(path)) path = QDir(directory).filePath(path);
	return QDir::cleanPath(path);
}

void applyScrollMultiplier(GhosttyConfig& config, const QString& value) {
	for (const auto& part: value.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
		auto entry = part.trimmed();
		auto ok = false;
		auto colon = entry.indexOf(QLatin1Char(':'));
		auto number = entry.mid(colon + 1).trimmed().toDouble(&ok);
		if (!ok) continue;
		number = std::clamp(number, 0.01, 10'000.0);

		auto prefix = colon < 0 ? QString() : entry.left(colon).trimmed();
		if (prefix.isEmpty() || prefix == QLatin1String("discrete")) config.scrollMultiplierDiscrete = number;
		if (prefix.isEmpty() || prefix == QLatin1String("precision")) config.scrollMultiplierPrecision = number;
	}
}

std::optional<CursorShape> parseCursorStyle(const QString& value) {
	if (value == QLatin1String("block")) return CursorShape::Block;
	if (value == QLatin1String("bar")) return CursorShape::Bar;
	if (value == QLatin1String("underline")) return CursorShape::Underline;
	if (value == QLatin1String("block_hollow")) return CursorShape::BlockHollow;
	return std::nullopt;
}

std::optional<CopyOnSelect> parseCopyOnSelect(const QString& value) {
	if (value == QLatin1String("true") || value == QLatin1String("primary")) return CopyOnSelect::Primary;
	if (value == QLatin1String("false") || value == QLatin1String("none")) return CopyOnSelect::None;
	if (value == QLatin1String("clipboard")) return CopyOnSelect::Clipboard;
	if (value == QLatin1String("both")) return CopyOnSelect::Both;
	return std::nullopt;
}

void applyEntry(GhosttyConfig& config, const QString& key, const QString& value) {
	static const auto defaults = GhosttyConfig();

	if (key == QLatin1String("font-family")) {
		if (value.isEmpty()) config.fontFamilies.clear();
		else config.fontFamilies.append(value);
	} else if (key == QLatin1String("font-size")) {
		auto ok = false;
		auto size = value.toDouble(&ok);
		config.fontSize = ok && size > 0 ? std::optional(size) : std::nullopt;
	} else if (key == QLatin1String("cursor-style")) {
		config.cursorStyle = parseCursorStyle(value);
	} else if (key == QLatin1String("cursor-style-blink")) {
		config.cursorBlink = parseBool(value);
	} else if (key == QLatin1String("scrollback-limit")) {
		auto ok = false;
		auto limit = value.toULongLong(&ok);
		config.scrollbackLimit = ok ? std::optional<size_t>(limit) : std::nullopt;
	} else if (key == QLatin1String("copy-on-select")) {
		config.copyOnSelect = parseCopyOnSelect(value).value_or(defaults.copyOnSelect);
	} else if (key == QLatin1String("clipboard-paste-protection")) {
		config.pasteProtection = parseBool(value).value_or(defaults.pasteProtection);
	} else if (key == QLatin1String("clipboard-paste-bracketed-safe")) {
		config.bracketedPasteSafe = parseBool(value).value_or(defaults.bracketedPasteSafe);
	} else if (key == QLatin1String("clipboard-write")) {
		config.clipboardWrite = value.isEmpty() || value == QLatin1String("allow");
	} else if (key == QLatin1String("mouse-reporting")) {
		config.mouseReporting = parseBool(value).value_or(defaults.mouseReporting);
	} else if (key == QLatin1String("mouse-scroll-multiplier")) {
		config.scrollMultiplierDiscrete = defaults.scrollMultiplierDiscrete;
		config.scrollMultiplierPrecision = defaults.scrollMultiplierPrecision;
		applyScrollMultiplier(config, value);
	}
}

QString readFile(const QString& path) {
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
	return QString::fromUtf8(file.readAll());
}

QString configHome(const QProcessEnvironment& env) {
	auto xdg = env.value(QStringLiteral("XDG_CONFIG_HOME"));
	if (!xdg.isEmpty() && QDir::isAbsolutePath(xdg)) return xdg;
	return env.value(QStringLiteral("HOME"), QDir::homePath()) + QStringLiteral("/.config");
}

// Includes load after the file that names them, the way Ghostty orders them.
void applyFile(GhosttyConfig& config, const QString& path, QSet<QString>& seen, int depth) {
	auto canonical = QFileInfo(path).canonicalFilePath();
	if (canonical.isEmpty() || seen.contains(canonical) || depth > MAX_INCLUDE_DEPTH) return;
	seen.insert(canonical);

	auto includes = applyConfigText(config, readFile(path), QFileInfo(path).absolutePath());
	for (const auto& include: includes) {
		auto optional = include.startsWith(QLatin1Char('?'));
		applyFile(config, optional ? include.mid(1) : include, seen, depth + 1);
	}
}

} // namespace

QStringList applyConfigText(GhosttyConfig& config, const QString& text, const QString& directory) {
	auto includes = QStringList();
	for (const auto& rawLine: text.split(QLatin1Char('\n'))) {
		auto line = rawLine.trimmed();
		if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;

		auto equals = line.indexOf(QLatin1Char('='));
		if (equals < 0) continue;

		auto key = line.left(equals).trimmed();
		auto value = line.mid(equals + 1).trimmed();
		if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"'))) {
			value = value.mid(1, value.size() - 2);
		}

		if (key != QLatin1String("config-file")) {
			applyEntry(config, key, value);
			continue;
		}
		if (value.isEmpty()) {
			includes.clear();
			continue;
		}
		auto optional = value.startsWith(QLatin1Char('?'));
		auto path = expandPath(optional ? value.mid(1) : value, directory);
		includes.append(optional ? QLatin1Char('?') + path : path);
	}
	return includes;
}

GhosttyConfig loadGhosttyConfig(const QProcessEnvironment& env) {
	auto config = GhosttyConfig();
	auto dir = configHome(env) + QStringLiteral("/ghostty/");
	auto seen = QSet<QString>();
	for (const auto& name: {QStringLiteral("config"), QStringLiteral("config.ghostty")}) {
		applyFile(config, dir + name, seen, 0);
	}
	return config;
}

} // namespace qs::terminal
