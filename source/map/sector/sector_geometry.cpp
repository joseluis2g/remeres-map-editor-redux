//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#include "map/sector/sector_geometry.h"

#include <format>

namespace sector {

std::string page_node_name(const PageId& id) {
	return std::format("{:04}-{:04}-{:02}", id.qx, id.qy, id.z);
}

std::string page_filename(const PageId& id, uint32_t generation) {
	return std::format("{}.g{:04}.otbm", page_node_name(id), generation);
}

bool parse_page_name(std::string_view name, PageId& out) {
	if (name.size() < 13) {
		return false;
	}
	// dddd-dddd-dd
	auto read_digits = [&](size_t offset, size_t count, uint32_t max_value, uint32_t& value) {
		value = 0;
		for (size_t i = 0; i < count; ++i) {
			const char c = name[offset + i];
			if (c < '0' || c > '9') {
				return false;
			}
			value = value * 10 + static_cast<uint32_t>(c - '0');
		}
		return value <= max_value;
	};

	uint32_t qx = 0;
	uint32_t qy = 0;
	uint32_t z = 0;
	if (!read_digits(0, 4, kMaxQuadrant, qx) || name[4] != '-' ||
		!read_digits(5, 4, kMaxQuadrant, qy) || name[9] != '-' ||
		!read_digits(10, 2, kMaxLayers - 1, z)) {
		return false;
	}

	out = PageId { static_cast<uint16_t>(qx), static_cast<uint16_t>(qy), static_cast<uint8_t>(z) };
	return true;
}

} // namespace sector
