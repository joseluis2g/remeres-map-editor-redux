// Replays Crystal Server's OTBM loader (src/io/iomap.cpp, src/io/filestream.cpp and
// BasicItem::unserializeItemNode in src/map/mapcache.cpp) against a map file, so a map saved
// by the editor can be checked without booting the server. The cursor logic is ported as-is,
// quirks included: getString copies its body without unescaping, back() rewinds one byte.
//
// Build (MSVC, from repo root):
//   cl /std:c++latest /EHsc /O2 /I <zlib>/include tests/crystal_map_check.cpp <zlib>/lib/zs.lib
// Usage: crystal_map_check <map.otbm>
// Prints "OK" plus a summary (last line is JSON for tools/crystal_map_check.py), or "FAIL: <server error>".
#include <zlib.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

	constexpr uint8_t NODE_ESCAPE = 0xFD;
	constexpr uint8_t NODE_START = 0xFE;
	constexpr uint8_t NODE_END = 0xFF;

	enum : uint8_t {
		OTBM_ATTR_DESCRIPTION = 1,
		OTBM_ATTR_TILE_FLAGS = 3,
		OTBM_ATTR_ACTION_ID = 4,
		OTBM_ATTR_UNIQUE_ID = 5,
		OTBM_ATTR_TEXT = 6,
		OTBM_ATTR_DESC = 7,
		OTBM_ATTR_TELE_DEST = 8,
		OTBM_ATTR_ITEM = 9,
		OTBM_ATTR_DEPOT_ID = 10,
		OTBM_ATTR_EXT_SPAWN_MONSTER_FILE = 11,
		OTBM_ATTR_EXT_HOUSE_FILE = 13,
		OTBM_ATTR_HOUSEDOORID = 14,
		OTBM_ATTR_COUNT = 15,
		OTBM_ATTR_CHARGES = 22,
		OTBM_ATTR_EXT_SPAWN_NPC_FILE = 23,
		OTBM_ATTR_EXT_ZONE_FILE = 24,
	};

	enum : uint8_t {
		OTBM_MAP_DATA = 2,
		OTBM_TILE_AREA = 4,
		OTBM_TILE = 5,
		OTBM_ITEM = 6,
		OTBM_TOWNS = 12,
		OTBM_TOWN = 13,
		OTBM_HOUSETILE = 14,
		OTBM_WAYPOINTS = 15,
		OTBM_WAYPOINT = 16,
		OTBM_TILE_ZONE = 19,
	};

	struct LoadError : std::runtime_error {
		using std::runtime_error::runtime_error;
	};

	// Port of FileStream; read failures are logged by the server and return zero, so they are counted here.
	class FileStream {
	public:
		FileStream(const uint8_t* begin, const uint8_t* end) :
			data(begin), size(static_cast<size_t>(end - begin)) { }

		size_t readFailures = 0;
		size_t stringFailures = 0;
		size_t escapedStrings = 0;

		uint8_t getU8() {
			if (pos + 1 > size) {
				++readFailures;
				return 0;
			}
			if (nodes > 0 && data[pos] == NODE_ESCAPE) {
				++pos;
			}
			return data[pos++];
		}

		template <typename T>
		T get() {
			if (pos + sizeof(T) > size) {
				++readFailures;
				return 0;
			}
			std::array<uint8_t, sizeof(T)> bytes {};
			for (auto& b : bytes) {
				if (nodes > 0 && data[pos] == NODE_ESCAPE) {
					++pos;
				}
				b = data[pos++];
			}
			T value;
			std::memcpy(&value, bytes.data(), sizeof(T));
			return value;
		}

		uint16_t getU16() {
			return get<uint16_t>();
		}
		uint32_t getU32() {
			return get<uint32_t>();
		}

		std::string getString() {
			std::string str;
			if (const uint16_t len = getU16(); len > 0 && len < 8192) {
				if (pos + len > size) {
					++stringFailures;
					return {};
				}
				str.assign(reinterpret_cast<const char*>(data + pos), len);
				if (str.find_first_of("\xFD\xFE\xFF") != std::string::npos) {
					++escapedStrings;
				}
				pos += len;
			} else if (len != 0) {
				++stringFailures;
			}
			return str;
		}

		void skip(size_t len) {
			if (pos + len <= size) {
				pos += len;
			}
		}
		void back() {
			--pos;
		}

		bool isProp(uint8_t prop) {
			if (getU8() == prop) {
				return true;
			}
			back();
			return false;
		}

		bool startNode(uint8_t type = 0) {
			if (getU8() == NODE_START) {
				if (type == 0 || getU8() == type) {
					++nodes;
					return true;
				}
				back();
			}
			back();
			return false;
		}

		bool endNode() {
			if (getU8() == NODE_END) {
				--nodes;
				return true;
			}
			back();
			return false;
		}

	private:
		const uint8_t* data;
		size_t size;
		size_t pos = 0;
		int nodes = 0;
	};

	struct Summary {
		uint32_t version = 0, width = 0, height = 0, itemsMajor = 0, itemsMinor = 0;
		std::map<uint8_t, std::string> files;
		size_t descriptions = 0, tileAreas = 0, tiles = 0, emptyTiles = 0, houseTiles = 0, items = 0, containerItems = 0;
		size_t actionIds = 0, uniqueIds = 0, texts = 0, zoneRefs = 0, towns = 0, waypoints = 0;
		std::set<uint32_t> houseIds;
		std::set<uint16_t> zoneIds;
	};

	// The server stops reading attributes at an unknown id and later fails with "Could not end node.";
	// remembering the id makes that failure actionable.
	int lastUnknownItemAttr = -1;

	std::string endNodeError(int x, int y, int z) {
		std::string message = std::format("[x:{}, y:{}, z:{}] Could not end node.", x, y, z);
		if (lastUnknownItemAttr >= 0) {
			message += std::format(" (unsupported item attribute {})", lastUnknownItemAttr);
		}
		return message;
	}

	void parseItemNode(FileStream& s, Summary& sum, int x, int y, int z) {
		if (s.isProp(NODE_END)) {
			s.back();
			return;
		}
		bool end = false;
		while (!end) {
			const uint8_t attr = s.getU8();
			switch (attr) {
				case OTBM_ATTR_DEPOT_ID: s.getU16(); break;
				case OTBM_ATTR_HOUSEDOORID: s.getU8(); break;
				case OTBM_ATTR_TELE_DEST:
					s.getU16();
					s.getU16();
					s.getU8();
					break;
				case OTBM_ATTR_COUNT: s.getU8(); break;
				case OTBM_ATTR_CHARGES: s.getU16(); break;
				case OTBM_ATTR_ACTION_ID: sum.actionIds += s.getU16() > 0; break;
				case OTBM_ATTR_UNIQUE_ID: sum.uniqueIds += s.getU16() > 0; break;
				case OTBM_ATTR_TEXT: sum.texts += !s.getString().empty(); break;
				case OTBM_ATTR_DESC: s.getString(); break;
				default:
					if (attr != NODE_START && attr != NODE_END) {
						lastUnknownItemAttr = attr;
					}
					s.back();
					end = true;
					break;
			}
		}
		while (s.startNode()) {
			if (s.getU8() != OTBM_ITEM) {
				throw LoadError(std::format("[x:{}, y:{}, z:{}] Could not read item node.", x, y, z));
			}
			s.getU16();
			++sum.containerItems;
			parseItemNode(s, sum, x, y, z);
			if (!s.endNode()) {
				throw LoadError(endNodeError(x, y, z));
			}
		}
	}

	void parseTileAreas(FileStream& s, Summary& sum) {
		while (s.startNode(OTBM_TILE_AREA)) {
			++sum.tileAreas;
			const uint16_t baseX = s.getU16();
			const uint16_t baseY = s.getU16();
			const uint8_t baseZ = s.getU8();

			while (s.startNode()) {
				const uint8_t tileType = s.getU8();
				if (tileType != OTBM_HOUSETILE && tileType != OTBM_TILE) {
					throw LoadError("Could not read tile type node.");
				}
				const int x = baseX + s.getU8();
				const int y = baseY + s.getU8();
				const int z = baseZ;
				// A plain tile without flags, items or zones does nothing on the server, and editors drop it on save
				bool empty = tileType == OTBM_TILE;

				if (tileType == OTBM_HOUSETILE) {
					++sum.houseTiles;
					sum.houseIds.insert(s.getU32());
				}
				if (s.isProp(OTBM_ATTR_TILE_FLAGS) && s.getU32() != 0) {
					empty = false;
				}
				if (s.isProp(OTBM_ATTR_ITEM)) {
					s.getU16();
					++sum.items;
					empty = false;
				}

				while (s.startNode()) {
					empty = false;
					switch (s.getU8()) {
						case OTBM_ITEM:
							s.getU16();
							++sum.items;
							parseItemNode(s, sum, x, y, z);
							break;
						case OTBM_TILE_ZONE: {
							const uint16_t count = s.getU16();
							for (uint16_t i = 0; i < count; ++i) {
								const uint16_t zoneId = s.getU16();
								if (!zoneId) {
									throw LoadError(std::format("[x:{}, y:{}, z:{}] Invalid zone id.", x, y, z));
								}
								sum.zoneIds.insert(zoneId);
								++sum.zoneRefs;
							}
						} break;
						default:
							throw LoadError(std::format("[x:{}, y:{}, z:{}] Could not read item/zone node.", x, y, z));
					}
					if (!s.endNode()) {
						throw LoadError(endNodeError(x, y, z));
					}
				}
				if (!s.endNode()) {
					throw LoadError(endNodeError(x, y, z));
				}
				++(empty ? sum.emptyTiles : sum.tiles);
			}
			if (!s.endNode()) {
				throw LoadError("Could not end node.");
			}
		}
	}

	std::vector<uint8_t> readMapFile(const char* path) {
		std::ifstream in(path, std::ios::binary);
		if (!in) {
			throw LoadError(std::format("Could not open {}", path));
		}
		std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		if (bytes.size() >= 2 && bytes[0] == 0x1F && bytes[1] == 0x8B) {
			gzFile gz = gzopen(path, "rb");
			if (!gz) {
				throw LoadError("Could not decompress compressed map file.");
			}
			std::vector<uint8_t> out;
			std::array<uint8_t, 64 * 1024> chunk {};
			int n = 0;
			while ((n = gzread(gz, chunk.data(), static_cast<unsigned>(chunk.size()))) > 0) {
				out.insert(out.end(), chunk.begin(), chunk.begin() + n);
			}
			if (n < 0 || gzclose(gz) != Z_OK) {
				throw LoadError("Could not decompress compressed map file.");
			}
			const bool magic = out.size() >= 5 && (std::memcmp(out.data(), "OTBM", 4) == 0 || (out[0] == 0 && out[1] == 0 && out[2] == 0 && out[3] == 0));
			if (!magic) {
				throw LoadError("Decompressed map file does not contain a valid map header.");
			}
			return out;
		}
		if (bytes.size() < 4) {
			throw LoadError("Could not read map node.");
		}
		return bytes;
	}

	Summary loadMap(const std::vector<uint8_t>& bytes) {
		FileStream s(bytes.data() + 4, bytes.data() + bytes.size());
		Summary sum;
		if (!s.startNode()) {
			throw LoadError("Could not read map node.");
		}
		s.skip(1);
		sum.version = s.getU32();
		sum.width = s.getU16();
		sum.height = s.getU16();
		sum.itemsMajor = s.getU32();
		sum.itemsMinor = s.getU32();
		if (sum.version > 5) {
			throw LoadError("This map need to be upgraded by using the latest map editor version to be able to load correctly.");
		}

		if (s.startNode(OTBM_MAP_DATA)) {
			bool end = false;
			while (!end) {
				const uint8_t attr = s.getU8();
				switch (attr) {
					case OTBM_ATTR_DESCRIPTION:
						s.getString();
						++sum.descriptions;
						break;
					case OTBM_ATTR_EXT_SPAWN_MONSTER_FILE:
					case OTBM_ATTR_EXT_SPAWN_NPC_FILE:
					case OTBM_ATTR_EXT_HOUSE_FILE:
					case OTBM_ATTR_EXT_ZONE_FILE:
						sum.files[attr] = s.getString();
						break;
					default:
						s.back();
						end = true;
						break;
				}
			}
			parseTileAreas(s, sum);
			s.endNode();
		}

		if (!s.startNode(OTBM_TOWNS)) {
			throw LoadError("Could not read towns node.");
		}
		while (s.startNode(OTBM_TOWN)) {
			s.getU32();
			s.getString();
			s.getU16();
			s.getU16();
			s.getU8();
			++sum.towns;
			if (!s.endNode()) {
				throw LoadError("Could not end node.");
			}
		}
		if (!s.endNode()) {
			throw LoadError("Could not end node.");
		}

		if (!s.startNode(OTBM_WAYPOINTS)) {
			throw LoadError("Could not read waypoints node.");
		}
		while (s.startNode(OTBM_WAYPOINT)) {
			s.getString();
			s.getU16();
			s.getU16();
			s.getU8();
			++sum.waypoints;
			if (!s.endNode()) {
				throw LoadError("Could not end node.");
			}
		}
		if (!s.endNode()) {
			throw LoadError("Could not end node.");
		}

		if (s.readFailures || s.stringFailures) {
			throw LoadError(std::format("{} read failure(s) and {} string failure(s) logged by FileStream", s.readFailures, s.stringFailures));
		}
		if (s.escapedStrings) {
			throw LoadError(std::format("{} string(s) contain 0xFD-0xFF bytes, which the server reads without unescaping", s.escapedStrings));
		}
		return sum;
	}

	std::string jsonEscape(const std::string& in) {
		std::string out;
		for (const char c : in) {
			if (c == '"' || c == '\\') {
				out += '\\';
			}
			out += c;
		}
		return out;
	}

	template <typename Set>
	std::string jsonList(const Set& values) {
		std::string out = "[";
		for (const auto v : values) {
			out += (out.size() > 1 ? "," : "") + std::to_string(v);
		}
		return out + "]";
	}

}

