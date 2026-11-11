//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#include "io/sector_bundle_io.h"
#include "io/otbm/otbm_raw.h"

#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitDifferent = 1;
constexpr int kExitVerifyFailed = 2;
constexpr int kExitIo = 3;
constexpr int kExitUsage = 4;

void print_usage() {
	std::fprintf(stderr,
		"usage:\n"
		"  rme-sectors split <world.otbm> <bundle-dir> [--level N] [--jobs N] [--force]\n"
		"  rme-sectors merge <bundle>/<map>.sectors.json <out.otbm> [--level N]\n"
		"  rme-sectors verify <bundle>/<map>.sectors.json [--deep] [--json]\n"
		"  rme-sectors diff <a.sectors.json> <b.sectors.json> [--json]\n"
		"  rme-sectors mark-refresh <world.otbm> <origmap-dir> <out.otbm> [--level N]\n");
}

bool parse_int(std::string_view text, int& value) {
	const auto* begin = text.data();
	const auto* end = text.data() + text.size();
	const auto result = std::from_chars(begin, end, value);
	return result.ec == std::errc() && result.ptr == end;
}

struct Options {
	int level = 4;
	int jobs = 0;
	bool force = false;
	bool deep = false;
	bool json = false;
	std::vector<std::string> positional;
};

bool parse_options(int argc, char** argv, Options& options) {
	for (int i = 2; i < argc; ++i) {
		const std::string_view argument = argv[i];
		if (argument == "--level") {
			if (i + 1 >= argc || !parse_int(argv[++i], options.level) || options.level < 1 || options.level > 9) {
				std::fprintf(stderr, "invalid --level\n");
				return false;
			}
		} else if (argument == "--jobs") {
			if (i + 1 >= argc || !parse_int(argv[++i], options.jobs) || options.jobs < 1) {
				std::fprintf(stderr, "invalid --jobs\n");
				return false;
			}
		} else if (argument == "--force") {
			options.force = true;
		} else if (argument == "--deep") {
			options.deep = true;
		} else if (argument == "--json") {
			options.json = true;
		} else if (argument == "--help" || argument == "-h") {
			print_usage();
			return false;
		} else if (!argument.empty() && argument.front() == '-') {
			std::fprintf(stderr, "unknown option: %s\n", argv[i]);
			return false;
		} else {
			options.positional.emplace_back(argument);
		}
	}
	return true;
}

int run_split(const Options& options) {
	if (options.positional.size() != 2) {
		std::fprintf(stderr, "split needs <world.otbm> <bundle-dir>\n");
		return kExitUsage;
	}

	io::ConsoleProgressSink progress;
	sector::SplitOptions split_options;
	split_options.compression_level = options.level;
	split_options.jobs = options.jobs;
	split_options.force = options.force;

	sector::SplitReport report;
	std::string error;
	if (!sector::split_otbm(options.positional[0], options.positional[1], split_options, &progress, report, error)) {
		std::fprintf(stderr, "split failed: %s\n", error.c_str());
		return kExitIo;
	}

	std::printf("manifest: %s\n", report.manifest.c_str());
	std::printf("pages: %u\ntiles: %llu\nhouses: %u\nhouse tiles: %u\npage bytes: %llu\n",
		report.pages,
		static_cast<unsigned long long>(report.tiles),
		report.houses,
		report.house_tiles,
		static_cast<unsigned long long>(report.page_bytes));
	for (const std::string& warning : report.warnings) {
		std::printf("warning: %s\n", warning.c_str());
	}
	return kExitOk;
}

int run_merge(const Options& options) {
	if (options.positional.size() != 2) {
		std::fprintf(stderr, "merge needs <manifest> <out.otbm>\n");
		return kExitUsage;
	}

	io::ConsoleProgressSink progress;
	std::string error;
	if (!sector::merge_bundle(options.positional[0], options.positional[1], options.level, &progress, error)) {
		std::fprintf(stderr, "merge failed: %s\n", error.c_str());
		return kExitIo;
	}

	std::error_code ec;
	const auto size = std::filesystem::file_size(options.positional[1], ec);
	if (!ec) {
		std::printf("wrote %s (%llu bytes)\n", options.positional[1].c_str(), static_cast<unsigned long long>(size));
	} else {
		std::printf("wrote %s\n", options.positional[1].c_str());
	}
	return kExitOk;
}

int run_verify(const Options& options) {
	if (options.positional.size() != 1) {
		std::fprintf(stderr, "verify needs <manifest>\n");
		return kExitUsage;
	}

	sector::VerifyReport report;
	std::string error;
	if (!sector::verify_bundle(options.positional[0], options.deep, report, error)) {
		std::fprintf(stderr, "verify failed: %s\n", error.c_str());
		return kExitIo;
	}

	if (options.json) {
		std::printf("%s\n", report.to_json().c_str());
	} else {
		std::printf("pages: %u\ntiles: %llu\nhouses: %u\nhouse tiles: %u\n",
			report.pages_checked,
			static_cast<unsigned long long>(report.tiles),
			report.houses,
			report.house_tiles);
		for (const std::string& message : report.warnings) {
			std::printf("warning: %s\n", message.c_str());
		}
		for (const std::string& message : report.errors) {
			std::printf("error: %s\n", message.c_str());
		}
		std::printf("%s\n", report.ok ? "ok" : "failed");
	}

	return report.ok ? kExitOk : kExitVerifyFailed;
}

