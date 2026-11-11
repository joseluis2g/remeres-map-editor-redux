//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#include "io/otbm/otbm_raw.h"
#include "io/sector_bundle_io.h"
#include "map/sector/houses_index.h"
#include "map/sector/map_bundle.h"
#include "map/sector/sector_geometry.h"
#include "util/sha256.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failures = 0;

void check(bool condition, const std::string& message) {
	if (!condition) {
		std::fprintf(stderr, "FAIL: %s\n", message.c_str());
		++failures;
	}
}

struct Buffer {
	std::vector<uint8_t> bytes;

	void raw8(uint8_t value) {
		bytes.push_back(value);
	}
	void escaped8(uint8_t value) {
		if (value == otbm_raw::kNodeStart || value == otbm_raw::kNodeEnd || value == otbm_raw::kEscape) {
			bytes.push_back(otbm_raw::kEscape);
		}
		bytes.push_back(value);
	}
	void u8(uint8_t value) {
		escaped8(value);
	}
	void u16(uint16_t value) {
		escaped8(static_cast<uint8_t>(value & 0xFF));
		escaped8(static_cast<uint8_t>((value >> 8) & 0xFF));
	}
	void u32(uint32_t value) {
		escaped8(static_cast<uint8_t>(value & 0xFF));
		escaped8(static_cast<uint8_t>((value >> 8) & 0xFF));
		escaped8(static_cast<uint8_t>((value >> 16) & 0xFF));
		escaped8(static_cast<uint8_t>((value >> 24) & 0xFF));
	}
	void str(std::string_view value) {
		u16(static_cast<uint16_t>(value.size()));
		for (const char character : value) {
			escaped8(static_cast<uint8_t>(character));
		}
	}
	void node(uint8_t type) {
		raw8(otbm_raw::kNodeStart);
		raw8(type);
	}
	void end() {
		raw8(otbm_raw::kNodeEnd);
	}
};

void append_monster_sidecar(const fs::path& path) {
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	if (file.is_open()) {
		file << "<?xml version=\"1.0\"?><monsters/>";
	}
}

std::vector<uint8_t> build_fixture() {
	Buffer buffer;
	for (int i = 0; i < 4; ++i) {
		buffer.raw8(0);
	}

	buffer.node(otbm_raw::Root);
	buffer.u32(4); // OTBM version
	buffer.u16(1024);
	buffer.u16(1024);
	buffer.u32(4);
	buffer.u32(4);

	buffer.node(otbm_raw::MapData);
	buffer.u8(1);
	buffer.str("sector test");
	buffer.u8(11);
	buffer.str("world-monster.xml");
	buffer.u8(13);
	buffer.str("world-house.xml");
	buffer.u8(24);
	buffer.str("world-zones.xml");

	// Aligned area at page 0,0,0: one regular tile and one house tile.
	buffer.node(otbm_raw::TileArea);
	buffer.u16(0);
	buffer.u16(0);
	buffer.u8(0);
	buffer.node(otbm_raw::Tile);
	buffer.u8(1);
	buffer.u8(2);
	buffer.u8(9); // OTBM_ATTR_ITEM
	buffer.u16(100);
	buffer.end();
	buffer.node(otbm_raw::HouseTile);
	buffer.u8(3);
	buffer.u8(4);
	buffer.u32(42);
	buffer.u8(3); // OTBM_ATTR_TILE_FLAGS
	buffer.u32(1);
	buffer.end();
	buffer.end(); // area

	// Aligned area at page 1,0,0.
	buffer.node(otbm_raw::TileArea);
	buffer.u16(256);
	buffer.u16(0);
	buffer.u8(0);
	buffer.node(otbm_raw::Tile);
	buffer.u8(1);
	buffer.u8(1);
	buffer.u8(9);
	buffer.u16(101);
	buffer.end();
	buffer.end();

	// Unaligned area crossing the page boundary at x=256.
	buffer.node(otbm_raw::TileArea);
	buffer.u16(100);
	buffer.u16(100);
	buffer.u8(0);
	buffer.node(otbm_raw::Tile);
	buffer.u8(200); // absolute 300 -> page 1
	buffer.u8(120); // absolute 220
	buffer.u8(9);
	buffer.u16(102);
	buffer.end();
	buffer.node(otbm_raw::Tile);
	buffer.u8(10); // absolute 110 -> page 0
	buffer.u8(10);
	buffer.u8(9);
	buffer.u16(103);
	buffer.end();
	buffer.end();

	buffer.node(otbm_raw::Towns);
	buffer.node(otbm_raw::Town);
	buffer.u32(1);
	buffer.str("Town");
	buffer.u16(5);
	buffer.u16(6);
	buffer.u8(7);
	buffer.end();
	buffer.end();

	buffer.node(otbm_raw::Waypoints);
	buffer.node(otbm_raw::Waypoint);
	buffer.str("wp");
	buffer.u16(8);
	buffer.u16(9);
	buffer.u8(0);
	buffer.end();
	buffer.end();

	buffer.end(); // map data
	buffer.end(); // root
	return buffer.bytes;
}