int main(int argc, char** argv) {
	if (argc != 2) {
		std::cerr << "usage: crystal_map_check <map.otbm>\n";
		return 2;
	}
	try {
		const auto sum = loadMap(readMapFile(argv[1]));
		const auto file = [&](uint8_t attr) {
			const auto it = sum.files.find(attr);
			return it == sum.files.end() ? std::string("null") : "\"" + jsonEscape(it->second) + "\"";
		};
		std::cout << std::format("OK version={} size={}x{} items_version={}.{} descriptions={}\n", sum.version, sum.width, sum.height, sum.itemsMajor, sum.itemsMinor, sum.descriptions);
		std::cout << std::format("tile_areas={} tiles={} empty_tiles={} house_tiles={} houses={} items={} (in containers {})\n", sum.tileAreas, sum.tiles, sum.emptyTiles, sum.houseTiles, sum.houseIds.size(), sum.items, sum.containerItems);
		std::cout << std::format("action_ids={} unique_ids={} texts={} zone_refs={} zones={} towns={} waypoints={}\n", sum.actionIds, sum.uniqueIds, sum.texts, sum.zoneRefs, sum.zoneIds.size(), sum.towns, sum.waypoints);
		std::cout << std::format(R"({{"monster_file":{},"npc_file":{},"house_file":{},"zone_file":{},"house_ids":{},"zone_ids":{}}})", file(OTBM_ATTR_EXT_SPAWN_MONSTER_FILE), file(OTBM_ATTR_EXT_SPAWN_NPC_FILE), file(OTBM_ATTR_EXT_HOUSE_FILE), file(OTBM_ATTR_EXT_ZONE_FILE), jsonList(sum.houseIds), jsonList(sum.zoneIds)) << "\n";
		return 0;
	} catch (const LoadError& e) {
		std::cout << "FAIL: " << e.what() << "\n";
		return 1;
	}
}
