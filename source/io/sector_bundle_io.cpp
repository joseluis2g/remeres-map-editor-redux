//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#include "io/sector_bundle_io.h"

#include "io/otbm/otbm_raw.h"
#include "map/sector/houses_index.h"
#include "util/atomic_file.h"
#include "util/sha256.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <filesystem>
#include <format>
#include <map>
#include <mutex>
#include <set>
#include <span>
#include <thread>

#include <nlohmann/json.hpp>

namespace sector {
namespace {

namespace fs = std::filesystem;
using json = nlohmann::ordered_json;

constexpr std::array<uint8_t, 4> kNullMagic { 0, 0, 0, 0 };

std::string path_utf8(const fs::path& path) {
	const auto u8 = path.u8string();
	return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string generic_string(const fs::path& path) {
	return path.generic_string();
}

bool safe_relative(const std::string& value) {
	if (value.empty()) {
		return false;
	}
	const fs::path path(value);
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

bool file_exists(const fs::path& path) {
	std::error_code ec;
	return fs::is_regular_file(path, ec);
}

bool file_size_of(const fs::path& path, uint64_t& out, std::string& error) {
	std::error_code ec;
	const auto size = fs::file_size(path, ec);
	if (ec) {
		error = "cannot size file " + path.string() + ": " + ec.message();
		return false;
	}
	out = static_cast<uint64_t>(size);
	return true;
}

bool hash_of(const fs::path& path, std::string& out, std::string& error) {
	return util::sha256_file(path, out, error);
}

struct PageWork {
	std::vector<uint32_t> area_indices;
	std::vector<std::vector<uint8_t>> extra_tiles;
	uint32_t tiles = 0;
};

bool write_root_header(otbm_raw::GzipWriter& writer, const otbm_raw::Header& header, bool with_attributes) {
	if (!writer.write_raw(kNullMagic.data(), kNullMagic.size())) {
		return false;
	}
	if (!writer.write_byte_raw(otbm_raw::kNodeStart) || !writer.write_byte_raw(otbm_raw::Root)) {
		return false;
	}
	if (!writer.write_u32_escaped(header.version) ||
		!writer.write_u16_escaped(header.width) ||
		!writer.write_u16_escaped(header.height) ||
		!writer.write_u32_escaped(header.items_major) ||
		!writer.write_u32_escaped(header.items_minor)) {
		return false;
	}
	if (!writer.write_byte_raw(otbm_raw::kNodeStart) || !writer.write_byte_raw(otbm_raw::MapData)) {
		return false;
	}
	if (with_attributes) {
		if (!header.map_attrs.empty() && !writer.write_raw(header.map_attrs.data(), header.map_attrs.size())) {
			return false;
		}
	}
	return true;
}

bool close_root(otbm_raw::GzipWriter& writer) {
	return writer.write_byte_raw(otbm_raw::kNodeEnd) && // map data
		writer.write_byte_raw(otbm_raw::kNodeEnd); // root
}

bool write_area_header(otbm_raw::GzipWriter& writer, uint16_t base_x, uint16_t base_y, uint8_t base_z) {
	return writer.write_byte_raw(otbm_raw::kNodeStart) &&
		writer.write_byte_raw(otbm_raw::TileArea) &&
		writer.write_u16_escaped(base_x) &&
		writer.write_u16_escaped(base_y) &&
		writer.write_u8_escaped(base_z);
}

bool write_page_file(const fs::path& path, const otbm_raw::Document& document, const PageWork& work, const PageId& id, const otbm_raw::Header& header, int level, PageEntry& entry, std::string& error) {
	otbm_raw::GzipWriter writer;
	if (!writer.open(path, level, error)) {
		return false;
	}
	if (!write_root_header(writer, header, false) ||
		!write_area_header(writer, page_base_x(id), page_base_y(id), id.z)) {
		error = "cannot write page header: " + path.string();
		writer.abort();
		return false;
	}

	for (const uint32_t area_index : work.area_indices) {
		const otbm_raw::AreaRef& area = document.areas[area_index];
		if (area.base_x != page_base_x(id) || area.base_y != page_base_y(id) || area.base_z != id.z) {
			error = std::format("area for page {} is outside its base", page_node_name(id));
			writer.abort();
			return false;
		}
		const size_t length = area.end_marker - area.children_begin;
		if (length > 0 && !writer.write_raw(document.bytes.data() + area.children_begin, length)) {
			error = "cannot write page tiles: " + path.string();
			writer.abort();
			return false;
		}
	}
	for (const std::vector<uint8_t>& tile : work.extra_tiles) {
		if (!writer.write_raw(tile.data(), tile.size())) {
			error = "cannot write page tile: " + path.string();
			writer.abort();
			return false;
		}
	}

	if (!writer.write_byte_raw(otbm_raw::kNodeEnd) || !close_root(writer)) {
		error = "cannot close page: " + path.string();
		writer.abort();
		return false;
	}
	if (!writer.commit(error)) {
		return false;
	}

	entry.id = id;
	entry.tiles = work.tiles;
	entry.file = generic_string(fs::path("sectors") / page_filename(id, 1));
	if (!file_size_of(path, entry.bytes, error) || !hash_of(path, entry.sha256, error)) {
		return false;
	}
	return true;
}

bool rewrite_unaligned_tile(const otbm_raw::Document& document, const otbm_raw::TileNode& tile, std::vector<uint8_t>& out, std::string& error) {
	const uint8_t offset_x = static_cast<uint8_t>(tile.x & 0xFF);
	const uint8_t offset_y = static_cast<uint8_t>(tile.y & 0xFF);

	out.clear();
	out.reserve(static_cast<size_t>(tile.end - tile.start) + 4);
	out.push_back(otbm_raw::kNodeStart);
	out.push_back(tile.type);

	auto append_escaped = [&out](uint8_t value) {
		if (value == otbm_raw::kNodeStart || value == otbm_raw::kNodeEnd || value == otbm_raw::kEscape) {
			out.push_back(otbm_raw::kEscape);
		}
		out.push_back(value);
	};
	append_escaped(offset_x);
	append_escaped(offset_y);

	const size_t begin = tile.after_offsets;
	const size_t end = tile.end;
	if (end < begin || end > document.bytes.size()) {
		error = "invalid tile span";
		return false;
	}
	out.insert(out.end(), document.bytes.begin() + begin, document.bytes.begin() + end);
	return true;
}

std::string default_sidecar_name(const std::string& stem, const std::string& suffix) {
	return stem + "-" + suffix + ".xml";
}

bool copy_sidecar(const fs::path& input_dir, const fs::path& bundle_dir, const std::string& key, const std::string& name, std::map<std::string, SidecarRef>& sidecars, std::vector<std::string>& warnings, std::string& error) {
	if (name.empty() || sidecars.contains(key)) {
		return true;
	}

	fs::path source = input_dir / fs::path(name);
	if (!file_exists(source)) {
		// Header may reference a companion that is not next to the map; try the
		// basename before giving up.
		source = input_dir / fs::path(name).filename();
	}
	if (!file_exists(source)) {
		warnings.push_back("sidecar not found: " + name);
		return true;
	}

	std::string relative = name;
	if (!safe_relative(relative)) {
		relative = fs::path(name).filename().string();
		warnings.push_back("sidecar path is absolute or unsafe, copied as basename: " + name);
	}

	const fs::path target = bundle_dir / fs::path(relative);
	std::error_code ec;
	if (!target.parent_path().empty()) {
		fs::create_directories(target.parent_path(), ec);
		if (ec) {
			error = "cannot create sidecar directory: " + ec.message();
			return false;
		}
	}
	fs::copy_file(source, target, fs::copy_options::overwrite_existing, ec);
	if (ec) {
		error = "cannot copy sidecar " + source.string() + ": " + ec.message();
		return false;
	}

	SidecarRef ref;
	ref.file = generic_string(fs::path(relative));
	if (!hash_of(target, ref.sha256, error)) {
		return false;
	}
	sidecars.emplace(key, std::move(ref));
	return true;
}

bool collect_sidecars(const fs::path& input, const fs::path& bundle_dir, const otbm_raw::Header& header, std::map<std::string, SidecarRef>& sidecars, std::vector<std::string>& warnings, std::string& error) {
	const fs::path input_dir = input.parent_path();
	const std::string stem = path_utf8(input.stem());

	const bool otbm5 = header.version >= 5;
	const std::string monster_name = otbm5 ? (header.spawn_file.empty() ? default_sidecar_name(stem, "monster") : header.spawn_file)
										  : std::string();
	const std::string spawn_name = otbm5 ? std::string() : (header.spawn_file.empty() ? default_sidecar_name(stem, "spawn") : header.spawn_file);
	const std::string npc_name = otbm5 ? (header.npc_file.empty() ? default_sidecar_name(stem, "npc") : header.npc_file) : std::string();
	const std::string house_name = header.house_file.empty() ? default_sidecar_name(stem, "house") : header.house_file;
	const std::string zones_name = header.zone_file.empty() ? default_sidecar_name(stem, "zones") : header.zone_file;
	const std::string waypoint_name = default_sidecar_name(stem, "waypoint");

	if (!spawn_name.empty()) {
		if (!copy_sidecar(input_dir, bundle_dir, "spawn", spawn_name, sidecars, warnings, error)) {
			return false;
		}
	}
	if (!monster_name.empty()) {
		if (!copy_sidecar(input_dir, bundle_dir, "monster", monster_name, sidecars, warnings, error)) {
			return false;
		}
	}
	if (!npc_name.empty()) {
		if (!copy_sidecar(input_dir, bundle_dir, "npc", npc_name, sidecars, warnings, error)) {
			return false;
		}
	}
	if (!copy_sidecar(input_dir, bundle_dir, "house", house_name, sidecars, warnings, error) ||
		!copy_sidecar(input_dir, bundle_dir, "zones", zones_name, sidecars, warnings, error) ||
		!copy_sidecar(input_dir, bundle_dir, "waypoint", waypoint_name, sidecars, warnings, error)) {
		return false;
	}
	return true;
}

} // namespace

std::string VerifyReport::to_json() const {
	json document;
	document["ok"] = ok;
	document["pages_checked"] = pages_checked;
	document["tiles"] = tiles;
	document["houses"] = houses;
	document["house_tiles"] = house_tiles;
	document["errors"] = errors;
	document["warnings"] = warnings;
	return document.dump(2);
}

std::string DiffReport::to_json() const {
	json document;
	document["equal"] = equal;
	document["added_pages"] = added_pages;
	document["removed_pages"] = removed_pages;
	document["changed_pages"] = changed_pages;
	document["sidecar_changes"] = sidecar_changes;
	document["metadata_changes"] = metadata_changes;
	return document.dump(2);
}

bool split_otbm(const fs::path& input, const fs::path& bundle_dir, const SplitOptions& options, io::ProgressSink* progress, SplitReport& report, std::string& error) {
	if (progress != nullptr) {
		progress->SetText("Reading monolithic map...");
		progress->SetPercent(0);
	}

	otbm_raw::Document document;
	if (!otbm_raw::load_document(input, document, error)) {
		return false;
	}

	std::error_code ec;
	fs::create_directories(bundle_dir, ec);
	if (ec) {
		error = "cannot create bundle directory: " + ec.message();
		return false;
	}

	const std::string stem = path_utf8(input.stem());
	const fs::path manifest_path = bundle_dir / (stem + ".sectors.json");
	if (file_exists(manifest_path) && !options.force) {
		error = "bundle manifest already exists (use --force): " + manifest_path.string();
		return false;
	}
	if (options.force) {
		fs::remove_all(bundle_dir / "sectors", ec);
		ec.clear();
		fs::remove(bundle_dir / "world-global.otbm", ec);
		ec.clear();
		fs::remove(bundle_dir / "world-houses.idx", ec);
		ec.clear();
		fs::remove(manifest_path, ec);
		ec.clear();
	}

	std::map<PageId, PageWork> work;
	for (uint32_t index = 0; index < document.areas.size(); ++index) {
		const otbm_raw::AreaRef& area = document.areas[index];
		if (area.tiles == 0) {
			continue;
		}
		if (area.aligned()) {
			const PageId id = page_of(area.base_x, area.base_y, area.base_z);
			PageWork& page = work[id];
			page.area_indices.push_back(index);
			page.tiles += area.tiles;
			continue;
		}

		bool failed = false;
		if (!otbm_raw::for_each_tile(document, area, [&](const otbm_raw::TileNode& tile) {
				const PageId id = page_of(tile.x, tile.y, tile.z);
				std::vector<uint8_t> rewritten;
				std::string tile_error;
				if (!rewrite_unaligned_tile(document, tile, rewritten, tile_error)) {
					error = tile_error;
					failed = true;
					return false;
				}
				PageWork& page = work[id];
				page.extra_tiles.push_back(std::move(rewritten));
				++page.tiles;
				return true;
			}, error)) {
			return false;
		}
		if (failed) {
			return false;
		}
	}

	std::vector<PageId> page_ids;
	page_ids.reserve(work.size());
	for (const auto& [id, page] : work) {
		page_ids.push_back(id);
	}

	const int level = options.compression_level;
	unsigned int job_count = static_cast<unsigned int>(options.jobs);
	if (job_count == 0) {
		job_count = std::thread::hardware_concurrency();
	}
	if (job_count == 0) {
		job_count = 1;
	}
	job_count = std::min<unsigned int>(job_count, static_cast<unsigned int>(std::max<size_t>(page_ids.size(), 1)));

	std::vector<PageEntry> entries(page_ids.size());
	std::vector<char> entry_ok(page_ids.size(), 0);
	const std::map<PageId, PageWork>& work_view = work;
	std::atomic<size_t> next_index { 0 };
	std::atomic<size_t> finished { 0 };
	std::atomic<bool> failed { false };
	std::mutex failure_mutex;
	std::mutex progress_mutex;
	std::string first_error;

	auto worker = [&]() {
		while (!failed.load(std::memory_order_relaxed)) {
			const size_t index = next_index.fetch_add(1, std::memory_order_relaxed);
			if (index >= page_ids.size()) {
				break;
			}
			if (progress != nullptr && progress->Cancelled()) {
				std::lock_guard lock(failure_mutex);
				if (first_error.empty()) {
					first_error = "cancelled";
				}
				failed.store(true);
				break;
			}

			const PageId id = page_ids[index];
			const fs::path page_path = bundle_dir / fs::path("sectors") / page_filename(id, 1);
			std::string page_error;
			PageEntry entry;
			if (!write_page_file(page_path, document, work_view.at(id), id, document.header, level, entry, page_error)) {
				std::lock_guard lock(failure_mutex);
				if (first_error.empty()) {
					first_error = page_error;
				}
				failed.store(true);
				break;
			}
			entries[index] = std::move(entry);
			entry_ok[index] = 1;

			const size_t done = finished.fetch_add(1, std::memory_order_relaxed) + 1;
			if (progress != nullptr) {
				std::lock_guard lock(progress_mutex);
				progress->SetPercent(static_cast<int>(70.0 * done / static_cast<double>(page_ids.size())));
			}
		}
	};

	if (progress != nullptr) {
		progress->SetText(std::format("Writing {} sector pages...", page_ids.size()));
	}
	std::vector<std::thread> threads;
	threads.reserve(job_count);
	for (unsigned int i = 0; i < job_count; ++i) {
		threads.emplace_back(worker);
	}
	for (auto& thread : threads) {
		thread.join();
	}
	if (failed.load()) {
		error = first_error.empty() ? "page writing failed" : first_error;
		return false;
	}

	if (progress != nullptr) {
		progress->SetText("Writing global map data...");
		progress->SetPercent(72);
	}

	const fs::path global_path = bundle_dir / "world-global.otbm";
	{
		otbm_raw::GzipWriter writer;
		if (!writer.open(global_path, level, error)) {
			return false;
		}
		if (!write_root_header(writer, document.header, true)) {
			error = "cannot write global header";
			writer.abort();
			return false;
		}
		if (document.towns.valid() && !writer.write_raw(document.bytes.data() + document.towns.begin, document.towns.size())) {
			error = "cannot write towns";
			writer.abort();
			return false;
		}
		if (document.waypoints.valid() && !writer.write_raw(document.bytes.data() + document.waypoints.begin, document.waypoints.size())) {
			error = "cannot write waypoints";
			writer.abort();
			return false;
		}
		if (!close_root(writer) || !writer.commit(error)) {
			return false;
		}
	}

	if (progress != nullptr) {
		progress->SetText("Writing houses index...");
		progress->SetPercent(80);
	}

	HousesIndex houses;
	for (const otbm_raw::HouseTileRef& tile : document.house_tiles) {
		houses.add(tile.house, tile.x, tile.y, tile.z);
	}
	const fs::path houses_path = bundle_dir / "world-houses.idx";
	if (!houses.write(houses_path, error)) {
		return false;
	}

	if (progress != nullptr) {
		progress->SetText("Copying sidecar files...");
		progress->SetPercent(85);
	}
	std::map<std::string, SidecarRef> sidecars;
	std::vector<std::string> warnings;
	if (!collect_sidecars(input, bundle_dir, document.header, sidecars, warnings, error)) {
		return false;
	}

	MapBundle bundle;
	bundle.root = bundle_dir;
	bundle.manifest_file = manifest_path;
	bundle.generation = 1;
	bundle.otbm.otbm = document.header.version;
	bundle.otbm.items_major = document.header.items_major;
	bundle.otbm.items_minor = document.header.items_minor;
	bundle.otbm.client = document.header.items_minor;
	bundle.map.name = stem;
	bundle.map.width = document.header.width;
	bundle.map.height = document.header.height;
	bundle.map.description = document.header.description;
	bundle.map.page_size = kPageSize;
	bundle.map.compression = document.was_gzip ? "gzip" : "none";
	bundle.map.tile_count = document.tile_count;
	bundle.map.house_tile_count = document.house_tiles.size();
	bundle.global_file = "world-global.otbm";
	bundle.sidecars = std::move(sidecars);
	if (!hash_of(global_path, bundle.global_sha256, error)) {
		return false;
	}
	{
		HousesIndexRef ref;
		ref.file = "world-houses.idx";
		ref.houses = houses.house_count();
		ref.tiles = houses.tile_count();
		if (!hash_of(houses_path, ref.sha256, error)) {
			return false;
		}
		bundle.houses_index = std::move(ref);
	}
	for (size_t i = 0; i < entries.size(); ++i) {
		if (entry_ok[i] == 0) {
			error = "internal error: missing page entry";
			return false;
		}
		bundle.pages.push_back(std::move(entries[i]));
	}
	bundle.sort_pages();

	if (!bundle.validate(error)) {
		return false;
	}

	if (progress != nullptr) {
		progress->SetText("Writing manifest...");
		progress->SetPercent(92);
	}
	if (!bundle.save_atomic(error)) {
		return false;
	}

	report.manifest = path_utf8(manifest_path);
	report.pages = static_cast<uint32_t>(bundle.pages.size());
	report.tiles = bundle.map.tile_count;
	report.houses = houses.house_count();
	report.house_tiles = houses.tile_count();
	for (const PageEntry& page : bundle.pages) {
		report.page_bytes += page.bytes;
	}
	report.warnings = std::move(warnings);

	if (progress != nullptr) {
		progress->SetText(std::format("Sectorized {} tiles into {} pages.", report.tiles, report.pages));
		progress->SetPercent(100);
	}
	return true;
}

bool merge_bundle(const fs::path& manifest_path, const fs::path& output, int compression_level, io::ProgressSink* progress, std::string& error) {
	MapBundle bundle;
	if (!MapBundle::load(manifest_path, bundle, error)) {
		return false;
	}

	otbm_raw::Document global;
	bool have_global = false;
	if (!bundle.global_file.empty()) {
		if (!otbm_raw::load_document(bundle.resolve(bundle.global_file), global, error)) {
			return false;
		}
		if (!global.areas.empty()) {
			error = "global OTBM must not contain tile areas";
			return false;
		}
		have_global = true;
	}

	otbm_raw::Header header;
	if (have_global) {
		header = global.header;
	} else if (!bundle.pages.empty()) {
		otbm_raw::Document first;
		if (!otbm_raw::load_document(bundle.page_path(bundle.pages.front()), first, error)) {
			return false;
		}
		header = first.header;
	} else {
		error = "bundle has no pages and no global file";
		return false;
	}

	otbm_raw::GzipWriter writer;
	if (!writer.open(output, compression_level, error)) {
		return false;
	}
	if (!write_root_header(writer, header, have_global)) {
		error = "cannot write merged header";
		writer.abort();
		return false;
	}

	uint64_t tiles = 0;
	for (size_t index = 0; index < bundle.pages.size(); ++index) {
		const PageEntry& entry = bundle.pages[index];
		if (progress != nullptr && index % 16 == 0) {
			progress->SetPercent(static_cast<int>(90.0 * static_cast<double>(index) / static_cast<double>(bundle.pages.size())));
			progress->SetText(std::format("Merging page {}...", page_node_name(entry.id)));
		}

		otbm_raw::Document page;
		if (!otbm_raw::load_document(bundle.page_path(entry), page, error)) {
			writer.abort();
			return false;
		}
		if (page.areas.size() != 1) {
			error = std::format("page {} has {} areas, expected 1", page_node_name(entry.id), page.areas.size());
			writer.abort();
			return false;
		}
		const otbm_raw::AreaRef& area = page.areas.front();
		if (area.base_x != page_base_x(entry.id) || area.base_y != page_base_y(entry.id) || area.base_z != entry.id.z) {
			error = std::format("page {} has an invalid base", page_node_name(entry.id));
			writer.abort();
			return false;
		}
		if (area.tiles != entry.tiles) {
			error = std::format("page {} tile count mismatch", page_node_name(entry.id));
			writer.abort();
			return false;
		}
		if (!write_area_header(writer, area.base_x, area.base_y, area.base_z)) {
			error = "cannot write merged area";
			writer.abort();
			return false;
		}
		const size_t length = area.end_marker - area.children_begin;
		if (length > 0 && !writer.write_raw(page.bytes.data() + area.children_begin, length)) {
			error = "cannot write merged tiles";
			writer.abort();
			return false;
		}
		if (!writer.write_byte_raw(otbm_raw::kNodeEnd)) {
			error = "cannot close merged area";
			writer.abort();
			return false;
		}
		tiles += area.tiles;
	}

	if (have_global) {
		if (global.towns.valid() && !writer.write_raw(global.bytes.data() + global.towns.begin, global.towns.size())) {
			error = "cannot write merged towns";
			writer.abort();
			return false;
		}
		if (global.waypoints.valid() && !writer.write_raw(global.bytes.data() + global.waypoints.begin, global.waypoints.size())) {
			error = "cannot write merged waypoints";
			writer.abort();
			return false;
		}
	}

	if (tiles != bundle.map.tile_count) {
		error = std::format("merged tile count {} does not match manifest {}", tiles, bundle.map.tile_count);
		writer.abort();
		return false;
	}

	if (!close_root(writer) || !writer.commit(error)) {
		return false;
	}

	if (progress != nullptr) {
		progress->SetPercent(100);
		progress->SetText(std::format("Merged {} tiles into {}.", tiles, output.string()));
	}
	return true;
}

bool verify_bundle(const fs::path& manifest_path, bool deep, VerifyReport& report, std::string& error) {
	report = VerifyReport {};
	MapBundle bundle;
	if (!MapBundle::load(manifest_path, bundle, error)) {
		return false;
	}

	auto add_error = [&report](std::string message) {
		report.errors.push_back(std::move(message));
	};
	auto add_warning = [&report](std::string message) {
		report.warnings.push_back(std::move(message));
	};

	if (!bundle.global_file.empty()) {
		const fs::path global_path = bundle.resolve(bundle.global_file);
		if (!file_exists(global_path)) {
			add_error("global file is missing: " + bundle.global_file);
		} else {
			uint64_t size = 0;
			std::string hash;
			std::string local_error;
			if (!file_size_of(global_path, size, local_error) || !hash_of(global_path, hash, local_error)) {
				add_error(local_error);
			} else if (hash != bundle.global_sha256) {
				add_error("global file hash mismatch");
			}
			otbm_raw::Document global;
			if (!otbm_raw::load_document(global_path, global, local_error)) {
				add_error("cannot parse global file: " + local_error);
			} else {
				if (!global.areas.empty()) {
					add_error("global file contains tile areas");
				}
				if (global.header.version != bundle.otbm.otbm ||
					global.header.items_major != bundle.otbm.items_major ||
					global.header.items_minor != bundle.otbm.items_minor ||
					global.header.width != bundle.map.width ||
					global.header.height != bundle.map.height) {
					add_error("global header does not match manifest");
				}
			}
		}
	} else {
		add_warning("bundle has no global file");
	}

	HousesIndex computed_houses;
	uint64_t tiles = 0;
	for (const PageEntry& entry : bundle.pages) {
		const fs::path page_path = bundle.page_path(entry);
		PageId parsed_id;
		if (!parse_page_name(fs::path(entry.file).filename().string(), parsed_id) || parsed_id != entry.id) {
			add_error("page file name does not match its coordinates: " + entry.file);
		}
		if (!file_exists(page_path)) {
			add_error("page is missing: " + entry.file);
			continue;
		}

		uint64_t size = 0;
		std::string hash;
		std::string local_error;
		if (!file_size_of(page_path, size, local_error)) {
			add_error(local_error);
			continue;
		}
		if (size != entry.bytes) {
			add_error(std::format("page {} size {} does not match manifest {}", page_node_name(entry.id), size, entry.bytes));
		}
		if (!hash_of(page_path, hash, local_error)) {
			add_error(local_error);
			continue;
		}
		if (hash != entry.sha256) {
			add_error(std::format("page {} hash mismatch", page_node_name(entry.id)));
		}

		otbm_raw::Document page;
		if (!otbm_raw::load_document(page_path, page, local_error)) {
			add_error(std::format("cannot parse page {}: {}", page_node_name(entry.id), local_error));
			continue;
		}
		if (page.areas.size() != 1) {
			add_error(std::format("page {} has {} areas, expected 1", page_node_name(entry.id), page.areas.size()));
			continue;
		}
		const otbm_raw::AreaRef& area = page.areas.front();
		if (area.base_x != page_base_x(entry.id) || area.base_y != page_base_y(entry.id) || area.base_z != entry.id.z) {
			add_error(std::format("page {} base does not match its coordinates", page_node_name(entry.id)));
		}
		if (area.tiles != entry.tiles) {
			add_error(std::format("page {} tile count {} does not match manifest {}", page_node_name(entry.id), area.tiles, entry.tiles));
		}
		if (page.tile_count != area.tiles) {
			add_error(std::format("page {} contains tiles outside its single area", page_node_name(entry.id)));
		}

		uint64_t page_tiles = 0;
		if (!otbm_raw::for_each_tile(page, area, [&](const otbm_raw::TileNode& tile) {
				if (page_of(tile.x, tile.y, tile.z) != entry.id) {
					add_error(std::format("page {} contains a tile outside its quadrant at {},{}", page_node_name(entry.id), tile.x, tile.y));
					return false;
				}
				++page_tiles;
				return true;
			}, local_error)) {
			add_error(local_error);
			continue;
		}
		if (page_tiles != area.tiles) {
			add_error(std::format("page {} tile walk found {} tiles, expected {}", page_node_name(entry.id), page_tiles, area.tiles));
		}
		tiles += area.tiles;
		++report.pages_checked;

		if (deep) {
			for (const otbm_raw::HouseTileRef& house_tile : page.house_tiles) {
				computed_houses.add(house_tile.house, house_tile.x, house_tile.y, house_tile.z);
			}
		}
	}

	if (tiles != bundle.map.tile_count) {
		add_error(std::format("verified tile count {} does not match manifest {}", tiles, bundle.map.tile_count));
	}

	for (const auto& [key, ref] : bundle.sidecars) {
		const fs::path sidecar_path = bundle.resolve(ref.file);
		if (!file_exists(sidecar_path)) {
			add_error("sidecar is missing: " + ref.file);
			continue;
		}
		std::string hash;
		std::string local_error;
		if (!hash_of(sidecar_path, hash, local_error)) {
			add_error(local_error);
			continue;
		}
		if (hash != ref.sha256) {
			add_error("sidecar hash mismatch: " + key);
		}
	}

	if (bundle.houses_index.has_value()) {
		const fs::path index_path = bundle.resolve(bundle.houses_index->file);
		if (!file_exists(index_path)) {
			add_error("houses index is missing: " + bundle.houses_index->file);
		} else {
			std::string hash;
			std::string local_error;
			if (!hash_of(index_path, hash, local_error)) {
				add_error(local_error);
			} else if (hash != bundle.houses_index->sha256) {
				add_error("houses index hash mismatch");
			}
			HousesIndex stored;
			if (!HousesIndex::load(index_path, stored, local_error)) {
				add_error("cannot parse houses index: " + local_error);
			} else {
				report.houses = stored.house_count();
				report.house_tiles = stored.tile_count();
				if (stored.house_count() != bundle.houses_index->houses || stored.tile_count() != bundle.houses_index->tiles) {
					add_error("houses index counts do not match manifest");
				}
				if (deep) {
					if (stored.serialize() != computed_houses.serialize()) {
						add_error("houses index does not match the pages");
					}
				}
			}
		}
	} else if (deep) {
		add_warning("bundle has no houses index");
	}

	report.tiles = tiles;
	report.ok = report.errors.empty();
	return true;
}

bool diff_bundles(const fs::path& manifest_a, const fs::path& manifest_b, DiffReport& report, std::string& error) {
	report = DiffReport {};
	MapBundle a;
	MapBundle b;
	if (!MapBundle::load(manifest_a, a, error) || !MapBundle::load(manifest_b, b, error)) {
		return false;
	}

	std::map<PageId, const PageEntry*> pages_a;
	std::map<PageId, const PageEntry*> pages_b;
	for (const PageEntry& page : a.pages) {
		pages_a.emplace(page.id, &page);
	}
	for (const PageEntry& page : b.pages) {
		pages_b.emplace(page.id, &page);
	}

	for (const auto& [id, page] : pages_a) {
		const auto other = pages_b.find(id);
		if (other == pages_b.end()) {
			report.removed_pages.push_back(page_node_name(id));
			continue;
		}
		if (page->sha256 != other->second->sha256 || page->tiles != other->second->tiles || page->bytes != other->second->bytes) {
			report.changed_pages.push_back(page_node_name(id));
		}
	}
	for (const auto& [id, page] : pages_b) {
		if (!pages_a.contains(id)) {
			report.added_pages.push_back(page_node_name(id));
		}
	}

	std::set<std::string> sidecar_keys;
	for (const auto& [key, ref] : a.sidecars) {
		sidecar_keys.insert(key);
	}
	for (const auto& [key, ref] : b.sidecars) {
		sidecar_keys.insert(key);
	}
	for (const std::string& key : sidecar_keys) {
		const auto left = a.sidecars.find(key);
		const auto right = b.sidecars.find(key);
		if (left == a.sidecars.end() || right == b.sidecars.end()) {
			report.sidecar_changes.push_back(key + ": only in one bundle");
			continue;
		}
		if (left->second.sha256 != right->second.sha256) {
			report.sidecar_changes.push_back(key + ": content changed");
		}
	}

	if (a.global_sha256 != b.global_sha256) {
		report.metadata_changes.push_back("global map data changed");
	}
	if (a.otbm.otbm != b.otbm.otbm || a.otbm.items_major != b.otbm.items_major || a.otbm.items_minor != b.otbm.items_minor) {
		report.metadata_changes.push_back("OTBM or items version changed");
	}
	if (a.map.width != b.map.width || a.map.height != b.map.height) {
		report.metadata_changes.push_back("map dimensions changed");
	}
	if (a.map.tile_count != b.map.tile_count) {
		report.metadata_changes.push_back("tile count changed");
	}
	if (a.map.description != b.map.description) {
		report.metadata_changes.push_back("description changed");
	}
	if (a.houses_index.has_value() != b.houses_index.has_value() ||
		(a.houses_index.has_value() && a.houses_index->sha256 != b.houses_index->sha256)) {
		report.metadata_changes.push_back("houses index changed");
	}

	report.equal = report.added_pages.empty() && report.removed_pages.empty() &&
		report.changed_pages.empty() && report.sidecar_changes.empty() && report.metadata_changes.empty();
	return true;
}

} // namespace sector
