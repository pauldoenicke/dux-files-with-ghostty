#include "filelock.hpp"

#include <qfile.h>
#include <qsystemdetection.h>
#include <qtypes.h>

#ifdef Q_OS_WIN
#include <io.h>
#include <qt_windows.h> // NOLINT(misc-include-cleaner)
#else
#include <cerrno>
#include <cstdio>

#include <fcntl.h>
#endif

namespace qs::core {

#ifdef Q_OS_WIN

// The windows api is only meant to be included through its umbrella header.
// NOLINTBEGIN(misc-include-cleaner)

namespace {

// Windows locks are mandatory, so they sit past any data instead of over it.
constexpr quint64 LOCK_BASE = 1ULL << 62U;
constexpr quint64 LOCK_END = 1ULL << 63U;

struct LockRange {
	LockRange(qint64 start, qint64 length) {
		const auto offset = LOCK_BASE + static_cast<quint64>(start);
		const auto size = length == 0 ? LOCK_END - offset : static_cast<quint64>(length);

		this->overlapped.Offset = static_cast<DWORD>(offset);
		this->overlapped.OffsetHigh = static_cast<DWORD>(offset >> 32U);
		this->sizeLow = static_cast<DWORD>(size);
		this->sizeHigh = static_cast<DWORD>(size >> 32U);
	}

	OVERLAPPED overlapped = {};
	DWORD sizeLow = 0;
	DWORD sizeHigh = 0;
};

HANDLE nativeHandle(QFile* file) {
	return reinterpret_cast<HANDLE>(_get_osfhandle(file->handle())); // NOLINT
}

bool lockRange(QFile* file, LockRange range, DWORD flags) {
	auto* handle = nativeHandle(file);
	return LockFileEx(handle, flags, 0, range.sizeLow, range.sizeHigh, &range.overlapped) != 0;
}

} // namespace

FileLockResult tryLockFile(QFile* file, qint64 start) {
	const auto flags = LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY;
	if (lockRange(file, LockRange(start, 0), flags)) return FileLockResult::Acquired;

	return GetLastError() == ERROR_LOCK_VIOLATION ? FileLockResult::Contended
	                                              : FileLockResult::Failed;
}

// There is no query for locks, so this takes a shared one and gives it back.
bool isFileLocked(QFile* file, qint64 start, qint64 length, qint64* /*holderPid*/) {
	auto range = LockRange(start, length);

	if (!lockRange(file, range, LOCKFILE_FAIL_IMMEDIATELY)) {
		return GetLastError() == ERROR_LOCK_VIOLATION;
	}

	UnlockFileEx(nativeHandle(file), 0, range.sizeLow, range.sizeHigh, &range.overlapped);
	return false;
}

bool waitForFileUnlock(QFile* file) { return lockRange(file, LockRange(0, 0), 0); }

// NOLINTEND(misc-include-cleaner)

#else

namespace {

// Assigned by name, as the field order differs between platforms.
struct flock lockRange(qint16 type, qint64 start, qint64 length) {
	struct flock lock = {};
	lock.l_type = type;
	lock.l_whence = SEEK_SET;
	lock.l_start = start;
	lock.l_len = length;
	return lock;
}

} // namespace

FileLockResult tryLockFile(QFile* file, qint64 start) {
	auto lock = lockRange(F_WRLCK, start, 0);
	if (fcntl(file->handle(), F_SETLK, &lock) == 0) return FileLockResult::Acquired; // NOLINT

	return errno == EACCES || errno == EAGAIN ? FileLockResult::Contended : FileLockResult::Failed;
}

bool isFileLocked(QFile* file, qint64 start, qint64 length, qint64* holderPid) {
	auto lock = lockRange(F_WRLCK, start, length);
	if (fcntl(file->handle(), F_GETLK, &lock) != 0) return false; // NOLINT
	if (lock.l_type == F_UNLCK) return false;

	if (holderPid) *holderPid = lock.l_pid;
	return true;
}

bool waitForFileUnlock(QFile* file) {
	// A read lock, so other waiters aren't blocked once this one has it.
	auto lock = lockRange(F_RDLCK, 0, 0);
	return fcntl(file->handle(), F_SETLKW, &lock) == 0; // NOLINT
}

#endif

} // namespace qs::core
