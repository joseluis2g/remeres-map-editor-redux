//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#include "util/atomic_file.h"

#include <cerrno>
#include <fstream>
#include <system_error>

#ifdef _WIN32
	#include <windows.h>
#else
	#include <fcntl.h>
	#include <unistd.h>
#endif

namespace util {
namespace {

std::filesystem::path temp_path_for(const std::filesystem::path& target) {
	std::filesystem::path tmp = target;
	tmp += ".tmp";
	return tmp;
}

std::string error_with_code(const std::string& what) {
#ifdef _WIN32
	return what + " (error " + std::to_string(static_cast<unsigned long>(GetLastError())) + ")";
#else
	return what + " (" + std::error_code(errno, std::generic_category()).message() + ")";
#endif
}

} // namespace

bool fsync_file(const std::filesystem::path& path, std::string& error) {
#ifdef _WIN32
	HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (handle == INVALID_HANDLE_VALUE) {
		error = error_with_code("cannot open for fsync: " + path.string());
		return false;
	}
	const BOOL ok = FlushFileBuffers(handle);
	const DWORD last_error = ok ? 0 : GetLastError();
	CloseHandle(handle);
	if (!ok) {
		error = "FlushFileBuffers failed: " + path.string() + " (error " + std::to_string(static_cast<unsigned long>(last_error)) + ")";
		return false;
	}
	return true;
#else
	const int fd = ::open(path.c_str(), O_RDONLY);
	if (fd < 0) {
		error = error_with_code("cannot open for fsync: " + path.string());
		return false;
	}
	const int rc = ::fsync(fd);
	::close(fd);
	if (rc != 0) {
		error = error_with_code("fsync failed: " + path.string());
		return false;
	}
	return true;
#endif
}

bool fsync_directory(const std::filesystem::path& path, std::string& error) {
#ifdef _WIN32
	(void)path;
	(void)error;
	return true;
#else
	const int fd = ::open(path.c_str(), O_RDONLY | O_DIRECTORY);
	if (fd < 0) {
		error = error_with_code("cannot open directory for fsync: " + path.string());
		return false;
	}
	const int rc = ::fsync(fd);
	::close(fd);
	if (rc != 0) {
		error = error_with_code("directory fsync failed: " + path.string());
		return false;
	}
	return true;
#endif
}

bool replace_file(const std::filesystem::path& tmp, const std::filesystem::path& target, std::string& error) {
#ifdef _WIN32
	if (!MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		error = error_with_code("cannot replace " + target.string());
		return false;
	}
	return true;
#else
	std::error_code ec;
	std::filesystem::rename(tmp, target, ec);
	if (ec) {
		error = "cannot replace " + target.string() + ": " + ec.message();
		return false;
	}
	return true;
#endif
}

bool write_file_atomic(const std::filesystem::path& target, std::span<const uint8_t> data, std::string& error) {
	const std::filesystem::path tmp = temp_path_for(target);

	{
		std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
		if (!file.is_open()) {
			error = "cannot open for writing: " + tmp.string();
			return false;
		}
		if (!data.empty()) {
			file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
		}
		file.flush();
		if (!file.good()) {
			error = "write failed: " + tmp.string();
			file.close();
			std::error_code ignored;
			std::filesystem::remove(tmp, ignored);
			return false;
		}
	}

	if (!fsync_file(tmp, error)) {
		std::error_code ignored;
		std::filesystem::remove(tmp, ignored);
		return false;
	}
	if (!replace_file(tmp, target, error)) {
		std::error_code ignored;
		std::filesystem::remove(tmp, ignored);
		return false;
	}

	std::string fsync_error;
	(void)fsync_directory(target.parent_path(), fsync_error);
	return true;
}

} // namespace util
