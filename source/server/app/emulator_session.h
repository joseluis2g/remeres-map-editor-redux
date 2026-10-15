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

#ifndef RME_SERVER_APP_EMULATOR_SESSION_H_
#define RME_SERVER_APP_EMULATOR_SESSION_H_

#include "server/world/world.h"
#include "server/api/script_engine.h"

#include <string>

class BaseMap;

namespace Server {

	// Bridges the headless runtime to the editor's tile map: a position is
	// walkable when the tile exists, has ground and is not blocking.
	class MapWorldAdapter final : public WorldMap {
	public:
		void setMap(const BaseMap* value) {
			map = value;
		}
		bool isWalkable(const Position& position) const override;

	private:
		const BaseMap* map = nullptr;
	};

	// Owns the emulated world and its scripting engine for one preview session.
	// It reads the editor map but never mutates it.
	class EmulatorSession {
	public:
		EmulatorSession() = default;
		~EmulatorSession();

		bool start(const BaseMap* map, const Position& player_position, const std::string& scripts_directory, const std::string& player_name);
		void stop();
		bool isRunning() const {
			return running;
		}

		void update(uint64_t delta_ms);

		World& world() {
			return world_runtime;
		}
		const World& world() const {
			return world_runtime;
		}
		ScriptEngine& scripts() {
			return script_engine;
		}

		EntityId player() const {
			return player_id;
		}
		const Position* playerPosition() const;

		bool walk(Direction dir);
		bool turn(Direction dir);
		EntityId spawnMonster(const std::string& name, const Position& position);
		bool reloadScripts();

	private:
		void populateFromMap(const Position& center, int radius);

		World world_runtime;
		ScriptEngine script_engine;
		MapWorldAdapter adapter;
		const BaseMap* map = nullptr;
		EntityId player_id = INVALID_ENTITY;
		bool running = false;
	};

} // namespace Server

#endif // RME_SERVER_APP_EMULATOR_SESSION_H_
