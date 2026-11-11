//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#ifndef RME_MAP_SECTOR_MAP_BUNDLE_H_
#define RME_MAP_SECTOR_MAP_BUNDLE_H_

#include "map/sector/sector_geometry.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sector {

struct SidecarRef {
	std::string file;
	std::string sha256;
};

struct PageEntry {
	PageId id;
	uint32_t tiles = 0;
	uint64_t bytes = 0;
	std::string file;
	std::string sha256;
};

struct HousesIndexRef {
	std::string file;
	std::string sha256;
	uint32_t houses = 0;
	uint32_t tiles = 0;
};

struct MapVersions {
	uint32_t otbm = 0;
	uint32_t items_major = 0;
	uint32_t items_minor = 0;
	uint32_t client = 0;
};

struct MapMetadata {
	std::string name;
	uint16_t width = 0;
	uint16_t height = 0;
	std::string description;
	uint16_t page_size = kPageSize;
	std::string compression = "gzip";
	uint64_t tile_count = 0;
	uint64_t house_tile_count = 0;
};

class MapBundle {
public:
	static constexpr std::string_view kFormat = "rme-sector-map";
	static constexpr uint32_t kFormatVersion = 1;

	[[nodiscard]] static bool load(const std::filesystem::path& manifest_path, MapBundle& out, std::string& error);

	[[nodiscard]] bool save_atomic(std::string& error) const;
	[[nodiscard]] std::string to_json() const;
	[[nodiscard]] bool validate(std::string& error) const;

	[[nodiscard]] const PageEntry* find(const PageId& id) const;
	[[nodiscard]] std::filesystem::path resolve(const std::string& relative) const;
	[[nodiscard]] std::filesystem::path page_path(const PageEntry& page) const;
	[[nodiscard]] std::filesystem::path manifest_path() const {
		return manifest_file;
	}

	void sort_pages();
	void add_or_replace(PageEntry page);

	std::string format = std::string(kFormat);
	uint32_t format_version = kFormatVersion;
	uint32_t generation = 1;

	MapVersions otbm;
	MapMetadata map;

	std::string global_file;
	std::string global_sha256;

	std::map<std::string, SidecarRef> sidecars;
	std::optional<HousesIndexRef> houses_index;
	std::vector<PageEntry> pages;

	std::filesystem::path root;
	std::filesystem::path manifest_file;
};

} // namespace sector

#endif // RME_MAP_SECTOR_MAP_BUNDLE_H_
