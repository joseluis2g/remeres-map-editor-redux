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

#include "server/api/script_engine.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace Server {

	namespace {

		constexpr std::size_t MAX_SCRIPT_SIZE = 4 * 1024 * 1024;

		bool readTextFile(const std::string& path, std::string& out) {
			std::ifstream file(path, std::ios::binary | std::ios::ate);
			if (!file.is_open()) {
				return false;
			}
			const std::streamsize size = file.tellg();
			if (size < 0 || static_cast<std::size_t>(size) > MAX_SCRIPT_SIZE) {
				return false;
			}
			out.resize(static_cast<std::size_t>(size));
			file.seekg(0, std::ios::beg);
			return size == 0 || static_cast<bool>(file.read(out.data(), size));
		}

		std::string directionName(Direction dir) {
			switch (dir) {
				case Direction::North: return "north";
				case Direction::East: return "east";
				case Direction::South: return "south";
				case Direction::West: return "west";
			}
			return "south";
		}

		bool resultConsumed(sol::protected_function_result& result) {
			if (!result.valid() || result.return_count() == 0) {
				return false;
			}
			const sol::object value = result.get<sol::object>();
			return value.is<bool>() && value.as<bool>();
		}

		// revscriptsys-style helpers. Scripts build a plain table and call
		// :register(); the C++ side harvests the table here. Keeping the sugar in
		// Lua avoids a usertype per event and lets event handlers be plain fields.
		constexpr const char* kPrelude = R"lua(
local function collect(dst, ...)
	for _, value in ipairs({ ... }) do
		dst[#dst + 1] = value
	end
end

function Action()
	local o = { itemIds = {}, actionIds = {}, uniqueIds = {} }
	function o:id(...) collect(o.itemIds, ...) return o end
	function o:aid(...) collect(o.actionIds, ...) return o end
	function o:uid(...) collect(o.uniqueIds, ...) return o end
	function o:register() __server.registerAction(o) return o end
	return o
end

function MoveEvent()
	local o = { eventType = "stepin", itemIds = {}, positions = {} }
	function o:type(kind) o.eventType = kind return o end
	function o:id(...) collect(o.itemIds, ...) return o end
	function o:position(position) o.positions[#o.positions + 1] = position return o end
	function o:register() __server.registerMoveEvent(o) return o end
	return o
end

function TalkAction(...)
	local o = { words = {}, caseInsensitive = true }
	collect(o.words, ...)
	function o:separator(sep) o.separatorValue = sep return o end
	function o:register() __server.registerTalkAction(o) return o end
	return o
end

function GlobalEvent(name)
	local o = { name = name or "", eventType = "startup", intervalMs = 0 }
	function o:type(kind) o.eventType = kind return o end
	function o:interval(ms) o.intervalMs = ms return o end
	function o:register() __server.registerGlobalEvent(o) return o end
	return o
end
)lua";

	} // namespace

	Entity* LuaEntityRef::resolve() const {
		return (engine && engine->getWorld()) ? engine->getWorld()->get(id) : nullptr;
	}

	ScriptEngine::ScriptEngine() = default;

	ScriptEngine::~ScriptEngine() {
		shutdown();
	}

	void ScriptEngine::log(const std::string& message, bool is_error) {
		if (output_callback) {
			output_callback(message, is_error);
			return;
		}
		if (is_error) {
			spdlog::error("[server] {}", message);
		} else {
			spdlog::info("[server] {}", message);
		}
	}

	void ScriptEngine::chat(const std::string& speaker, const std::string& text, ChatKind kind) {
		if (chat_callback) {
			chat_callback(speaker, text, kind);
			return;
		}
		if (kind == ChatKind::Broadcast) {
			spdlog::info("[broadcast] {}", text);
		} else if (speaker.empty()) {
			spdlog::info("{}", text);
		} else {
			spdlog::info("{}: {}", speaker, text);
		}
	}

	void ScriptEngine::clearRegistries() {
		actions.clear();
		move_events.clear();
		talk_events.clear();
		global_events.clear();
	}

	void ScriptEngine::clearStateRefs() {
		clearRegistries();
		storage.clear();
	}

	int64_t ScriptEngine::getStorage(EntityId entity, const std::string& key) const {
		const auto entity_it = storage.find(entity);
		if (entity_it == storage.end()) {
			return 0;
		}
		const auto value_it = entity_it->second.find(key);
		return value_it == entity_it->second.end() ? 0 : value_it->second;
	}

	void ScriptEngine::setStorage(EntityId entity, const std::string& key, int64_t value) {
		storage[entity][key] = value;
	}

	bool ScriptEngine::initialize() {
		if (initialized) {
			return true;
		}

		try {
			state.open_libraries(
				sol::lib::base,
				sol::lib::coroutine,
				sol::lib::string,
				sol::lib::table,
				sol::lib::math,
				sol::lib::utf8,
				sol::lib::os
			);

			// Sandbox: no file/process access from server scripts.
			state["io"] = sol::nil;
			state["loadfile"] = sol::nil;
			state["dofile"] = sol::nil;
			if (state["os"].valid()) {
				state["os"]["execute"] = sol::nil;
				state["os"]["exit"] = sol::nil;
				state["os"]["remove"] = sol::nil;
				state["os"]["rename"] = sol::nil;
				state["os"]["tmpname"] = sol::nil;
				state["os"]["getenv"] = sol::nil;
				state["os"]["setlocale"] = sol::nil;
			}
			if (state["package"].valid()) {
				state["package"]["loadlib"] = sol::nil;
				if (state["package"]["searchers"].valid()) {
					sol::table searchers = state["package"]["searchers"];
					searchers[3] = sol::nil;
					searchers[4] = sol::nil;
				}
			}

			state["print"] = [this](sol::variadic_args args) {
				std::ostringstream out;
				bool first = true;
				for (auto value : args) {
					if (!first) {
						out << '\t';
					}
					first = false;
					sol::state_view view(value.lua_state());
					out << view["tostring"](value).get<std::string>();
				}
				log(out.str(), false);
			};

			registerBindings();

			if (!runChunk(kPrelude, "=server_prelude")) {
				return false;
			}

			initialized = true;
			return true;
		} catch (const sol::error& error) {
			last_error = std::string("Script engine init failed: ") + error.what();
			log(last_error, true);
			return false;
		} catch (const std::exception& error) {
			last_error = std::string("Script engine init failed: ") + error.what();
			log(last_error, true);
			return false;
		}
	}

	void ScriptEngine::shutdown() {
		clearStateRefs();
		if (initialized) {
			state = sol::state();
			initialized = false;
		}
	}

	void ScriptEngine::registerBindings() {
		state.new_usertype<Position>(
			"Position",
			sol::constructors<Position(), Position(int, int, int)>(),
			"x", &Position::x,
			"y", &Position::y,
			"z", &Position::z,
			sol::meta_function::to_string, [](const Position& position) {
				return std::to_string(position.x) + ":" + std::to_string(position.y) + ":" + std::to_string(position.z);
			},
			sol::meta_function::equal_to, [](const Position& a, const Position& b) {
				return a.x == b.x && a.y == b.y && a.z == b.z;
			}
		);

		// new_usertype installs a table under `Position`; scripts expect to call
		// it, so expose a callable global constructor on top of it.
		state["Position"] = [](sol::variadic_args args) {
			const int x = args.size() > 0 && args[0].is<int>() ? args[0].as<int>() : 0;
			const int y = args.size() > 1 && args[1].is<int>() ? args[1].as<int>() : 0;
			const int z = args.size() > 2 && args[2].is<int>() ? args[2].as<int>() : 0;
			return Position(x, y, z);
		};

		state.new_usertype<LuaEntityRef>(
			"Creature",
			sol::no_constructor,
			"getPosition", [](const LuaEntityRef& ref) {
				const Entity* entity = ref.resolve();
				return entity ? entity->position : Position();
			},
			"getName", [](const LuaEntityRef& ref) -> std::string {
				const Entity* entity = ref.resolve();
				return entity ? entity->name : std::string();
			},
			"getHealth", [](const LuaEntityRef& ref) -> int {
				const Entity* entity = ref.resolve();
				return entity ? static_cast<int>(entity->health) : 0;
			},
			"getMaxHealth", [](const LuaEntityRef& ref) -> int {
				const Entity* entity = ref.resolve();
				return entity ? static_cast<int>(entity->max_health) : 0;
			},
			"setHealth", [](const LuaEntityRef& ref, int value) {
				if (Entity* entity = ref.resolve()) {
					entity->health = static_cast<uint32_t>(std::max(0, value));
				}
			},
			"addHealth", [](const LuaEntityRef& ref, int value) {
				if (Entity* entity = ref.resolve()) {
					if (entity->god) {
						return;
					}
					const int64_t next = static_cast<int64_t>(entity->health) + value;
					entity->health = static_cast<uint32_t>(std::clamp<int64_t>(next, 0, static_cast<int64_t>(entity->max_health)));
				}
			},
			"getLevel", [](const LuaEntityRef& ref) -> int {
				const Entity* entity = ref.resolve();
				return entity ? static_cast<int>(entity->level) : 0;
			},
			"setLevel", [](const LuaEntityRef& ref, int value) {
				if (Entity* entity = ref.resolve()) {
					entity->level = static_cast<uint16_t>(std::max(1, value));
				}
			},
			"getDirection", [](const LuaEntityRef& ref) -> std::string {
				const Entity* entity = ref.resolve();
				return entity ? directionName(entity->direction) : "south";
			},
			"isPlayer", [](const LuaEntityRef& ref) {
				const Entity* entity = ref.resolve();
				return entity && entity->isPlayer();
			},
			"isMonster", [](const LuaEntityRef& ref) {
				const Entity* entity = ref.resolve();
				return entity && entity->isMonster();
			},
			"isAlive", [](const LuaEntityRef& ref) {
				const Entity* entity = ref.resolve();
				return entity && entity->alive;
			},
			"say", [](const LuaEntityRef& ref, const std::string& text) {
				const Entity* entity = ref.resolve();
				if (ref.engine && entity) {
					ref.engine->log(entity->name + ": " + text);
					ref.engine->chat(entity->name, text, ScriptEngine::ChatKind::Say);
				}
			},
			"getStorageValue", [](const LuaEntityRef& ref, const std::string& key) -> int64_t {
				return ref.engine ? ref.engine->getStorage(ref.id, key) : 0;
			},
			"setStorageValue", [](const LuaEntityRef& ref, const std::string& key, int64_t value) {
				if (ref.engine) {
					ref.engine->setStorage(ref.id, key, value);
				}
			},
			"remove", [](const LuaEntityRef& ref) {
				if (Entity* entity = ref.resolve()) {
					entity->alive = false;
				}
			},
			sol::meta_function::to_string, [](const LuaEntityRef& ref) {
				const Entity* entity = ref.resolve();
				if (!entity) {
					return std::string("Creature(none)");
				}
				return entity->name + " #" + std::to_string(entity->id) + " @ " + std::to_string(entity->position.x) + ":" + std::to_string(entity->position.y) + ":" + std::to_string(entity->position.z);
			}
		);

		sol::table game = state.create_named_table("Game");

		game["createMonster"] = [this](const std::string& name, sol::variadic_args va) -> LuaEntityRef {
			if (!world) {
				return LuaEntityRef { this, INVALID_ENTITY };
			}

			// Position is optional: Game.createMonster("Rat") drops one on a free
			// tile next to the player, so scripts stay short while testing.
			Position position;
			bool has_position = false;
			for (auto value : va) {
				if (value.is<Position>()) {
					position = value.as<Position>();
					has_position = true;
					break;
				}
			}
			if (!has_position) {
				const Entity* player = world->get(world->findPlayer());
				const Position origin = player ? player->position : Position();
				const Direction facing = player ? player->direction : Direction::South;
				const Position in_front = step(origin, facing);
				position = world->isFree(in_front) ? in_front : world->findFreeNear(origin, 8);
			}

			const EntityId id = world->spawn(EntityKind::Monster, name, position);
			if (Entity* entity = world->get(id)) {
				entity->health = 100000;
				entity->max_health = 100000;
				entity->god = true;
				entity->look_type = 21;
				entity->step_interval_ms = 400;

				MonsterInfo info;
				if (monster_lookup && monster_lookup(name, info)) {
					entity->look_type = info.look_type;
					entity->look_head = info.look_head;
					entity->look_body = info.look_body;
					entity->look_legs = info.look_legs;
					entity->look_feet = info.look_feet;
					entity->look_addons = info.look_addons;
					if (info.is_npc) {
						entity->kind = EntityKind::Npc;
					}
				}
			}
			return LuaEntityRef { this, id };
		};

		game["getPlayers"] = [this]() {
			sol::table list = state.create_table();
			int index = 1;
			if (world) {
				for (const Entity& entity : world->entities()) {
					if (entity.alive && entity.isPlayer()) {
						list[index++] = LuaEntityRef { this, entity.id };
					}
				}
			}
			return list;
		};

		game["getSpectators"] = [this](const Position& center, sol::variadic_args) {
			sol::table list = state.create_table();
			int index = 1;
			if (world) {
				for (const Entity& entity : world->entities()) {
					if (entity.alive && std::abs(entity.position.x - center.x) <= 7 && std::abs(entity.position.y - center.y) <= 7) {
						list[index++] = LuaEntityRef { this, entity.id };
					}
				}
			}
			return list;
		};

		game["broadcastMessage"] = [this](const std::string& text, sol::variadic_args) {
			log("[broadcast] " + text);
			chat("", text, ChatKind::Broadcast);
		};

		game["createItem"] = [this](int item_id, int, const Position&) -> bool {
			log("[createItem] item " + std::to_string(item_id) + " (stub: runtime items not implemented yet)");
			return true;
		};

		game["getWorldTime"] = [this]() -> int64_t {
			return world ? static_cast<int64_t>(world->time()) : 0;
		};

		game["teleportPlayer"] = [this](sol::variadic_args va) -> bool {
			if (!world) {
				return false;
			}
			const EntityId player = world->findPlayer();
			Entity* entity = world->get(player);
			if (!entity) {
				return false;
			}
			for (auto value : va) {
				if (value.is<Position>()) {
					const Position target = value.as<Position>();
					entity->prev_position = target;
					entity->position = target;
					entity->step_start_ms = world->time();
					return true;
				}
			}
			return false;
		};

		sol::table server = state.create_named_table("__server");

		server["registerAction"] = [this](sol::table table) {
			ActionEntry entry;
			if (table["onUse"].valid()) {
				entry.on_use = table["onUse"];
			}
			const auto collectInts = [&table](const char* key, std::vector<int>& out) {
				sol::object value = table[key];
				if (!value.is<sol::table>()) {
					return;
				}
				for (const auto& item : value.as<sol::table>()) {
					if (item.second.is<int>()) {
						out.push_back(item.second.as<int>());
					}
				}
			};
			collectInts("itemIds", entry.item_ids);
			collectInts("actionIds", entry.action_ids);
			collectInts("uniqueIds", entry.unique_ids);
			actions.push_back(std::move(entry));
		};

		server["registerMoveEvent"] = [this](sol::table table) {
			MoveEventEntry entry;
			const std::string type = table.get_or(std::string("eventType"), std::string("stepin"));
			entry.step_out = (type == "stepout" || type == "stepout");
			const char* callback_key = entry.step_out ? "onStepOut" : "onStepIn";
			if (table[callback_key].valid()) {
				entry.callback = table[callback_key];
			}
			sol::object ids = table["itemIds"];
			if (ids.is<sol::table>()) {
				for (const auto& item : ids.as<sol::table>()) {
					if (item.second.is<int>()) {
						entry.item_ids.push_back(item.second.as<int>());
					}
				}
			}
			sol::object positions = table["positions"];
			if (positions.is<sol::table>()) {
				for (const auto& item : positions.as<sol::table>()) {
					if (item.second.is<Position>()) {
						entry.positions.push_back(item.second.as<Position>());
					}
				}
			}
			move_events.push_back(std::move(entry));
		};

		server["registerTalkAction"] = [this](sol::table table) {
			TalkEventEntry entry;
			sol::object words = table["words"];
			if (words.is<sol::table>()) {
				for (const auto& item : words.as<sol::table>()) {
					if (item.second.is<std::string>()) {
						entry.words.push_back(item.second.as<std::string>());
					}
				}
			}
			sol::object case_insensitive = table["caseInsensitive"];
			if (case_insensitive.is<bool>()) {
				entry.case_insensitive = case_insensitive.as<bool>();
			}
			if (table["onSay"].valid()) {
				entry.callback = table["onSay"];
			}
			talk_events.push_back(std::move(entry));
		};

		server["registerGlobalEvent"] = [this](sol::table table) {
			GlobalEventEntry entry;
			entry.type = table.get_or(std::string("eventType"), std::string("startup"));
			entry.interval_ms = table.get_or(std::string("intervalMs"), 0);
			const char* callback_key = "onStartup";
			if (entry.type == "interval") {
				callback_key = "onThink";
			} else if (entry.type == "shutdown") {
				callback_key = "onShutdown";
			}
			if (table[callback_key].valid()) {
				entry.callback = table[callback_key];
			}
			global_events.push_back(std::move(entry));
		};
	}

	bool ScriptEngine::runChunk(const std::string& code, const std::string& chunk_name) {
		sol::load_result loaded = state.load(code, chunk_name, sol::load_mode::text);
		if (!loaded.valid()) {
			sol::error error = loaded;
			last_error = error.what();
			log(last_error, true);
			return false;
		}

		sol::protected_function chunk = loaded;
		sol::protected_function_result result = chunk();
		if (!result.valid()) {
			sol::error error = result;
			last_error = error.what();
			log(last_error, true);
			return false;
		}
		return true;
	}

	bool ScriptEngine::executeString(const std::string& code, const std::string& chunk_name) {
		if (!initialized) {
			last_error = "Script engine not initialized";
			return false;
		}
		return runChunk(code, chunk_name);
	}

	bool ScriptEngine::executeConsoleLine(const std::string& line) {
		if (!initialized) {
			last_error = "Script engine not initialized";
			return false;
		}

		// Try to evaluate the line as an expression so `Game.getWorldTime()` (and
		// any function call) prints its value like a REPL. If it is not a valid
		// expression, fall back to running it as statements.
		const std::string expression = "return " + line;
		sol::load_result loaded = state.load(expression, "=console");
		if (!loaded.valid()) {
			return runChunk(line, "=console");
		}

		sol::protected_function chunk = loaded;
		sol::protected_function_result result = chunk();
		if (!result.valid()) {
			sol::error error = result;
			last_error = error.what();
			log(last_error, true);
			return false;
		}

		if (result.return_count() > 0) {
			try {
				sol::object value = result.get<sol::object>();
				if (value.get_type() != sol::type::nil) {
					sol::state_view view(state.lua_state());
					log(view["tostring"](value).get<std::string>(), false);
				}
			} catch (const sol::error& error) {
				last_error = error.what();
			}
		}
		return true;
	}

	bool ScriptEngine::executeFile(const std::string& path) {
		if (!initialized) {
			last_error = "Script engine not initialized";
			return false;
		}
		std::string source;
		if (!readTextFile(path, source)) {
			last_error = "Failed to read script: " + path;
			log(last_error, true);
			return false;
		}
		return runChunk(source, path);
	}

	int ScriptEngine::loadDirectory(const std::string& directory) {
		if (!initialized) {
			last_error = "Script engine not initialized";
			return -1;
		}

		std::error_code error;
		if (!std::filesystem::is_directory(directory, error)) {
			last_error = "Script directory not found: " + directory;
			return -1;
		}

		script_directory = directory;

		std::vector<std::string> files;
		for (const auto& entry : std::filesystem::recursive_directory_iterator(directory, error)) {
			if (!entry.is_regular_file()) {
				continue;
			}
			if (entry.path().extension() == ".lua") {
				files.push_back(entry.path().string());
			}
		}
		std::sort(files.begin(), files.end());

		int executed = 0;
		for (const std::string& file : files) {
			if (executeFile(file)) {
				++executed;
				log("Loaded script: " + std::filesystem::path(file).filename().string(), false);
			}
		}
		if (files.empty()) {
			log("No server scripts found in " + directory, false);
		}
		return executed;
	}

	bool ScriptEngine::reloadScripts() {
		if (script_directory.empty()) {
			last_error = "No script directory has been loaded yet";
			return false;
		}
		const std::string directory = script_directory;
		shutdown();
		if (!initialize()) {
			return false;
		}
		return loadDirectory(directory) >= 0;
	}

	bool ScriptEngine::dispatchUse(EntityId player, int item_id, const Position& from, int target_item_id, const Position& to) {
		if (!initialized) {
			return false;
		}
		bool consumed = false;
		for (ActionEntry& action : actions) {
			const bool matches = std::find(action.item_ids.begin(), action.item_ids.end(), item_id) != action.item_ids.end();
			if (!matches || !action.on_use.valid()) {
				continue;
			}
			sol::protected_function_result result = action.on_use(LuaEntityRef { this, player }, item_id, from, target_item_id, to);
			if (!result.valid()) {
				sol::error error = result;
				log("onUse error: " + std::string(error.what()), true);
				continue;
			}
			consumed = resultConsumed(result) || consumed;
		}
		return consumed;
	}

	bool ScriptEngine::dispatchStepIn(EntityId creature, const Position& position, int item_id) {
		return dispatchMove(creature, position, item_id, false);
	}

	bool ScriptEngine::dispatchStepOut(EntityId creature, const Position& position, int item_id) {
		return dispatchMove(creature, position, item_id, true);
	}

	bool ScriptEngine::dispatchMove(EntityId creature, const Position& position, int item_id, bool step_out) {
		if (!initialized) {
			return false;
		}
		bool consumed = false;
		for (MoveEventEntry& entry : move_events) {
			if (entry.step_out != step_out || !entry.callback.valid()) {
				continue;
			}
			const bool by_item = std::find(entry.item_ids.begin(), entry.item_ids.end(), item_id) != entry.item_ids.end();
			const bool by_position = std::find_if(entry.positions.begin(), entry.positions.end(), [&position](const Position& candidate) {
				return candidate.x == position.x && candidate.y == position.y && candidate.z == position.z;
			}) != entry.positions.end();
			if (!by_item && !by_position) {
				continue;
			}
			sol::protected_function_result result = entry.callback(LuaEntityRef { this, creature }, item_id, position);
			if (!result.valid()) {
				sol::error error = result;
				log("move event error: " + std::string(error.what()), true);
				continue;
			}
			consumed = resultConsumed(result) || consumed;
		}
		return consumed;
	}

	bool ScriptEngine::dispatchSay(EntityId player, const std::string& words) {
		if (!initialized) {
			return false;
		}
		bool consumed = false;
		for (TalkEventEntry& entry : talk_events) {
			if (!entry.callback.valid()) {
				continue;
			}
			for (const std::string& word : entry.words) {
				if (word.empty() || words.size() < word.size()) {
					continue;
				}
				std::string prefix = words.substr(0, word.size());
				if (entry.case_insensitive) {
					std::transform(prefix.begin(), prefix.end(), prefix.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
					std::string lowered = word;
					std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
					if (prefix != lowered) {
						continue;
					}
				} else if (prefix != word) {
					continue;
				}

				std::string param = words.size() > word.size() ? words.substr(word.size()) : std::string();
				const std::size_t first = param.find_first_not_of(' ');
				param = first == std::string::npos ? std::string() : param.substr(first);

				sol::protected_function_result result = entry.callback(LuaEntityRef { this, player }, words, param);
				if (!result.valid()) {
					sol::error error = result;
					log("talk action error: " + std::string(error.what()), true);
					continue;
				}
				consumed = resultConsumed(result) || consumed;
				break;
			}
		}
		return consumed;
	}

	void ScriptEngine::dispatchStartup() {
		if (!initialized) {
			return;
		}
		for (GlobalEventEntry& entry : global_events) {
			if (entry.type != "startup" || !entry.callback.valid()) {
				continue;
			}
			sol::protected_function_result result = entry.callback();
			if (!result.valid()) {
				sol::error error = result;
				log("global startup error: " + std::string(error.what()), true);
			}
		}
	}

	void ScriptEngine::dispatchShutdown() {
		if (!initialized) {
			return;
		}
		for (GlobalEventEntry& entry : global_events) {
			if (entry.type != "shutdown" || !entry.callback.valid()) {
				continue;
			}
			sol::protected_function_result result = entry.callback();
			if (!result.valid()) {
				sol::error error = result;
				log("global shutdown error: " + std::string(error.what()), true);
			}
		}
	}

	void ScriptEngine::tick(uint64_t now_ms) {
		if (!initialized) {
			return;
		}
		for (GlobalEventEntry& entry : global_events) {
			if (entry.type != "interval" || entry.interval_ms <= 0 || !entry.callback.valid()) {
				continue;
			}
			if (entry.next_fire_ms == 0) {
				entry.next_fire_ms = now_ms + static_cast<uint64_t>(entry.interval_ms);
				continue;
			}
			if (now_ms < entry.next_fire_ms) {
				continue;
			}
			entry.next_fire_ms = now_ms + static_cast<uint64_t>(entry.interval_ms);
			sol::protected_function_result result = entry.callback();
			if (!result.valid()) {
				sol::error error = result;
				log("global interval error: " + std::string(error.what()), true);
			}
		}
	}

} // namespace Server
