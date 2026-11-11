//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#ifndef RME_MAP_SECTOR_HOUSES_INDEX_H_
#define RME_MAP_SECTOR_HOUSES_INDEX_H_

#include <cstdint>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace sector {

struct HouseIndexTile {
	uint16_t x = 0;
	uint16_t y = 0;
	uint8_t z = 0;
};

// Compact list of house tiles, independent from page residency. Mirrors the
// information the editor needs to hydrate Houses without loading every page.
class HousesIndex {
public:
	void add(uint32_t house_id, uint16_t x, uint16_t y, uint8_t z);

	[[nodiscard]] bool empty() const {
		return houses_.empty();
	}
	[[nodiscard]] uint32_t house_count() const {
		return static_cast<uint32_t>(houses_.size());
	}
	[[nodiscard]] uint32_t tile_count() const;
	[[nodiscard]] const std::map<uint32_t, std::vector<HouseIndexTile>>& houses() const {
		return houses_;
	}

	[[nodiscard]] std::vector<uint8_t> serialize() const;
	[[nodiscard]] bool write(const std::filesystem::path& path, std::string& error) const;
	[[nodiscard]] static bool load(const std::filesystem::path& path, HousesIndex& out, std::string& error);
	[[nodiscard]] static bool parse(std::span<const uint8_t> bytes, HousesIndex& out, std::string& error);

private:
	void sort_tiles();

	std::map<uint32_t, std::vector<HouseIndexTile>> houses_;
};

} // namespace sector

#endif // RME_MAP_SECTOR_HOUSES_INDEX_H_
