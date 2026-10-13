//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#include "editor/persistence/map_view_position_store.h"

#include "util/json.h"

#include <wx/filename.h>
#include <wx/stdpaths.h>

#include <fstream>
#include <spdlog/spdlog.h>

namespace {
	wxFileName storeFilePath() {
		return wxFileName(wxStandardPaths::Get().GetUserDataDir(), "map_view_positions.json");
	}

	nlohmann::json positionToJson(const Position& position) {
		return nlohmann::json {
			{ "x", position.x },
			{ "y", position.y },
			{ "z", position.z }
		};
	}

	std::optional<Position> positionFromJson(const nlohmann::json& value, const char* key) {
		if (!value.contains(key) || !value[key].is_object()) {
			return std::nullopt;
		}

		const nlohmann::json& node = value[key];
		const Position position(
			node.value("x", 0),
			node.value("y", 0),
			node.value("z", 0)
		);
		if (!position.isValid()) {
			return std::nullopt;
		}
		return position;
	}
}

MapViewPositionStore& MapViewPositionStore::instance() {
	static MapViewPositionStore store;
	return store;
}

void MapViewPositionStore::ensureLoaded() {
	if (loaded_) {
		return;
	}
	loaded_ = true;

	std::ifstream file(storeFilePath().GetFullPath().ToStdString());
	if (!file.is_open()) {
		return;
	}

	try {
		nlohmann::json document;
		file >> document;
		if (!document.is_object()) {
			return;
		}
		for (const auto& [path, value] : document.items()) {
			if (!value.is_object()) {
				continue;
			}
			Entry entry;
			entry.last = positionFromJson(value, "last");
			entry.start = positionFromJson(value, "start");
			if (entry.last || entry.start) {
				entries_.emplace(path, std::move(entry));
			}
		}
	} catch (const std::exception& e) {
		spdlog::warn("Failed to load map view positions: {}", e.what());
	}
}

std::optional<Position> MapViewPositionStore::getLast(const std::string& map_path) {
	if (map_path.empty()) {
		return std::nullopt;
	}
	ensureLoaded();

	const auto it = entries_.find(map_path);
	return it != entries_.end() ? it->second.last : std::nullopt;
}

void MapViewPositionStore::setLast(const std::string& map_path, const Position& position) {
	if (map_path.empty() || !position.isValid()) {
		return;
	}
	ensureLoaded();
	entries_[map_path].last = position;
	persist();
}

std::optional<Position> MapViewPositionStore::getStart(const std::string& map_path) {
	if (map_path.empty()) {
		return std::nullopt;
	}
	ensureLoaded();

	const auto it = entries_.find(map_path);
	return it != entries_.end() ? it->second.start : std::nullopt;
}

void MapViewPositionStore::setStart(const std::string& map_path, const Position& position) {
	if (map_path.empty() || !position.isValid()) {
		return;
	}
	ensureLoaded();
	entries_[map_path].start = position;
	persist();
}

void MapViewPositionStore::clearStart(const std::string& map_path) {
	if (map_path.empty()) {
		return;
	}
	ensureLoaded();

	const auto it = entries_.find(map_path);
	if (it == entries_.end()) {
		return;
	}
	it->second.start.reset();
	if (!it->second.last) {
		entries_.erase(it);
	}
	persist();
}

void MapViewPositionStore::persist() const {
	nlohmann::json document = nlohmann::json::object();
	for (const auto& [path, entry] : entries_) {
		nlohmann::json value = nlohmann::json::object();
		if (entry.last) {
			value["last"] = positionToJson(*entry.last);
		}
		if (entry.start) {
			value["start"] = positionToJson(*entry.start);
		}
		if (!value.empty()) {
			document[path] = std::move(value);
		}
	}

	const wxFileName file_path = storeFilePath();
	const wxString directory = file_path.GetPath();
	if (!wxDirExists(directory)) {
		wxMkdir(directory);
	}

	std::ofstream file(file_path.GetFullPath().ToStdString());
	if (!file.is_open()) {
		spdlog::warn("Failed to write map view positions to {}", file_path.GetFullPath().ToStdString());
		return;
	}
	file << document.dump(4);
}
