//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////

#include "util/atomic_file.h"

#include <cerrno>
#include <format>
#include <system_error>

#if defined(_WIN32)
	#include <fcntl.h>
	#include <io.h>
	#include <sys/stat.h>
	#include <windows.h>
#else
	#include <fcntl.h>
	#include <unistd.h>
#endif

namespace {
	std::string SystemErrorText(int code) {
		return std::error_code(code, std::system_category()).message();
	}

#if !defined(_WIN32)
	bool SyncDirectory(const std::filesystem::path& directory, std::string& error) {
	#if defined(O_DIRECTORY)
		const int fd = ::open(directory.c_str(), O_RDONLY | O_DIRECTORY);
	#else
		const int fd = ::open(directory.c_str(), O_RDONLY);
	#endif
		if (fd == -1) {
			error = std::format("Could not open directory '{}' to sync it: {}", AtomicFile::ToUtf8(directory), SystemErrorText(errno));
			return false;
		}
		const int result = ::fsync(fd);
		const int sync_errno = errno;
		::close(fd);
		if (result != 0) {
			error = std::format("Could not sync directory '{}': {}", AtomicFile::ToUtf8(directory), SystemErrorText(sync_errno));
			return false;
		}
		return true;
	}
#endif
}

std::filesystem::path AtomicFile::TempPathFor(const std::filesystem::path& target) {
	std::filesystem::path staged = target;
	staged += kTempSuffix;
	return staged;
}

std::filesystem::path AtomicFile::FromUtf8(const std::string& text) {
#if defined(_WIN32)
	const std::u8string utf8(reinterpret_cast<const char8_t*>(text.data()), text.size());
	return std::filesystem::path(utf8);
#else
	return std::filesystem::path(text);
#endif
}

std::string AtomicFile::ToUtf8(const std::filesystem::path& path) {
#if defined(_WIN32)
	const std::u8string utf8 = path.u8string();
	return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
#else
	return path.string();
#endif
}

bool AtomicFile::SyncToDisk(const std::filesystem::path& path, std::string& error) {
#if defined(_WIN32)
	int fd = _wopen(path.c_str(), _O_RDWR | _O_BINARY);
	if (fd == -1) {
		fd = _wopen(path.c_str(), _O_RDONLY | _O_BINARY);
	}
	if (fd == -1) {
		error = std::format("Could not reopen '{}' to flush it: {}", AtomicFile::ToUtf8(path), SystemErrorText(errno));
		return false;
	}
	const int result = _commit(fd);
	const int sync_errno = errno;
	_close(fd);
	if (result != 0) {
		error = std::format("Could not flush '{}' to disk: {}", AtomicFile::ToUtf8(path), SystemErrorText(sync_errno));
		return false;
	}
	return true;
#else
	int fd = ::open(path.c_str(), O_RDWR);
	if (fd == -1) {
		fd = ::open(path.c_str(), O_RDONLY);
	}
	if (fd == -1) {
		error = std::format("Could not reopen '{}' to flush it: {}", AtomicFile::ToUtf8(path), SystemErrorText(errno));
		return false;
	}
	const int result = ::fsync(fd);
	const int sync_errno = errno;
	::close(fd);
	if (result != 0) {
		error = std::format("Could not flush '{}' to disk: {}", AtomicFile::ToUtf8(path), SystemErrorText(sync_errno));
		return false;
	}
	return true;
#endif
}

bool AtomicFile::Replace(const std::filesystem::path& temp, const std::filesystem::path& target, std::string& error) {
#if defined(_WIN32)
	if (!::MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		error = std::format("Could not replace '{}' with '{}': Windows error {}", AtomicFile::ToUtf8(target), AtomicFile::ToUtf8(temp), static_cast<unsigned long>(::GetLastError()));
		return false;
	}
	return true;
#else
	if (::rename(temp.c_str(), target.c_str()) != 0) {
		error = std::format("Could not replace '{}' with '{}': {}", AtomicFile::ToUtf8(target), AtomicFile::ToUtf8(temp), SystemErrorText(errno));
		return false;
	}
	// The rename is atomic, but the directory entry itself is only durable once
	// the parent directory is synced. Some file systems reject fsync on a
	// directory; the replace already happened, so that cannot fail the save.
	std::string ignored_directory_error;
	(void)SyncDirectory(target.parent_path().empty() ? std::filesystem::path(".") : target.parent_path(), ignored_directory_error);
	return true;
#endif
}

bool AtomicFile::Commit(const std::filesystem::path& temp, const std::filesystem::path& target, std::string& error) {
	if (!SyncToDisk(temp, error)) {
		Discard(temp);
		return false;
	}
	if (!Replace(temp, target, error)) {
		Discard(temp);
		return false;
	}
	return true;
}

void AtomicFile::Discard(const std::filesystem::path& path) {
	std::error_code ec;
	std::filesystem::remove(path, ec);
}
