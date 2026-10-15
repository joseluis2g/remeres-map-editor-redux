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

#include "server/world/world.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>

namespace Server {

	namespace {
		// Cheap deterministic mix so monsters wander reproducibly without rand().
		Direction wanderDirection(EntityId id, uint32_t step) {
			uint32_t h = id * 2654435761u + step * 2246822519u;
			h ^= h >> 15;
			h *= 0x2c1b3c6du;
			h ^= h >> 12;
			return static_cast<Direction>(h & 3u);
		}
	} // namespace

	void World::clear() {
		store.clear();
		next_id = 1;
		world_time_ms = 0;
	}

	EntityId World::spawn(EntityKind kind, std::string name, const Position& position) {
		Entity entity;
		entity.id = next_id++;
		entity.kind = kind;
		entity.name = std::move(name);
		entity.position = position;
		entity.prev_position = position;
		// The first action fires on the next advance inside this window.
		entity.next_action_ms = world_time_ms;
		store.push_back(std::move(entity));
		return store.back().id;
	}

	Entity* World::get(EntityId id) {
		// Ids are handed out sequentially from 1 and entities are never removed
		// (they only flip `alive`), so id maps straight onto the array slot.
		if (id == INVALID_ENTITY || id > store.size()) {
			return nullptr;
		}
		Entity& entity = store[id - 1];
		return entity.id == id ? &entity : nullptr;
	}

	const Entity* World::get(EntityId id) const {
		if (id == INVALID_ENTITY || id > store.size()) {
			return nullptr;
		}
		const Entity& entity = store[id - 1];
		return entity.id == id ? &entity : nullptr;
	}

	EntityId World::findPlayer() const {
		for (const Entity& entity : store) {
			if (entity.isPlayer()) {
				return entity.id;
			}
		}
		return INVALID_ENTITY;
	}

	std::size_t World::aliveCount(EntityKind kind) const {
		std::size_t count = 0;
		for (const Entity& entity : store) {
			if (entity.alive && entity.kind == kind) {
				++count;
			}
		}
		return count;
	}

	bool World::canStepTo(const Position& from, const Position& to) const {
		if (to == from) {
			return false;
		}
		if (map && !map->isWalkable(to)) {
			return false;
		}
		for (const Entity& entity : store) {
			if (entity.alive && entity.position == to) {
				return false;
			}
		}
		return true;
	}

	bool World::isFree(const Position& position) const {
		if (map && !map->isWalkable(position)) {
			return false;
		}
		for (const Entity& entity : store) {
			if (entity.alive && entity.position == position) {
				return false;
			}
		}
		return true;
	}

	Position World::findFreeNear(const Position& origin, int max_radius) const {
		for (int radius = 0; radius <= max_radius; ++radius) {
			for (int dx = -radius; dx <= radius; ++dx) {
				for (int dy = -radius; dy <= radius; ++dy) {
					if (std::max(std::abs(dx), std::abs(dy)) != radius) {
						continue;
					}
					const Position candidate(origin.x + dx, origin.y + dy, origin.z);
					if (isFree(candidate)) {
						return candidate;
					}
				}
			}
		}
		return origin;
	}

	bool World::move(EntityId id, Direction dir, bool force) {
		Entity* entity = get(id);
		if (!entity || !entity->alive) {
			return false;
		}

		entity->direction = dir;
		const Position target = step(entity->position, dir);
		if (!force && !canStepTo(entity->position, target)) {
			return false;
		}

		entity->prev_position = entity->position;
		entity->position = target;
		entity->step_start_ms = world_time_ms;
		return true;
	}

	uint64_t World::advance(uint64_t delta_ms) {
		world_time_ms += delta_ms;

		for (Entity& entity : store) {
			if (!entity.alive || !entity.isMonster()) {
				continue;
			}
			if (world_time_ms < entity.next_action_ms) {
				continue;
			}

			// Hold one heading for a few steps so monsters visibly roam instead of
			// twitching back and forth around their spawn tile. If that tile is
			// blocked (trees, water, another entity), try the other directions so a
			// monster on any open side still moves instead of freezing.
			const Direction first = wanderDirection(entity.id, entity.step_count / 3);
			bool moved = move(entity.id, first, false);
			for (uint8_t i = 1; i < 4 && !moved; ++i) {
				moved = move(entity.id, static_cast<Direction>((static_cast<uint8_t>(first) + i) & 3u), false);
			}
			++entity.step_count;
			entity.next_action_ms = world_time_ms + entity.step_interval_ms;
		}

		return world_time_ms;
	}

} // namespace Server
