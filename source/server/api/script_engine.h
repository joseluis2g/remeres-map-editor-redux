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

#ifndef RME_SERVER_API_SCRIPT_ENGINE_H_
#define RME_SERVER_API_SCRIPT_ENGINE_H_

#include "server/world/world.h"
#include "lua/lua_sol_config.h"

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Server {

	class ScriptEngine;

	// ---------------------------------------------------------------------
	// Registries populated from Lua through the revscriptsys-style helpers
	// (Action(), MoveEvent(), TalkAction(), GlobalEvent()). They only hold
	// references into the engine's Lua state and are cleared on reload.
	// ---------------------------------------------------------------------
	struct ActionEntry {
		std::vector<int> item_ids;
		std::vector<int> action_ids;
		std::vector<int> unique_ids;
		sol::function on_use;
	};

	struct MoveEventEntry {
		bool step_out = false;
		std::vector<int> item_ids;
		std::vector<Position> positions;
		sol::function callback;
	};

	struct TalkEventEntry {
		std::vector<std::string> words;
		bool case_insensitive = true;
		sol::function callback;
	};

	struct GlobalEventEntry {
		std::string type; // "startup" | "shutdown" | "interval"
		int interval_ms = 0;
		uint64_t next_fire_ms = 0;
		sol::function callback;
	};

	// A handle to a world entity exposed to Lua as the `Creature` usertype.
	struct LuaEntityRef {
		ScriptEngine* engine = nullptr;
		EntityId id = INVALID_ENTITY;

		Entity* resolve() const;
	};

	// Optional hook so the app can resolve monster names to outfits from the
	// editor's creature registry, keeping this engine headless-friendly.
	struct MonsterInfo {
		uint16_t look_type = 0;
		uint8_t look_head = 0;
		uint8_t look_body = 0;
		uint8_t look_legs = 0;
		uint8_t look_feet = 0;
		uint16_t look_addons = 0;
		uint32_t health = 100;
		bool is_npc = false;
	};
	using MonsterLookup = std::function<bool(const std::string& name, MonsterInfo& out)>;

	// Headless Canary-flavoured scripting engine. It owns its own Lua state and
	// never shares the editor's Lua API, so server scripts cannot reach `app`,
	// Dialog, HTTP, the map editor, etc.
	class ScriptEngine {
	public:
		using OutputCallback = std::function<void(const std::string& message, bool is_error)>;

		ScriptEngine();
		~ScriptEngine();
		ScriptEngine(const ScriptEngine&) = delete;
		ScriptEngine& operator=(const ScriptEngine&) = delete;

		void setWorld(World* world) {
			this->world = world;
		}
		World* getWorld() const {
			return world;
		}
		void setMonsterLookup(MonsterLookup lookup) {
			monster_lookup = std::move(lookup);
		}

		void setOutputCallback(OutputCallback callback) {
			output_callback = std::move(callback);
		}
		void log(const std::string& message, bool is_error = false);

		// Game chat channel (creature say, broadcasts), separate from the log
		// so the preview can render a Tibia-style chat view.
		enum class ChatKind {
			Say,
			Broadcast,
		};
		using ChatCallback = std::function<void(const std::string& speaker, const std::string& text, ChatKind kind)>;
		void setChatCallback(ChatCallback callback) {
			chat_callback = std::move(callback);
		}
		void chat(const std::string& speaker, const std::string& text, ChatKind kind = ChatKind::Say);

		bool initialize();
		void shutdown();
		bool isInitialized() const {
			return initialized;
		}

		// Executes every *.lua file under `directory` (recursively, sorted by
		// path) and remembers it for reloadScripts(). Returns files executed.
		int loadDirectory(const std::string& directory);
		bool reloadScripts();
		bool executeFile(const std::string& path);
		bool executeString(const std::string& code, const std::string& chunk_name = "chunk");
		// REPL-style evaluation for the preview console: evaluates the line as an
		// expression and prints its result when possible, otherwise runs it as
		// statements. Returns false on error.
		bool executeConsoleLine(const std::string& line);

		const std::string& getLastError() const {
			return last_error;
		}
		const std::string& getLastDirectory() const {
			return script_directory;
		}

		// Event dispatch. The boolean results report whether a handler consumed
		// the event (which the caller may use to stop default behaviour).
		bool dispatchUse(EntityId player, int item_id, const Position& from, int target_item_id, const Position& to);
		bool dispatchStepIn(EntityId creature, const Position& position, int item_id);
		bool dispatchStepOut(EntityId creature, const Position& position, int item_id);
		bool dispatchSay(EntityId player, const std::string& words);
		void dispatchStartup();
		void dispatchShutdown();
		void tick(uint64_t now_ms);

		// Storage (per-entity key/value), exposed to Lua storage helpers.
		int64_t getStorage(EntityId entity, const std::string& key) const;
		void setStorage(EntityId entity, const std::string& key, int64_t value);

		// Populated by the Lua registration helpers.
		std::vector<ActionEntry> actions;
		std::vector<MoveEventEntry> move_events;
		std::vector<TalkEventEntry> talk_events;
		std::vector<GlobalEventEntry> global_events;

		void clearRegistries();

	private:
		bool runChunk(const std::string& code, const std::string& chunk_name);
		bool dispatchMove(EntityId creature, const Position& position, int item_id, bool step_out);
		void registerBindings();
		void clearStateRefs();

		sol::state state;
		World* world = nullptr;
		OutputCallback output_callback;
		ChatCallback chat_callback;
		MonsterLookup monster_lookup;
		bool initialized = false;
		std::string last_error;
		std::string script_directory;
		std::unordered_map<EntityId, std::unordered_map<std::string, int64_t>> storage;
	};

} // namespace Server

#endif // RME_SERVER_API_SCRIPT_ENGINE_H_
