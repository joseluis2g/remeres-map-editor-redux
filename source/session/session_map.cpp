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

#include "session/session_map.h"

#include "editor/editor.h"
#include "io/iomap_otbm.h"
#include "map/map.h"
#include "map/tile.h"

namespace rme::session {

bool BuildMiniMapBlob(
	const Map& source,
	std::span<const TileSnapshot> tiles,
	std::vector<uint8_t>& blob,
	std::string& error
) {
	Map mini;
	mini.setVersion(source.getVersion());
	mini.setWidth(source.getWidth());
	mini.setHeight(source.getHeight());

	for (const auto& snapshot : tiles) {
		if (!snapshot.tile) {
			continue;
		}
		(void)mini.setTile(snapshot.position, snapshot.tile->deepCopy());
	}

	MemoryNodeFileWriteHandle handle;
	IOMapOTBM iomap(source.getVersion());
	if (!iomap.saveMapToMemory(mini, handle)) {
		error = "Could not serialize the session tile snapshot.";
		return false;
	}

	const uint8_t* memory = handle.getMemory();
	const size_t size = handle.getSize();
	if (!memory || size == 0) {
		error = "The session tile snapshot is empty.";
		return false;
	}

	blob.assign(memory, memory + size);
	return true;
}

bool LoadMiniMapBlob(
	const std::vector<uint8_t>& blob,
	const MapVersion& version,
	Map& map,
	std::string& error
) {
	if (blob.empty()) {
		error = "The session tile snapshot is empty.";
		return false;
	}

	IOMapOTBM iomap(version);
	if (!iomap.loadMapFromMemory(map, blob.data(), blob.size())) {
		error = "Could not load the session tile snapshot.";
		return false;
	}
	return true;
}

MapIdentity BuildMapIdentity(const Editor& editor) {
	const Map& map = editor.map;

	MapIdentity identity;
	identity.map_path = map.getFilename();
	identity.map_name = map.getName();
	identity.map_width = static_cast<uint16_t>(map.getWidth());
	identity.map_height = static_cast<uint16_t>(map.getHeight());
	identity.otbm_version = static_cast<uint32_t>(map.getVersion().otbm);
	identity.client_version = static_cast<uint32_t>(map.getVersion().client);
	identity.items_major = static_cast<uint32_t>(map.getVersion().items_major);
	identity.identity_hash = ComputeIdentityHash(identity);
	return identity;
}

} // namespace rme::session
