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
// Headless tests for the Canary-flavoured server scripting engine: it boots a
// private Lua state, loads revscriptsys-style scripts and dispatches world
// events against Server::World. No GUI, no editor Lua.

#include "server/api/script_engine.h"
#include "server/world/world.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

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

	class OpenMap final : public Server::WorldMap {
	public:
		bool isWalkable(const Position&) const override {
			return true;
		}
	};

	const char* kScript = R"lua(
local action = Action()
function action.onUse(player, itemId, fromPosition, targetId, toPosition)
	player:setStorageValue("used", (player:getStorageValue("used") or 0) + 1)
	Game.createMonster("Rat", Position(1, 1, 7))
	return true
end
action:id(300)
action:register()

local talk = TalkAction("/heal")
function talk.onSay(player, words, param)
	player:setStorageValue("heal", 1)
	return true
end
talk:register()

local step = MoveEvent()
step:type("stepin")
step:id(400)
function step.onStepIn(creature, itemId, position)
	creature:setStorageValue("stepped", 1)
	return true
end
step:register()

local ge = GlobalEvent("boot")
ge.onStartup = function()
	STARTED = true
end
ge:register()
)lua";

	void testDispatch() {
		Server::World world;
		OpenMap map;
		world.setMap(&map);

		Server::ScriptEngine engine;
		engine.setWorld(&world);
		check(engine.initialize(), "engine initializes");
		check(engine.executeString(kScript, "test_script"), "script loads and registers");

		const Server::EntityId player = world.spawn(Server::EntityKind::Player, "Hero", Position(0, 0, 7));

		engine.dispatchStartup();
		check(engine.executeString("if STARTED ~= true then error('startup did not fire') end", "check_startup"), "onStartup fired");

		check(engine.dispatchUse(player, 300, Position(0, 0, 7), 0, Position(0, 0, 7)), "onUse consumed the event");
		check(engine.getStorage(player, "used") == 1, "onUse ran once");
		check(world.aliveCount(Server::EntityKind::Monster) == 1, "onUse spawned a monster");

		check(engine.dispatchSay(player, "/heal 100"), "talk action consumed");
		check(engine.getStorage(player, "heal") == 1, "onSay ran");

		check(engine.dispatchStepIn(player, Position(5, 5, 7), 400), "step-in consumed");
		check(engine.getStorage(player, "stepped") == 1, "onStepIn ran");

		check(!engine.dispatchUse(player, 999, Position(0, 0, 7), 0, Position(0, 0, 7)), "unregistered id is not consumed");
	}

	void testLoadDirectoryAndReload() {
		const std::filesystem::path dir = std::filesystem::temp_directory_path() / "rme_server_script_test";
		std::filesystem::remove_all(dir);
		std::filesystem::create_directories(dir / "sub");
		{
			std::ofstream file(dir / "sub" / "quick.lua");
			file << "local a = Action()\n"
					"function a.onUse(player) player:setStorageValue(\"file\", 7) return true end\n"
					"a:id(500)\n"
					"a:register()\n";
		}

		Server::World world;
		Server::ScriptEngine engine;
		engine.setWorld(&world);
		check(engine.initialize(), "engine initializes for directory load");
		check(engine.loadDirectory(dir.string()) == 1, "one script file loaded");

		const Server::EntityId player = world.spawn(Server::EntityKind::Player, "Hero", Position(0, 0, 7));
		check(engine.dispatchUse(player, 500, Position(0, 0, 7), 0, Position(0, 0, 7)), "loaded action dispatches");
		check(engine.getStorage(player, "file") == 7, "loaded action ran");

		check(engine.reloadScripts(), "reload succeeds");
		check(engine.dispatchUse(player, 500, Position(0, 0, 7), 0, Position(0, 0, 7)), "action re-registered after reload");
		check(engine.getStorage(player, "file") == 7, "action ran after reload");

		std::filesystem::remove_all(dir);
	}

} // namespace

int main() {
	testDispatch();
	testLoadDirectoryAndReload();

	std::printf("server_script: %d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
