//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Remere's Map Editor is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <http://www.gnu.org/licenses/>.
//////////////////////////////////////////////////////////////////////

#ifndef RME_SESSION_MAP_H_
#define RME_SESSION_MAP_H_

#include "session/session_file.h"

#include <span>
#include <string>
#include <vector>

class Editor;
class Map;
class Tile;
struct MapVersion;

namespace rme::session {

struct TileSnapshot {
	Position position;
	const Tile* tile = nullptr;
};

// Builds a mini OTBM from the supplied tiles, using the source map's version
// and dimensions. The blob is the same representation used by map saving.
[[nodiscard]] bool BuildMiniMapBlob(
	const Map& source,
	std::span<const TileSnapshot> tiles,
	std::vector<uint8_t>& blob,
	std::string& error
);

[[nodiscard]] bool LoadMiniMapBlob(
	const std::vector<uint8_t>& blob,
	const MapVersion& version,
	Map& map,
	std::string& error
);

[[nodiscard]] MapIdentity BuildMapIdentity(const Editor& editor);

} // namespace rme::session

#endif // RME_SESSION_MAP_H_
