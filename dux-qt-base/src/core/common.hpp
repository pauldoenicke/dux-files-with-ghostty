#pragma once

#include <qdatetime.h>
#include <qdir.h>
#include <qprocess.h>
#include <qstring.h>
#include <qsystemdetection.h>

namespace qs {

struct Common {
	static const QDateTime LAUNCH_TIME;
	static inline QProcessEnvironment INITIAL_ENVIRONMENT = {}; // NOLINT

	// The path a file url names. Anything else is taken to be a path already.
	static QString localPath(const QString& path) {
		if (!path.startsWith("file://")) return QDir::fromNativeSeparators(path);

		auto local = path.sliced(7);

#ifdef Q_OS_WIN
		// "file:///C:/dir" leaves "/C:/dir".
		if (local.size() > 2 && local.at(0) == '/' && local.at(2) == ':') local = local.sliced(1);
#endif

		return local;
	}
};

} // namespace qs