int run_diff(const Options& options) {
	if (options.positional.size() != 2) {
		std::fprintf(stderr, "diff needs <a-manifest> <b-manifest>\n");
		return kExitUsage;
	}

	sector::DiffReport report;
	std::string error;
	if (!sector::diff_bundles(options.positional[0], options.positional[1], report, error)) {
		std::fprintf(stderr, "diff failed: %s\n", error.c_str());
		return kExitIo;
	}

	if (options.json) {
		std::printf("%s\n", report.to_json().c_str());
	} else {
		for (const std::string& page : report.added_pages) {
			std::printf("added page: %s\n", page.c_str());
		}
		for (const std::string& page : report.removed_pages) {
			std::printf("removed page: %s\n", page.c_str());
		}
		for (const std::string& page : report.changed_pages) {
			std::printf("changed page: %s\n", page.c_str());
		}
		for (const std::string& change : report.sidecar_changes) {
			std::printf("sidecar: %s\n", change.c_str());
		}
		for (const std::string& change : report.metadata_changes) {
			std::printf("metadata: %s\n", change.c_str());
		}
		std::printf("%s\n", report.equal ? "equal" : "different");
	}

	return report.equal ? kExitOk : kExitDifferent;
}

int run_mark_refresh(const Options& options) {
	if (options.positional.size() != 3) {
		std::fprintf(stderr, "mark-refresh needs <world.otbm> <origmap-dir> <out.otbm>\n");
		return kExitUsage;
	}

	const std::filesystem::path input = options.positional[0];
	const std::filesystem::path sec_dir = options.positional[1];
	const std::filesystem::path output = options.positional[2];

	std::unordered_set<uint64_t> refresh;
	refresh.reserve(800000);

	std::error_code directory_error;
	for (const auto& entry : std::filesystem::directory_iterator(sec_dir, std::filesystem::directory_options::skip_permission_denied, directory_error)) {
		if (!entry.is_regular_file() || entry.path().extension() != ".sec") {
			continue;
		}

		unsigned int sx = 0;
		unsigned int sy = 0;
		unsigned int sz = 0;
		if (std::sscanf(entry.path().filename().string().c_str(), "%u-%u-%u.sec", &sx, &sy, &sz) != 3) {
			continue;
		}

		std::ifstream file(entry.path());
		if (!file.is_open()) {
			std::fprintf(stderr, "warning: cannot open %s\n", entry.path().string().c_str());
			continue;
		}

		std::string line;
		while (std::getline(file, line)) {
			unsigned int lx = 0;
			unsigned int ly = 0;
			if (std::sscanf(line.c_str(), "%u-%u:", &lx, &ly) != 2) {
				continue;
			}
			if (line.find("Refresh") == std::string::npos) {
				continue;
			}
			const uint16_t x = static_cast<uint16_t>(sx * 32 + lx);
			const uint16_t y = static_cast<uint16_t>(sy * 32 + ly);
			refresh.insert((static_cast<uint64_t>(x) << 32) | (static_cast<uint64_t>(y) << 16) | sz);
		}
	}

	if (directory_error) {
		std::fprintf(stderr, "cannot read origmap directory: %s\n", directory_error.message().c_str());
		return kExitIo;
	}
	if (refresh.empty()) {
		std::fprintf(stderr, "no Refresh tiles found in %s\n", sec_dir.string().c_str());
		return kExitUsage;
	}

	otbm_raw::Document document;
	std::string error;
	if (!otbm_raw::load_document(input, document, error)) {
		std::fprintf(stderr, "cannot read map: %s\n", error.c_str());
		return kExitIo;
	}

	otbm_raw::GzipWriter writer;
	if (!writer.open(output, options.level, error)) {
		std::fprintf(stderr, "cannot open output: %s\n", error.c_str());
		return kExitIo;
	}

	uint64_t adjusted = 0;
	const auto adjust = [&refresh](uint16_t x, uint16_t y, uint8_t z, uint32_t flags) -> uint32_t {
		const uint64_t key = (static_cast<uint64_t>(x) << 32) | (static_cast<uint64_t>(y) << 16) | z;
		return refresh.contains(key) ? (flags | 0x20) : flags;
	};

	if (!otbm_raw::rewrite_tile_flags(document, writer, adjust, adjusted, error)) {
		writer.abort();
		std::fprintf(stderr, "rewrite failed: %s\n", error.c_str());
		return kExitIo;
	}
	if (!writer.commit(error)) {
		std::fprintf(stderr, "cannot write output: %s\n", error.c_str());
		return kExitIo;
	}

	std::printf("refresh positions: %zu\nchanged tiles: %llu\noutput: %s\n",
		refresh.size(),
		static_cast<unsigned long long>(adjusted),
		output.string().c_str());
	return kExitOk;
}

} // namespace

int main(int argc, char** argv) {
	if (argc < 2) {
		print_usage();
		return kExitUsage;
	}

	const std::string_view command = argv[1];
	if (command == "--help" || command == "-h" || command == "help") {
		print_usage();
		return kExitOk;
	}

	Options options;
	if (!parse_options(argc, argv, options)) {
		return kExitUsage;
	}

	if (command == "split") {
		return run_split(options);
	}
	if (command == "merge") {
		return run_merge(options);
	}
	if (command == "verify") {
		return run_verify(options);
	}
	if (command == "diff") {
		return run_diff(options);
	}
	if (command == "mark-refresh") {
		return run_mark_refresh(options);
	}

	std::fprintf(stderr, "unknown command: %s\n", argv[1]);
	print_usage();
	return kExitUsage;
}
