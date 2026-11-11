//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#ifndef RME_UTIL_ATOMIC_FILE_H_
#define RME_UTIL_ATOMIC_FILE_H_

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace util {

// Replaces target with tmp. Windows uses MoveFileExW(REPLACE_EXISTING |
// WRITE_THROUGH); POSIX uses rename, which is atomic within a filesystem.
[[nodiscard]] bool replace_file(const std::filesystem::path& tmp, const std::filesystem::path& target, std::string& error);

// Flushes a file's contents to the storage device.
[[nodiscard]] bool fsync_file(const std::filesystem::path& path, std::string& error);

// Best effort on Windows, fsync on POSIX.
[[nodiscard]] bool fsync_directory(const std::filesystem::path& path, std::string& error);

// Writes to <target>.tmp in the same directory, fsyncs, then replaces target.
[[nodiscard]] bool write_file_atomic(const std::filesystem::path& target, std::span<const uint8_t> data, std::string& error);

} // namespace util

#endif // RME_UTIL_ATOMIC_FILE_H_
