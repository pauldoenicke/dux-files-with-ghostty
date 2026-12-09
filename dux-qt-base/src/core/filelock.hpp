#pragma once

#include <qfile.h>
#include <qtypes.h>

namespace qs::core {

enum class FileLockResult : quint8 {
	Acquired,
	Contended,
	Failed,
};

// Locks cover a byte range of the file for writing and last until it closes.
// A length of 0 reaches the end of the file.
FileLockResult tryLockFile(QFile* file, qint64 start = 0);

// holderPid is left alone where the holder can't be named, which is always on windows.
bool isFileLocked(QFile* file, qint64 start = 0, qint64 length = 0, qint64* holderPid = nullptr);

bool waitForFileUnlock(QFile* file);

} // namespace qs::core
