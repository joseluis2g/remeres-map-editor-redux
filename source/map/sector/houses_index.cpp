//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#include "map/sector/houses_index.h"

#include "util/atomic_file.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>

namespace sector {
namespace {

constexpr std::array<uint8_t, 4> kMagic { 'R', 'M', 'E', 'H' };
constexpr uint32_t kVersion = 1;

void append_u16(std::vector<uint8_t>& out, uint16_t value) {
	out.push_back(static_cast<uint8_t>(value & 0xFF));
	out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
}

void append_u32(std::vector<uint8_t>& out, uint32_t value) {
	out.push_back(static_cast<uint8_t>(value & 0xFF));
	out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
	out.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
	out.push_back(static_cast<uint8_t>((value >> 24) & 0xFF));
}

bool read_u8(std::span<const uint8_t> bytes, size_t& cursor, uint8_t& value) {
	if (cursor + 1 > bytes.size()) {
		return false;
	}
	value = bytes[cursor++];
	return true;
}

bool read_u16(std::span<const uint8_t> bytes, size_t& cursor, uint16_t& value) {
	if (cursor + 2 > bytes.size()) {
		return false;
	}
	value = static_cast<uint16_t>(bytes[cursor] | (bytes[cursor + 1] << 8));
	cursor += 2;
	return true;
}

bool read_u32(std::span<const uint8_t> bytes, size_t& cursor, uint32_t& value) {
	if (cursor + 4 > bytes.size()) {
		return false;
	}
	value = static_cast<uint32_t>(bytes[cursor]) |
		(static_cast<uint32_t>(bytes[cursor + 1]) << 8) |
		(static_cast<uint32_t>(bytes[cursor + 2]) << 16) |
		(static_cast<uint32_t>(bytes[cursor + 3]) << 24);
	cursor += 4;
	return true;
}

} // namespace

void HousesIndex::add(uint32_t house_id, uint16_t x, uint16_t y, uint8_t z) {
	houses_[house_id].push_back(HouseIndexTile { x, y, z });
}

uint32_t HousesIndex::tile_count() const {
	uint64_t total = 0;
	for (const auto& [id, tiles] : houses_) {
		(void)id;
		total += tiles.size();
	}
	return static_cast<uint32_t>(std::min<uint64_t>(total, std::numeric_limits<uint32_t>::max()));
}

void HousesIndex::sort_tiles() {
	for (auto& [id, tiles] : houses_) {
		(void)id;
		std::sort(tiles.begin(), tiles.end(), [](const HouseIndexTile& a, const HouseIndexTile& b) {
			if (a.z != b.z) {
				return a.z < b.z;
			}
			if (a.y != b.y) {
				return a.y < b.y;
			}
			return a.x < b.x;
		});
	}
}

std::vector<uint8_t> HousesIndex::serialize() const {
	HousesIndex ordered = *this;
	ordered.sort_tiles();

	std::vector<uint8_t> out;
	out.reserve(12 + ordered.tile_count() * 5 + ordered.house_count() * 8);
	out.insert(out.end(), kMagic.begin(), kMagic.end());
	append_u32(out, kVersion);
	append_u32(out, ordered.house_count());
	for (const auto& [house_id, tiles] : ordered.houses_) {
		append_u32(out, house_id);
		append_u32(out, static_cast<uint32_t>(tiles.size()));
		for (const HouseIndexTile& tile : tiles) {
			append_u16(out, tile.x);
			append_u16(out, tile.y);
			out.push_back(tile.z);
		}
	}
	return out;
}

bool HousesIndex::write(const std::filesystem::path& path, std::string& error) const {
	const std::vector<uint8_t> bytes = serialize();
	return util::write_file_atomic(path, std::span<const uint8_t>(bytes.data(), bytes.size()), error);
}

bool HousesIndex::parse(std::span<const uint8_t> bytes, HousesIndex& out, std::string& error) {
	if (bytes.size() < 12 || std::memcmp(bytes.data(), kMagic.data(), kMagic.size()) != 0) {
		error = "invalid houses index magic";
		return false;
	}
	size_t cursor = 4;
	uint32_t version = 0;
	if (!read_u32(bytes, cursor, version) || version != kVersion) {
		error = "unsupported houses index version";
		return false;
	}
	uint32_t house_count = 0;
	if (!read_u32(bytes, cursor, house_count)) {
		error = "truncated houses index";
		return false;
	}

	HousesIndex parsed;
	for (uint32_t i = 0; i < house_count; ++i) {
		uint32_t house_id = 0;
		uint32_t tile_count = 0;
		if (!read_u32(bytes, cursor, house_id) || !read_u32(bytes, cursor, tile_count)) {
			error = "truncated houses index entry";
			return false;
		}
		if (tile_count > 0 && static_cast<uint64_t>(cursor) + static_cast<uint64_t>(tile_count) * 5 > bytes.size()) {
			error = "truncated houses index tiles";
			return false;
		}
		auto& tiles = parsed.houses_[house_id];
		tiles.reserve(tile_count);
		for (uint32_t t = 0; t < tile_count; ++t) {
			HouseIndexTile tile;
			if (!read_u16(bytes, cursor, tile.x) || !read_u16(bytes, cursor, tile.y) || !read_u8(bytes, cursor, tile.z)) {
				error = "truncated house tile";
				return false;
			}
			tiles.push_back(tile);
		}
	}

	if (cursor != bytes.size()) {
		error = "trailing bytes in houses index";
		return false;
	}

	out = std::move(parsed);
	return true;
}

bool HousesIndex::load(const std::filesystem::path& path, HousesIndex& out, std::string& error) {
	std::ifstream file(path, std::ios::binary);
	if (!file.is_open()) {
		error = "cannot open houses index: " + path.string();
		return false;
	}
	std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	if (!file.good() && !file.eof()) {
		error = "cannot read houses index: " + path.string();
		return false;
	}
	return parse(std::span<const uint8_t>(bytes.data(), bytes.size()), out, error);
}

} // namespace sector
