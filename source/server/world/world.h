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

#ifndef RME_SERVER_WORLD_WORLD_H_
#define RME_SERVER_WORLD_WORLD_H_

#include "server/world/entity.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Server {

	// Read-only view of the map the world runs on. The emulator implements this
	// over the editor's tiles; tests use a trivial in-memory implementation.
	class WorldMap {
	public:
		virtual ~WorldMap() = default;

		// True when an entity may stand on this position (ground present and no
		// blocking item). Out-of-bounds positions are not walkable.
		virtual bool isWalkable(const Position& position) const = 0;

		// Milliseconds a step onto this tile takes; 0 means blocked speed and is
		// treated as the default by the caller.
		virtual uint16_t groundSpeed(const Position& position) const {
			(void)position;
			return 100;
		}
	};

	// Minimal headless world simulation: a flat entity store plus a
	// deterministic fixed-step scheduler. No rendering, no scripting, no GUI.
	class World {
	public:
		void setMap(const WorldMap* map) {
			this->map = map;
		}
		const WorldMap* getMap() const {
			return map;
		}

		void clear();

		EntityId spawn(EntityKind kind, std::string name, const Position& position);
		Entity* get(EntityId id);
		const Entity* get(EntityId id) const;

		std::vector<Entity>& entities() {
			return store;
		}
		const std::vector<Entity>& entities() const {
			return store;
		}

		EntityId findPlayer() const;
		std::size_t aliveCount(EntityKind kind) const;

		// Attempts a single step. Returns false if blocked (the entity may still
		// turn to face the direction). force bypasses walkability checks.
		bool move(EntityId id, Direction dir, bool force = false);

		// True when nothing alive stands on the tile and the map allows it.
		bool isFree(const Position& position) const;

		// Nearest free tile to origin (origin first, then outward rings).
		Position findFreeNear(const Position& origin, int max_radius) const;

		// Advances monster AI by the given wall-clock delta and returns the new
		// world time in milliseconds.
		uint64_t advance(uint64_t delta_ms);

		uint64_t time() const {
			return world_time_ms;
		}

	private:
		bool canStepTo(const Position& from, const Position& to) const;

		const WorldMap* map = nullptr;
		std::vector<Entity> store;
		EntityId next_id = 1;
		uint64_t world_time_ms = 0;
	};

} // namespace Server

#endif // RME_SERVER_WORLD_WORLD_H_
