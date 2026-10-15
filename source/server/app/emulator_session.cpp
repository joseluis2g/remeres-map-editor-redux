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

#include "server/app/emulator_session.h"

#include "game/creature.h"
#include "game/creatures.h"
#include "game/outfit.h"
#include "map/basemap.h"
#include "map/tile.h"

#include <algorithm>
#include <cstdlib>

namespace Server {

	bool MapWorldAdapter::isWalkable(const Position& position) const {
		if (!map) {
			return true;
		}
		const Tile* tile = map->getTile(position);
		if (!tile) {
			return false;
		}
		return tile->hasGround() && !tile->isBlocking();
	}

	EmulatorSession::~EmulatorSession() {
		stop();
	}

	bool EmulatorSession::start(const BaseMap* map, const Position& player_position, const std::string& scripts_directory, const std::string& player_name) {
		stop();

		this->map = map;
		adapter.setMap(map);
		world_runtime.setMap(&adapter);

		player_id = world_runtime.spawn(EntityKind::Player, player_name.empty() ? "Hero" : player_name, player_position);
		if (Entity* player = world_runtime.get(player_id)) {
			player->god = true;
			player->level = 100;
			player->health = 100000;
			player->max_health = 100000;
			player->look_type = 128;
			player->look_head = 78;
			player->look_body = 69;
			player->look_legs = 58;
			player->look_feet = 76;
			player->step_interval_ms = 220;
		}

		// Seed wandering monsters on nearby walkable tiles so the emulated world
		// is alive the moment the preview opens. Search outward so a player who
		// spawns in trees still gets some monsters on open ground.
		int seeded = 0;
		for (int radius = 2; radius <= 10 && seeded < 8; ++radius) {
			for (int dx = -radius; dx <= radius && seeded < 8; ++dx) {
				for (int dy = -radius; dy <= radius && seeded < 8; ++dy) {
					if (std::max(std::abs(dx), std::abs(dy)) != radius) {
						continue;
					}
					const Position spot(player_position.x + dx, player_position.y + dy, player_position.z);
					if (!adapter.isWalkable(spot)) {
						continue;
					}
					const EntityId id = world_runtime.spawn(EntityKind::Monster, "Rat", spot);
					if (Entity* monster = world_runtime.get(id)) {
						monster->god = true;
						monster->health = 100000;
						monster->max_health = 100000;
						monster->look_type = 21;
						monster->step_interval_ms = 400;
					}
					++seeded;
				}
			}
		}

		// Bring the map's own creature spawns near the player to life, so the
		// monsters already placed on the map move instead of standing still.
		populateFromMap(player_position, 18);

		script_engine.setWorld(&world_runtime);
		script_engine.setMonsterLookup([](const std::string& name, Server::MonsterInfo& out) {
			CreatureType* type = g_creatures[name];
			if (!type) {
				return false;
			}
			out.look_type = static_cast<uint16_t>(type->outfit.lookType);
			out.look_head = static_cast<uint8_t>(type->outfit.lookHead);
			out.look_body = static_cast<uint8_t>(type->outfit.lookBody);
			out.look_legs = static_cast<uint8_t>(type->outfit.lookLegs);
			out.look_feet = static_cast<uint8_t>(type->outfit.lookFeet);
			out.look_addons = static_cast<uint16_t>(type->outfit.lookAddon);
			out.is_npc = type->isNpc;
			return true;
		});
		if (!script_engine.initialize()) {
			return false;
		}
		script_engine.dispatchStartup();

		if (!scripts_directory.empty()) {
			script_engine.loadDirectory(scripts_directory);
		}

		running = true;
		return true;
	}

	void EmulatorSession::stop() {
		if (!running && player_id == INVALID_ENTITY) {
			return;
		}
		script_engine.dispatchShutdown();
		script_engine.shutdown();
		world_runtime.clear();
		map = nullptr;
		player_id = INVALID_ENTITY;
		running = false;
	}

	void EmulatorSession::populateFromMap(const Position& center, int radius) {
		if (!map) {
			return;
		}
		for (int dx = -radius; dx <= radius; ++dx) {
			for (int dy = -radius; dy <= radius; ++dy) {
				// Keep the tiles next to the player clear so they can still walk.
				if (std::max(std::abs(dx), std::abs(dy)) <= 1) {
					continue;
				}
				const Position position(center.x + dx, center.y + dy, center.z);
				const Tile* tile = map->getTile(position);
				if (!tile || !tile->creature) {
					continue;
				}

				const EntityId id = world_runtime.spawn(EntityKind::Monster, tile->creature->getName(), position);
				if (Entity* monster = world_runtime.get(id)) {
					const Outfit& outfit = tile->creature->getLookType();
					monster->look_type = static_cast<uint16_t>(outfit.lookType);
					monster->look_head = static_cast<uint8_t>(outfit.lookHead);
					monster->look_body = static_cast<uint8_t>(outfit.lookBody);
					monster->look_legs = static_cast<uint8_t>(outfit.lookLegs);
					monster->look_feet = static_cast<uint8_t>(outfit.lookFeet);
					monster->look_addons = static_cast<uint16_t>(outfit.lookAddon);
					monster->god = true;
					monster->health = 100000;
					monster->max_health = 100000;
					monster->step_interval_ms = 600;
				}
			}
		}
	}

	void EmulatorSession::update(uint64_t delta_ms) {
		if (!running) {
			return;
		}
		world_runtime.advance(delta_ms);
		script_engine.tick(world_runtime.time());
	}

	const Position* EmulatorSession::playerPosition() const {
		const Entity* entity = world_runtime.get(player_id);
		return entity ? &entity->position : nullptr;
	}

	bool EmulatorSession::walk(Direction dir) {
		if (!running) {
			return false;
		}
		return world_runtime.move(player_id, dir);
	}

	bool EmulatorSession::turn(Direction dir) {
		Entity* entity = world_runtime.get(player_id);
		if (!entity) {
			return false;
		}
		entity->direction = dir;
		return true;
	}

	EntityId EmulatorSession::spawnMonster(const std::string& name, const Position& position) {
		if (!running) {
			return INVALID_ENTITY;
		}
		const EntityId id = world_runtime.spawn(EntityKind::Monster, name, position);
		if (Entity* entity = world_runtime.get(id)) {
			entity->god = true;
			entity->health = 100000;
			entity->max_health = 100000;
			entity->look_type = 1;
			entity->step_interval_ms = 400;
		}
		return id;
	}

	bool EmulatorSession::reloadScripts() {
		return script_engine.reloadScripts();
	}

} // namespace Server