bool write_gzip(const fs::path& path, const std::vector<uint8_t>& bytes, std::string& error) {
	otbm_raw::GzipWriter writer;
	if (!writer.open(path, 1, error)) {
		return false;
	}
	if (!writer.write_raw(bytes.data(), bytes.size())) {
		error = "cannot write fixture";
		writer.abort();
		return false;
	}
	return writer.commit(error);
}

std::vector<otbm_raw::TileNode> tiles_of(const fs::path& path) {
	std::vector<otbm_raw::TileNode> tiles;
	otbm_raw::Document document;
	std::string error;
	if (!otbm_raw::load_document(path, document, error)) {
		check(false, "cannot load page: " + error);
		return tiles;
	}
	if (document.areas.size() != 1) {
		check(false, "page must have exactly one area");
		return tiles;
	}
	if (!otbm_raw::for_each_tile(document, document.areas.front(), [&](const otbm_raw::TileNode& tile) {
			tiles.push_back(tile);
			return true;
		}, error)) {
		check(false, "cannot walk page tiles: " + error);
	}
	return tiles;
}

} // namespace

int main() {
	check(util::sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256 empty");
	check(util::sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256 abc");

	check(sector::page_of(300, 220, 7) == sector::PageId { 1, 0, 7 }, "page_of");
	check(sector::page_filename(sector::PageId { 128, 125, 7 }, 7) == "0128-0125-07.g0007.otbm", "page filename");
	sector::PageId parsed;
	check(sector::parse_page_name("0128-0125-07.g0007.otbm", parsed) && parsed == sector::PageId { 128, 125, 7 }, "parse page name");

	const fs::path root = fs::temp_directory_path() / "rme-sector-bundle-test";
	std::error_code ignored;
	fs::remove_all(root, ignored);
	fs::create_directories(root, ignored);

	const fs::path input = root / "world.otbm";
	const fs::path bundle_dir = root / "bundle";
	const fs::path bundle2_dir = root / "bundle2";
	const fs::path merged = root / "merged.otbm";

	std::string error;
	const std::vector<uint8_t> fixture = build_fixture();
	check(write_gzip(input, fixture, error), "write fixture: " + error);
	append_monster_sidecar(root / "world-monster.xml");
	append_monster_sidecar(root / "world-house.xml");
	append_monster_sidecar(root / "world-zones.xml");
	append_monster_sidecar(root / "world-waypoint.xml");

	sector::SplitOptions options;
	options.compression_level = 1;
	options.jobs = 2;
	options.force = true;

	{
		otbm_raw::Document document;
		check(otbm_raw::load_document(input, document, error), "load fixture: " + error);
	}

	sector::SplitReport split_report;
	check(sector::split_otbm(input, bundle_dir, options, nullptr, split_report, error), "split: " + error);
	check(split_report.pages == 2, "two pages");
	check(split_report.tiles == 5, "five tiles");
	check(split_report.house_tiles == 1, "one house tile");

	sector::MapBundle bundle;
	const fs::path manifest = bundle_dir / "world.sectors.json";
	check(sector::MapBundle::load(manifest, bundle, error), "load manifest: " + error);
	check(bundle.pages.size() == 2, "manifest pages");
	check(bundle.map.tile_count == 5, "manifest tile count");

	sector::VerifyReport verify_report;
	check(sector::verify_bundle(manifest, true, verify_report, error), "verify: " + error);
	check(verify_report.ok, "verify ok");
	check(verify_report.tiles == 5, "verify tiles");
	check(verify_report.houses == 1, "verify houses");
	check(verify_report.house_tiles == 1, "verify house tiles");

	const auto* page_zero = bundle.find(sector::PageId { 0, 0, 0 });
	const auto* page_one = bundle.find(sector::PageId { 1, 0, 0 });
	check(page_zero != nullptr && page_one != nullptr, "both pages present");

	if (page_zero != nullptr) {
		const auto tiles = tiles_of(bundle.page_path(*page_zero));
		check(tiles.size() == 3, "page 0 has three tiles");
		if (tiles.size() == 3) {
			check(tiles[0].x == 1 && tiles[0].y == 2, "page 0 tile 1 position");
			check(tiles[1].x == 3 && tiles[1].y == 4, "page 0 house position");
			check(tiles[2].x == 110 && tiles[2].y == 110, "unaligned tile moved to page 0");
		}
	}
	if (page_one != nullptr) {
		const auto tiles = tiles_of(bundle.page_path(*page_one));
		check(tiles.size() == 2, "page 1 has two tiles");
		if (tiles.size() == 2) {
			check(tiles[0].x == 257 && tiles[0].y == 1, "page 1 aligned tile position");
			check(tiles[1].x == 300 && tiles[1].y == 220, "unaligned tile rewritten into page 1");
		}
	}

	sector::HousesIndex houses;
	check(sector::HousesIndex::load(bundle_dir / "world-houses.idx", houses, error), "load houses index: " + error);
	check(houses.house_count() == 1, "houses index count");
	const auto house_it = houses.houses().find(42);
	check(house_it != houses.houses().end() && house_it->second.size() == 1 &&
			house_it->second[0].x == 3 && house_it->second[0].y == 4 && house_it->second[0].z == 0,
		"house index tile");

	check(sector::merge_bundle(manifest, merged, 1, nullptr, error), "merge: " + error);
	otbm_raw::Document merged_document;
	check(otbm_raw::load_document(merged, merged_document, error), "load merged: " + error);
	check(merged_document.tile_count == 5, "merged tile count");
	check(merged_document.towns.valid(), "merged towns");
	check(merged_document.waypoints.valid(), "merged waypoints");
	check(merged_document.house_tiles.size() == 1, "merged house tiles");

	// The second split derives default sidecar names from "merged", so give it
	// the same waypoint companion the first bundle has.
	append_monster_sidecar(root / "merged-waypoint.xml");
	check(sector::split_otbm(merged, bundle2_dir, options, nullptr, split_report, error), "split merged: " + error);
	const fs::path manifest2 = split_report.manifest;
	sector::MapBundle bundle2;
	check(sector::MapBundle::load(manifest2, bundle2, error), "load second manifest: " + error);
	check(bundle.pages.size() == bundle2.pages.size(), "page count stable");
	for (size_t i = 0; i < bundle.pages.size() && i < bundle2.pages.size(); ++i) {
		check(bundle.pages[i].id == bundle2.pages[i].id, "page id stable");
		check(bundle.pages[i].tiles == bundle2.pages[i].tiles, "page tile count stable");
		check(bundle.pages[i].sha256 == bundle2.pages[i].sha256, "page hash stable");
	}

	sector::DiffReport diff_report;
	check(sector::diff_bundles(manifest, manifest2, diff_report, error), "diff: " + error);
	check(diff_report.equal, "bundles equal after round trip");

	check(bundle.to_json() == bundle.to_json(), "manifest deterministic");

	if (page_zero != nullptr) {
		std::vector<uint8_t> page_bytes;
		{
			std::ifstream file(bundle.page_path(*page_zero), std::ios::binary | std::ios::ate);
			if (file.is_open()) {
				const auto size = file.tellg();
				file.seekg(0, std::ios::beg);
				page_bytes.resize(static_cast<size_t>(size));
				file.read(reinterpret_cast<char*>(page_bytes.data()), size);
			}
		}
		check(!page_bytes.empty(), "read page for corruption test");
		if (!page_bytes.empty()) {
			page_bytes[page_bytes.size() / 2] ^= 0x01;
			std::ofstream file(bundle.page_path(*page_zero), std::ios::binary | std::ios::trunc);
			if (file.is_open()) {
				file.write(reinterpret_cast<const char*>(page_bytes.data()), static_cast<std::streamsize>(page_bytes.size()));
			}
			sector::VerifyReport corrupt_report;
			check(sector::verify_bundle(manifest, false, corrupt_report, error), "verify corrupt runs");
			check(!corrupt_report.ok, "corruption detected");
		}
	}

	if (failures == 0) {
		fs::remove_all(root, ignored);
		std::printf("sector bundle tests: ok\n");
		return 0;
	}

	std::fprintf(stderr, "sector bundle tests: %d failure(s), artifacts in %s\n", failures, root.string().c_str());
	return 1;
}
