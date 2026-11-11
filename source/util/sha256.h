//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Remere's Map Editor is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <http://www.gnu.org/licenses/>.
//////////////////////////////////////////////////////////////////////

#ifndef RME_UTIL_SHA256_H_
#define RME_UTIL_SHA256_H_

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

namespace util {

// Lowercase hexadecimal SHA-256 of the given bytes.
[[nodiscard]] std::string sha256_hex(std::span<const uint8_t> data);
[[nodiscard]] std::string sha256_hex(std::string_view data);
// Reads the whole file in binary mode. Returns false when it cannot be opened.
[[nodiscard]] bool sha256_file(const std::filesystem::path& path, std::string& out_hex, std::string& error);

} // namespace util

#endif // RME_UTIL_SHA256_H_
