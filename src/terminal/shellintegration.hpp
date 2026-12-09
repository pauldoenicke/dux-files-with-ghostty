#pragma once

#include <qbytearray.h>
#include <qprocess.h>
#include <qstring.h>
#include <qstringlist.h>
#include <qtypes.h>

namespace qs::terminal {

enum class ShellKind : quint8 { Other, Bash, Zsh, Fish };

struct ShellCommand {
	QString program;
	QStringList arguments;
	QProcessEnvironment environment;
	bool integrated = false;
};

ShellKind shellKind(const QString& program);

// First executable of: the preferred shell, the account's login shell, $SHELL, bash, sh.
QString resolveShell(const QString& preferred, const QString& accountShell, const QString& envShell);

// Ghostty's installed shell-integration directory, searched in XDG_DATA_DIRS.
QString findIntegrationDir(const QProcessEnvironment& env);

// xterm-ghostty when its terminfo is installed, as Ghostty itself advertises, else xterm-256color.
QString terminalName(const QProcessEnvironment& env);

// Sets up the shell the way Ghostty injects its integration, so OSC 7 and OSC 133 get reported.
ShellCommand shellCommand(
    const QString& program,
    QProcessEnvironment env,
    const QString& integrationDir,
    const QString& term,
    const QString& home,
    bool cursorBlink = false
);

// The local directory an OSC 7 (file:// or kitty-shell-cwd://), OSC 9 or OSC 1337 report names.
// Empty for reports from another host.
QString pathFromPwdReport(const QString& report, const QString& localHost);

// A ` cd <path>` command line for the shell, or empty when the path can't be typed safely.
QByteArray cdCommand(ShellKind kind, const QString& path);

} // namespace qs::terminal
