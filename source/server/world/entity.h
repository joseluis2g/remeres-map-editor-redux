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

#ifndef RME_SERVER_WORLD_ENTITY_H_
#define RME_SERVER_WORLD_ENTITY_H_

#include "map/position.h"

#include <cstdint>
#include <string>

namespace Server {

	using EntityId = uint32_t;
	inline constexpr EntityId INVALID_ENTITY = 0;

	// Cardinal directions, independent from the editor's Direction so the
	// runtime core stays free of GUI/game headers and can be tested headless.
	enum class Direction : uint8_t {
		North = 0,
		East = 1,
		South = 2,
		West = 3,
	};

	enum class EntityKind : uint8_t {
		Player,
		Monster,
		Npc,
	};

	inline Position step(const Position& from, Direction dir) {
		Position to = from;
		switch (dir) {
			case Direction::North: --to.y; break;
			case Direction::East: ++to.x; break;
			case Direction::South: ++to.y; break;
			case Direction::West: --to.x; break;
		}
		return to;
	}

	inline Direction opposite(Direction dir) {
		return static_cast<Direction>((static_cast<uint8_t>(dir) + 2) & 3);
	}

	// Flat, copyable runtime entity. The world stores these contiguously and
	// indexes them by EntityId; nothing here owns map tiles or GUI state.
	struct Entity {
		EntityId id = INVALID_ENTITY;
		EntityKind kind = EntityKind::Monster;
		bool alive = true;
		bool god = false; // invincible mock used by the emulator preview

		std::string name;
		std::string type_name; // monster type name, empty for the player

		// Outfit (look) used by the preview renderer.
		uint16_t look_type = 0;
		uint8_t look_head = 0;
		uint8_t look_body = 0;
		uint8_t look_legs = 0;
		uint8_t look_feet = 0;
		uint16_t look_addons = 0;

		Position position;
		// Previous tile and start time of the current step, used by the preview
		// to interpolate the walk between tiles.
		Position prev_position;
		uint64_t step_start_ms = 0;
		Direction direction = Direction::South;

		uint32_t health = 100;
		uint32_t max_health = 100;
		uint16_t level = 1;

		// Movement pacing: milliseconds between steps.
		uint32_t step_interval_ms = 500;

		// Scheduler bookkeeping (monotonic world time in ms).
		uint64_t next_action_ms = 0;
		uint32_t step_count = 0;

		bool isPlayer() const {
			return kind == EntityKind::Player;
		}
		bool isMonster() const {
			return kind == EntityKind::Monster;
		}
	};

} // namespace Server

#endif // RME_SERVER_WORLD_ENTITY_H_
