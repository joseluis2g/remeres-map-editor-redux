//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#ifndef RME_MAP_VIEW_POSITION_STORE_H_
#define RME_MAP_VIEW_POSITION_STORE_H_

#include "map/position.h"

#include <map>
#include <optional>
#include <string>

// Editor-side per-map view memory, keyed by the map's file path:
//   - last:  the camera position the user was working at in the previous session
//   - start: the map's editor-only "start position" bookmark
// Both are kept outside the .otbm file, so they never dirty a map and never break
// TFS / Canary / Crystal Server compatibility.
class MapViewPositionStore {
public:
	static MapViewPositionStore& instance();

	[[nodiscard]] std::optional<Position> getLast(const std::string& map_path);
	void setLast(const std::string& map_path, const Position& position);

	[[nodiscard]] std::optional<Position> getStart(const std::string& map_path);
	void setStart(const std::string& map_path, const Position& position);
	void clearStart(const std::string& map_path);

private:
	struct Entry {
		std::optional<Position> last;
		std::optional<Position> start;
	};

	MapViewPositionStore() = default;

	void ensureLoaded();
	void persist() const;

	std::map<std::string, Entry, std::less<>> entries_;
	bool loaded_ = false;
};

inline MapViewPositionStore& g_map_view_positions = MapViewPositionStore::instance();

#endif // RME_MAP_VIEW_POSITION_STORE_H_
