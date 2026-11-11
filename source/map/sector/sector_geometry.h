//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#ifndef RME_MAP_SECTOR_SECTOR_GEOMETRY_H_
#define RME_MAP_SECTOR_SECTOR_GEOMETRY_H_

#include <cstdint>
#include <compare>
#include <string>
#include <string_view>

namespace sector {

// Storage page: 256x256 tiles on one floor. This is the CipSoft client
// automap quadrant and the block the OTBM loader already uses.
inline constexpr uint16_t kPageSize = 256;
inline constexpr uint16_t kPageMask = kPageSize - 1;
inline constexpr int kPageShift = 8;

// Historic CipSoft server sector. Logical only in this design.
inline constexpr uint16_t kSectorSize = 32;

inline constexpr uint8_t kMaxLayers = 16;
inline constexpr uint16_t kMaxQuadrant = 255;
inline constexpr uint16_t kMaxCoordinate = 65535;

struct PageId {
	uint16_t qx = 0;
	uint16_t qy = 0;
	uint8_t z = 0;

	constexpr bool operator==(const PageId& other) const noexcept = default;
	constexpr auto operator<=>(const PageId& other) const noexcept = default;
};

struct PageIdHash {
	size_t operator()(const PageId& id) const noexcept {
		return (static_cast<size_t>(id.z) << 32) ^ (static_cast<size_t>(id.qy) << 16) ^ id.qx;
	}
};

[[nodiscard]] constexpr bool valid_page(const PageId& id) noexcept {
	return id.qx <= kMaxQuadrant && id.qy <= kMaxQuadrant && id.z < kMaxLayers;
}

[[nodiscard]] constexpr PageId page_of(uint16_t x, uint16_t y, uint8_t z) noexcept {
	return PageId { static_cast<uint16_t>(x >> kPageShift), static_cast<uint16_t>(y >> kPageShift), z };
}

[[nodiscard]] constexpr uint16_t page_base_x(const PageId& id) noexcept {
	return static_cast<uint16_t>(id.qx << kPageShift);
}

[[nodiscard]] constexpr uint16_t page_base_y(const PageId& id) noexcept {
	return static_cast<uint16_t>(id.qy << kPageShift);
}

[[nodiscard]] constexpr bool is_page_aligned(uint16_t value) noexcept {
	return (value & kPageMask) == 0;
}

// 64x64 SpatialHashGrid cells covered by a page, inclusive range.
[[nodiscard]] constexpr int page_first_cell(const PageId& id) noexcept {
	return static_cast<int>(id.qx) * (kPageSize / 64);
}

[[nodiscard]] constexpr int page_last_cell(const PageId& id) noexcept {
	return page_first_cell(id) + (kPageSize / 64) - 1;
}

// "0128-0125-07" (quadrant x, quadrant y, floor).
[[nodiscard]] std::string page_node_name(const PageId& id);
// "0128-0125-07.g0007.otbm".
[[nodiscard]] std::string page_filename(const PageId& id, uint32_t generation);
// Accepts "0128-0125-07", "0128-0125-07.g0007.otbm" and any suffix after the
// node name. Returns false on malformed input.
[[nodiscard]] bool parse_page_name(std::string_view name, PageId& out);

} // namespace sector

#endif // RME_MAP_SECTOR_SECTOR_GEOMETRY_H_
