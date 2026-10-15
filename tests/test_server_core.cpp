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
//
// Headless tests for the emulator world runtime (Server::World). No GUI, no
// scripting: a tiny mock map plus deterministic movement/ticks.
//
// Build/run: ctest -R server_core   (or run the executable directly)

#include "server/world/world.h"

#include <cstdio>
#include <cstdlib>

namespace {

	int g_failures = 0;
	int g_checks = 0;

	void check(bool condition, const char* what) {
		++g_checks;
		if (!condition) {
			++g_failures;
			std::printf("FAIL: %s\n", what);
		}
	}

	// Rectangular room with a single wall tile so movement is easy to reason about.
	class MockMap final : public Server::WorldMap {
	public:
		bool isWalkable(const Position& position) const override {
			if (position.x < 0 || position.y < 0 || position.x >= 100 || position.y >= 100) {
				return false;
			}
			return !(position.x == 5 && position.y == 5);
		}
	};

	void testSpawnAndLookup() {
		Server::World world;
		MockMap map;
		world.setMap(&map);

		const Server::EntityId player = world.spawn(Server::EntityKind::Player, "Hero", Position(10, 10, 7));
		const Server::EntityId monster = world.spawn(Server::EntityKind::Monster, "Rat", Position(12, 10, 7));

		check(player != monster, "spawned ids are distinct");
		check(world.findPlayer() == player, "findPlayer returns the player");
		check(world.aliveCount(Server::EntityKind::Monster) == 1, "one monster alive");
		check(world.get(monster) != nullptr, "monster is retrievable");
		check(world.get(999) == nullptr, "unknown id resolves to null");
	}

	void testPlayerMovement() {
		Server::World world;
		MockMap map;
		world.setMap(&map);

		const Server::EntityId player = world.spawn(Server::EntityKind::Player, "Hero", Position(10, 10, 7));

		check(world.move(player, Server::Direction::East), "step east succeeds");
		const Server::Entity* entity = world.get(player);
		check(entity->position == Position(11, 10, 7), "position advanced east");
		check(entity->direction == Server::Direction::East, "direction updated");

		// Standing next to the wall at (5,5): a step into it is refused but turns.
		world.move(player, Server::Direction::South); // -> (11,11)
		world.move(player, Server::Direction::North); // -> (11,10)
		world.entities();
		Server::Entity* raw = world.get(player);
		raw->position = Position(4, 5, 7);
		check(!world.move(player, Server::Direction::East), "blocked step returns false");
		check(raw->position == Position(4, 5, 7), "blocked step keeps position");
		check(raw->direction == Server::Direction::East, "blocked step still turns");
		check(world.move(player, Server::Direction::East, true), "forced step bypasses the wall");
		check(raw->position == Position(5, 5, 7), "forced step moved onto the wall");
	}

	void testOccupancy() {
		Server::World world;
		MockMap map;
		world.setMap(&map);

		const Server::EntityId player = world.spawn(Server::EntityKind::Player, "Hero", Position(10, 10, 7));
		world.spawn(Server::EntityKind::Monster, "Rat", Position(11, 10, 7));

		check(!world.move(player, Server::Direction::East), "cannot step onto another entity");
	}

	void testMonsterTick() {
		Server::World world;
		MockMap map;
		world.setMap(&map);

		const Server::EntityId monster = world.spawn(Server::EntityKind::Monster, "Rat", Position(50, 50, 7));
		world.get(monster)->step_interval_ms = 200;

		const Position spawn(50, 50, 7);
		bool displaced = false;
		for (int i = 0; i < 10; ++i) {
			world.advance(200);
			if (world.get(monster)->position != spawn) {
				displaced = true;
			}
		}

		check(world.get(monster)->step_count >= 10, "monster took a step every interval");
		check(world.time() == 2000, "world time accumulates");
		check(displaced, "monster left its spawn tile at least once");
		// With a held heading the wander should not just oscillate on the spawn tile.
		check(world.get(monster)->position != spawn, "monster is off its spawn tile after roaming");
	}

} // namespace

int main() {
	testSpawnAndLookup();
	testPlayerMovement();
	testOccupancy();
	testMonsterTick();

	std::printf("server_core: %d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
