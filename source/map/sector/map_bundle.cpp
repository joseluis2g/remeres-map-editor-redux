//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#include "map/sector/map_bundle.h"

#include "util/atomic_file.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <set>
#include <span>
#include <sstream>

#include <nlohmann/json.hpp>

namespace sector {
namespace {

using json = nlohmann::ordered_json;

bool safe_relative(const std::string& value) {
	if (value.empty()) {
		return false;
	}
	const std::filesystem::path path(value);
	if (path.is_absolute()) {
		return false;
	}
	for (const auto& part : path) {
		if (part == "..") {
			return false;
		}
	}
	return true;
}

std::string read_text(const std::filesystem::path& path, std::string& error) {
	std::ifstream file(path, std::ios::binary);
	if (!file.is_open()) {
		error = "cannot open manifest: " + path.string();
		return {};
	}
	std::ostringstream buffer;
	buffer << file.rdbuf();
	if (!file.good() && !file.eof()) {
		error = "cannot read manifest: " + path.string();
		return {};
	}
	return buffer.str();
}

std::string required_string(const json& value, const char* key, std::string& error) {
	const auto it = value.find(key);
	if (it == value.end() || !it->is_string()) {
		error = std::string("missing string field: ") + key;
		return {};
	}
	return it->get<std::string>();
}

uint64_t required_u64(const json& value, const char* key, std::string& error) {
	const auto it = value.find(key);
	if (it == value.end() || !it->is_number_unsigned()) {
		error = std::string("missing unsigned field: ") + key;
		return 0;
	}
	return it->get<uint64_t>();
}

uint32_t required_u32(const json& value, const char* key, std::string& error) {
	const uint64_t number = required_u64(value, key, error);
	if (number > 0xFFFFFFFFull) {
		error = std::string("field out of range: ") + key;
		return 0;
	}
	return static_cast<uint32_t>(number);
}

uint16_t required_u16(const json& value, const char* key, std::string& error) {
	const uint64_t number = required_u64(value, key, error);
	if (number > 0xFFFFull) {
		error = std::string("field out of range: ") + key;
		return 0;
	}
	return static_cast<uint16_t>(number);
}

} // namespace

bool MapBundle::load(const std::filesystem::path& manifest_path, MapBundle& out, std::string& error) {
	const std::string text = read_text(manifest_path, error);
	if (text.empty()) {
		return false;
	}

	json document;
	try {
		document = json::parse(text);
	} catch (const std::exception& exception) {
		error = std::string("invalid manifest JSON: ") + exception.what();
		return false;
	}

	MapBundle bundle;
	bundle.root = manifest_path.parent_path();
	bundle.manifest_file = manifest_path;

	try {
		bundle.format = required_string(document, "format", error);
		if (!error.empty()) {
			return false;
		}
		if (bundle.format != kFormat) {
			error = "unsupported bundle format: " + bundle.format;
			return false;
		}
		bundle.format_version = required_u32(document, "format_version", error);
		if (!error.empty()) {
			return false;
		}
		if (bundle.format_version > kFormatVersion) {
			error = "bundle format version is newer than this tool";
			return false;
		}
		bundle.generation = required_u32(document, "generation", error);
		bundle.otbm.otbm = required_u32(document, "otbm_version", error);

		const auto items = document.find("items");
		if (items == document.end() || !items->is_object()) {
			error = "missing items object";
			return false;
		}
		bundle.otbm.items_major = required_u32(*items, "major", error);
		bundle.otbm.items_minor = required_u32(*items, "minor", error);
		if (document.contains("client")) {
			bundle.otbm.client = required_u32(document, "client", error);
		}

		const auto map = document.find("map");
		if (map == document.end() || !map->is_object()) {
			error = "missing map object";
			return false;
		}
		bundle.map.name = required_string(*map, "name", error);
		bundle.map.width = required_u16(*map, "width", error);
		bundle.map.height = required_u16(*map, "height", error);
		bundle.map.page_size = required_u16(*map, "page_size", error);
		bundle.map.tile_count = required_u64(*map, "tile_count", error);
		bundle.map.compression = required_string(*map, "compression", error);
		if (map->contains("description")) {
			bundle.map.description = (*map)["description"].get<std::string>();
		}
		if (map->contains("house_tile_count")) {
			bundle.map.house_tile_count = (*map)["house_tile_count"].get<uint64_t>();
		}

		if (document.contains("global")) {
			const auto& global = document["global"];
			bundle.global_file = required_string(global, "file", error);
			bundle.global_sha256 = required_string(global, "sha256", error);
		}

		if (document.contains("sidecars")) {
			const auto& sidecars = document["sidecars"];
			if (!sidecars.is_object()) {
				error = "sidecars must be an object";
				return false;
			}
			for (auto it = sidecars.begin(); it != sidecars.end(); ++it) {
				if (!it->is_object()) {
					error = "sidecar entry must be an object: " + it.key();
					return false;
				}
				SidecarRef ref;
				ref.file = required_string(*it, "file", error);
				ref.sha256 = required_string(*it, "sha256", error);
				bundle.sidecars.emplace(it.key(), std::move(ref));
			}
		}

		if (document.contains("houses_index")) {
			const auto& index = document["houses_index"];
			HousesIndexRef ref;
			ref.file = required_string(index, "file", error);
			ref.sha256 = required_string(index, "sha256", error);
			ref.houses = required_u32(index, "houses", error);
			ref.tiles = required_u32(index, "tiles", error);
			bundle.houses_index = std::move(ref);
		}

		const auto pages = document.find("pages");
		if (pages == document.end() || !pages->is_array()) {
			error = "missing pages array";
			return false;
		}
		for (const auto& page : *pages) {
			if (!page.is_object()) {
				error = "page entry must be an object";
				return false;
			}
			PageEntry entry;
			entry.id.qx = static_cast<uint16_t>(required_u32(page, "qx", error));
			entry.id.qy = static_cast<uint16_t>(required_u32(page, "qy", error));
			entry.id.z = static_cast<uint8_t>(required_u32(page, "z", error));
			entry.tiles = required_u32(page, "tiles", error);
			entry.bytes = required_u64(page, "bytes", error);
			entry.file = required_string(page, "file", error);
			entry.sha256 = required_string(page, "sha256", error);
			bundle.pages.push_back(std::move(entry));
		}
	} catch (const std::exception& exception) {
		error = std::string("invalid manifest field: ") + exception.what();
		return false;
	}

	if (!error.empty()) {
		return false;
	}

	bundle.sort_pages();
	if (!bundle.validate(error)) {
		return false;
	}

	out = std::move(bundle);
	return true;
}

std::string MapBundle::to_json() const {
	json document;
	document["format"] = format;
	document["format_version"] = format_version;
	document["generation"] = generation;
	document["otbm_version"] = otbm.otbm;
	document["items"] = {
		{ "major", otbm.items_major },
		{ "minor", otbm.items_minor }
	};
	if (otbm.client != 0) {
		document["client"] = otbm.client;
	}

	json map_object;
	map_object["name"] = map.name;
	map_object["width"] = map.width;
	map_object["height"] = map.height;
	if (!map.description.empty()) {
		map_object["description"] = map.description;
	}
	map_object["page_size"] = map.page_size;
	map_object["compression"] = map.compression;
	map_object["tile_count"] = map.tile_count;
	map_object["house_tile_count"] = map.house_tile_count;
	document["map"] = std::move(map_object);

	if (!global_file.empty()) {
		document["global"] = {
			{ "file", global_file },
			{ "sha256", global_sha256 }
		};
	}

	if (!sidecars.empty()) {
		json sidecar_object = json::object();
		for (const auto& [key, ref] : sidecars) {
			sidecar_object[key] = {
				{ "file", ref.file },
				{ "sha256", ref.sha256 }
			};
		}
		document["sidecars"] = std::move(sidecar_object);
	}

	if (houses_index.has_value()) {
		document["houses_index"] = {
			{ "file", houses_index->file },
			{ "sha256", houses_index->sha256 },
			{ "houses", houses_index->houses },
			{ "tiles", houses_index->tiles }
		};
	}

	json page_array = json::array();
	for (const PageEntry& page : pages) {
		page_array.push_back({
			{ "qx", page.id.qx },
			{ "qy", page.id.qy },
			{ "z", page.id.z },
			{ "tiles", page.tiles },
			{ "bytes", page.bytes },
			{ "file", page.file },
			{ "sha256", page.sha256 }
		});
	}
	document["pages"] = std::move(page_array);

	return document.dump(2) + "\n";
}

bool MapBundle::save_atomic(std::string& error) const {
	const std::string text = to_json();
	const auto* bytes = reinterpret_cast<const uint8_t*>(text.data());
	return util::write_file_atomic(manifest_path(), std::span<const uint8_t>(bytes, text.size()), error);
}

bool MapBundle::validate(std::string& error) const {
	if (format != kFormat) {
		error = "unsupported bundle format: " + format;
		return false;
	}
	if (format_version == 0 || format_version > kFormatVersion) {
		error = "unsupported bundle format version";
		return false;
	}
	if (generation == 0) {
		error = "generation must be greater than zero";
		return false;
	}
	if (map.page_size != kPageSize) {
		error = "unsupported page size; expected 256";
		return false;
	}
	if (map.width == 0 || map.height == 0) {
		error = "map width and height must be greater than zero";
		return false;
	}
	if (!global_file.empty() && !safe_relative(global_file)) {
		error = "global file path must be relative and must not contain '..'";
		return false;
	}
	for (const auto& [key, ref] : sidecars) {
		if (!safe_relative(ref.file)) {
			error = "sidecar path must be relative and must not contain '..': " + key;
			return false;
		}
	}
	if (houses_index.has_value() && !safe_relative(houses_index->file)) {
		error = "houses index path must be relative and must not contain '..'";
		return false;
	}

	std::set<PageId> seen;
	uint64_t total_tiles = 0;
	for (const PageEntry& page : pages) {
		if (!valid_page(page.id)) {
			error = std::format("invalid page coordinates: qx={} qy={} z={}", page.id.qx, page.id.qy, page.id.z);
			return false;
		}
		if (!seen.insert(page.id).second) {
			error = std::format("duplicate page: {}", page_node_name(page.id));
			return false;
		}
		if (page.file.empty() || !safe_relative(page.file)) {
			error = "page file path must be relative and must not contain '..'";
			return false;
		}
		if (page.bytes == 0) {
			error = std::format("page {} has zero bytes", page_node_name(page.id));
			return false;
		}
		total_tiles += page.tiles;
	}

	if (total_tiles != map.tile_count) {
		error = std::format("page tile count {} does not match map tile count {}", total_tiles, map.tile_count);
		return false;
	}
	return true;
}

const PageEntry* MapBundle::find(const PageId& id) const {
	for (const PageEntry& page : pages) {
		if (page.id == id) {
			return &page;
		}
	}
	return nullptr;
}

std::filesystem::path MapBundle::resolve(const std::string& relative) const {
	return root / std::filesystem::path(relative);
}

std::filesystem::path MapBundle::page_path(const PageEntry& page) const {
	return resolve(page.file);
}

void MapBundle::sort_pages() {
	std::sort(pages.begin(), pages.end(), [](const PageEntry& a, const PageEntry& b) {
		if (a.id.z != b.id.z) {
			return a.id.z < b.id.z;
		}
		if (a.id.qy != b.id.qy) {
			return a.id.qy < b.id.qy;
		}
		return a.id.qx < b.id.qx;
	});
}

void MapBundle::add_or_replace(PageEntry page) {
	for (PageEntry& existing : pages) {
		if (existing.id == page.id) {
			existing = std::move(page);
			return;
		}
	}
	pages.push_back(std::move(page));
}

} // namespace sector
