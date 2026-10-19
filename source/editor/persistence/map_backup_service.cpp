//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////

#include "editor/persistence/map_backup_service.h"
#include "editor/editor.h"
#include "map/map.h"
#include "io/iomap_otbm.h"
#include "util/atomic_file.h"
#include "util/file_system.h"
#include <algorithm>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <spdlog/spdlog.h>

std::string MapBackupService::GenerateTimestampString(bool compact) {
	std::time_t now = std::time(nullptr);
	std::tm tm_now = *std::localtime(&now);
	char time_buf[64];
	if (compact) {
		std::strftime(time_buf, sizeof(time_buf), "%Y%m%d_%H%M%S", &tm_now);
	} else {
		std::strftime(time_buf, sizeof(time_buf), "%Y-%m-%d-%H-%M-%S", &tm_now);
	}
	return std::string(time_buf);
}

namespace {
	bool IsBackupTimestamp(const std::string& stamp) {
		// "%Y-%m-%d-%H-%M-%S"
		if (stamp.size() != 19) {
			return false;
		}
		for (size_t i = 0; i < stamp.size(); ++i) {
			const bool separator = i == 4 || i == 7 || i == 10 || i == 13 || i == 16;
			if (separator ? stamp[i] != '-' : std::isdigit(static_cast<unsigned char>(stamp[i])) == 0) {
				return false;
			}
		}
		return true;
	}
}

std::string MapBackupService::BackupPathFor(const std::string& target, const std::string& timestamp) {
	const std::filesystem::path path = AtomicFile::FromUtf8(target);
	const std::string stem = AtomicFile::ToUtf8(path.stem());
	const std::string extension = AtomicFile::ToUtf8(path.extension());
	const std::filesystem::path backup = path.parent_path() / AtomicFile::FromUtf8(stem + "." + timestamp + extension);
	return AtomicFile::ToUtf8(backup);
}

void MapBackupService::PruneBackups(const std::string& target, size_t keep) {
	if (keep == 0) {
		return;
	}

	const std::filesystem::path path = AtomicFile::FromUtf8(target);
	const std::filesystem::path directory = path.parent_path();
	const std::string prefix = AtomicFile::ToUtf8(path.stem()) + ".";
	const std::string extension = AtomicFile::ToUtf8(path.extension());
	if (extension.empty()) {
		return;
	}

	std::vector<std::pair<std::string, std::filesystem::path>> backups;
	std::error_code iterator_ec;
	for (const auto& entry : std::filesystem::directory_iterator(directory, iterator_ec)) {
		std::error_code entry_ec;
		if (!entry.is_regular_file(entry_ec) || entry_ec) {
			continue;
		}

		const std::string filename = AtomicFile::ToUtf8(entry.path().filename());
		if (filename.size() <= prefix.size() + extension.size()) {
			continue;
		}
		if (!filename.starts_with(prefix) || !filename.ends_with(extension)) {
			continue;
		}

		const std::string stamp = filename.substr(prefix.size(), filename.size() - prefix.size() - extension.size());
		if (!IsBackupTimestamp(stamp)) {
			continue;
		}
		backups.emplace_back(stamp, entry.path());
	}

	if (backups.size() <= keep) {
		return;
	}

	// Newest first; prune from the tail so the newest N survive even if one
	// removal fails.
	std::sort(backups.begin(), backups.end(), [](const auto& left, const auto& right) {
		return left.first > right.first;
	});
	for (size_t i = keep; i < backups.size(); ++i) {
		std::error_code remove_ec;
		std::filesystem::remove(backups[i].second, remove_ec);
		if (remove_ec) {
			spdlog::warn("MapBackupService: could not prune backup '{}': {}", AtomicFile::ToUtf8(backups[i].second), remove_ec.message());
		}
	}
}

bool MapBackupService::CreateSnapshot(
	Editor& editor,
	std::string& out_backup_path,
	std::string& out_error,
	const std::string& operation_tag
) {
	const std::string time_str = GenerateTimestampString(true);

	FileName target_file;
	if (editor.map.hasFile()) {
		FileName src(wxstr(editor.map.getFilename()));
		target_file = src;
		target_file.SetName(src.GetName() + "_" + operation_tag + "_" + time_str);
	} else {
		std::string dir = nstr(FileSystem::GetLocalDataDirectory());
		target_file.Assign(wxstr(dir + "untitled_" + operation_tag + "_" + time_str + ".otbm"));
	}

	out_backup_path = nstr(target_file.GetFullPath());

	const std::string original_spawnfile = editor.map.getSpawnFilename();
	const std::string original_monsterfile = editor.map.getMonsterFilename();
	const std::string original_npcfile = editor.map.getNpcFilename();
	const std::string original_housefile = editor.map.getHouseFilename();
	const std::string original_zonefile = editor.map.getZoneFilename();
	const std::string original_waypointfile = editor.map.getWaypointFilename();
	const bool original_changed = editor.map.hasChanged();
	const bool original_unnamed = editor.map.isUnnamed();

	const std::string snapshot_base = nstr(target_file.GetName());
	editor.map.setSpawnFilename(snapshot_base + "-spawn.xml");
	editor.map.setMonsterFilename(snapshot_base + "-monster.xml");
	editor.map.setNpcFilename(snapshot_base + "-npc.xml");
	editor.map.setHouseFilename(snapshot_base + "-house.xml");
	editor.map.setZoneFilename(snapshot_base + "-zones.xml");
	editor.map.setWaypointFilename(snapshot_base + "-waypoint.xml");

	IOMapOTBM mapsaver(editor.map.getVersion());
	const bool save_ok = mapsaver.saveMap(editor.map, target_file);

	// Restore original filenames, unnamed state, and preserve dirty state on both success and failure paths
	editor.map.setSpawnFilename(original_spawnfile);
	editor.map.setMonsterFilename(original_monsterfile);
	editor.map.setNpcFilename(original_npcfile);
	editor.map.setHouseFilename(original_housefile);
	editor.map.setZoneFilename(original_zonefile);
	editor.map.setWaypointFilename(original_waypointfile);
	editor.map.setUnnamed(original_unnamed);
	if (!original_changed && editor.map.hasChanged()) {
		editor.map.clearChanges();
	}

	if (!save_ok) {
		const std::string dir = nstr(target_file.GetPath(wxPATH_GET_SEPARATOR | wxPATH_GET_VOLUME));
		std::remove(nstr(target_file.GetFullPath()).c_str());
		std::remove((dir + snapshot_base + "-spawn.xml").c_str());
		std::remove((dir + snapshot_base + "-monster.xml").c_str());
		std::remove((dir + snapshot_base + "-npc.xml").c_str());
		std::remove((dir + snapshot_base + "-house.xml").c_str());
		std::remove((dir + snapshot_base + "-zones.xml").c_str());
		std::remove((dir + snapshot_base + "-waypoint.xml").c_str());

		out_error = "Failed to save backup map snapshot to: " + out_backup_path;
		spdlog::error("MapBackupService::CreateSnapshot: {}", out_error);
		return false;
	}

	spdlog::info("MapBackupService::CreateSnapshot: Created map snapshot at {}", out_backup_path);
	return true;
}
