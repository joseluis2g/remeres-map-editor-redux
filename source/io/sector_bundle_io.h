//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#ifndef RME_IO_SECTOR_BUNDLE_IO_H_
#define RME_IO_SECTOR_BUNDLE_IO_H_

#include "io/progress_sink.h"
#include "map/sector/map_bundle.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace sector {

struct SplitOptions {
	int compression_level = 4;
	int jobs = 0; // 0 = hardware concurrency
	bool force = false;
};

struct SplitReport {
	std::string manifest;
	uint32_t pages = 0;
	uint64_t tiles = 0;
	uint32_t houses = 0;
	uint32_t house_tiles = 0;
	uint64_t page_bytes = 0;
	std::vector<std::string> warnings;
};

struct VerifyReport {
	bool ok = false;
	uint32_t pages_checked = 0;
	uint64_t tiles = 0;
	uint32_t houses = 0;
	uint32_t house_tiles = 0;
	std::vector<std::string> errors;
	std::vector<std::string> warnings;

	[[nodiscard]] std::string to_json() const;
};

struct DiffReport {
	bool equal = false;
	std::vector<std::string> added_pages;
	std::vector<std::string> removed_pages;
	std::vector<std::string> changed_pages;
	std::vector<std::string> sidecar_changes;
	std::vector<std::string> metadata_changes;

	[[nodiscard]] std::string to_json() const;
};

[[nodiscard]] bool split_otbm(const std::filesystem::path& input, const std::filesystem::path& bundle_dir, const SplitOptions& options, io::ProgressSink* progress, SplitReport& report, std::string& error);

[[nodiscard]] bool merge_bundle(const std::filesystem::path& manifest_path, const std::filesystem::path& output, int compression_level, io::ProgressSink* progress, std::string& error);

[[nodiscard]] bool verify_bundle(const std::filesystem::path& manifest_path, bool deep, VerifyReport& report, std::string& error);

[[nodiscard]] bool diff_bundles(const std::filesystem::path& manifest_a, const std::filesystem::path& manifest_b, DiffReport& report, std::string& error);

} // namespace sector

#endif // RME_IO_SECTOR_BUNDLE_IO_H_
