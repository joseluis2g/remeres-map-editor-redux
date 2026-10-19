// Round-trip determinism and failure-path tests for the map save pipeline.
//
// This test links the editor's object library, so it runs the real OTBM and
// auxiliary-XML writers instead of a reimplementation:
//
//   1. build a small map in memory and save it (generation A),
//   2. load generation A through IOMapOTBM and save it again (generation B),
//   3. assert the sidecar XML bytes are identical (SHA256) and that the
//      tile/spawn/house/zone/waypoint counts survived the round trip,
//   4. make the canonical OTBM (and later a sidecar) read-only, attempt a
//      save and assert the previous generation is still byte-identical.
//
// Everything is written under one directory inside the system temp directory;
// the test never touches the user's map files. There is no test framework:
// like the other files in tests/, it is a standalone executable.

#ifdef NDEBUG
#undef NDEBUG
#endif

#include "app/main.h"

#include "app/settings.h"
#include "game/creature.h"
#include "game/creatures.h"
#include "game/house.h"
#include "game/spawn.h"
#include "game/waypoints.h"
#include "io/iomap_otbm.h"
#include "map/map.h"
#include "map/tile.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <span>
#include <sstream>
#include <string>
#include <string_view>

namespace {

	namespace fs = std::filesystem;

	// Minimal SHA-256 (FIPS 180-4), used to compare whole sidecar files without
	// keeping large buffers in memory.
	class Sha256 {
	public:
		void update(std::span<const uint8_t> data) {
			total_bytes_ += data.size();
			for (const uint8_t byte : data) {
				buffer_[buffer_length_++] = byte;
				if (buffer_length_ == 64) {
					transform(buffer_.data());
					buffer_length_ = 0;
				}
			}
		}

		std::string hex_digest() {
			const uint64_t bit_length = total_bytes_ * 8;
			const uint8_t pad = 0x80;
			update(std::span<const uint8_t>(&pad, 1));
			const uint8_t zero = 0;
			while (buffer_length_ != 56) {
				update(std::span<const uint8_t>(&zero, 1));
			}
			std::array<uint8_t, 8> length_bytes {};
			for (int i = 0; i < 8; ++i) {
				length_bytes[7 - i] = static_cast<uint8_t>((bit_length >> (i * 8)) & 0xFF);
			}
			update(length_bytes);

			std::ostringstream out;
			out << std::hex << std::setfill('0');
			for (const uint32_t word : state_) {
				out << std::setw(8) << word;
			}
			return out.str();
		}

	private:
		static constexpr std::array<uint32_t, 64> kRoundConstants = {
			0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
			0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
			0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
			0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
			0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
			0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
			0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
			0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
		};

		static uint32_t rotate_right(uint32_t value, int bits) {
			return (value >> bits) | (value << (32 - bits));
		}

		void transform(const uint8_t* block) {
			std::array<uint32_t, 64> words {};
			for (int i = 0; i < 16; ++i) {
				words[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
					(static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
					(static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
					static_cast<uint32_t>(block[i * 4 + 3]);
			}
			for (int i = 16; i < 64; ++i) {
				const uint32_t s0 = rotate_right(words[i - 15], 7) ^ rotate_right(words[i - 15], 18) ^ (words[i - 15] >> 3);
				const uint32_t s1 = rotate_right(words[i - 2], 17) ^ rotate_right(words[i - 2], 19) ^ (words[i - 2] >> 10);
				words[i] = words[i - 16] + s0 + words[i - 7] + s1;
			}

			uint32_t a = state_[0];
			uint32_t b = state_[1];
			uint32_t c = state_[2];
			uint32_t d = state_[3];
			uint32_t e = state_[4];
			uint32_t f = state_[5];
			uint32_t g = state_[6];
			uint32_t h = state_[7];

			for (int i = 0; i < 64; ++i) {
				const uint32_t s1 = rotate_right(e, 6) ^ rotate_right(e, 11) ^ rotate_right(e, 25);
				const uint32_t choice = (e & f) ^ (~e & g);
				const uint32_t temp1 = h + s1 + choice + kRoundConstants[i] + words[i];
				const uint32_t s0 = rotate_right(a, 2) ^ rotate_right(a, 13) ^ rotate_right(a, 22);
				const uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
				const uint32_t temp2 = s0 + majority;

				h = g;
				g = f;
				f = e;
				e = d + temp1;
				d = c;
				c = b;
				b = a;
				a = temp1 + temp2;
			}

			state_[0] += a;
			state_[1] += b;
			state_[2] += c;
			state_[3] += d;
			state_[4] += e;
			state_[5] += f;
			state_[6] += g;
			state_[7] += h;
		}

		std::array<uint32_t, 8> state_ = {
			0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
			0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
		};
		std::array<uint8_t, 64> buffer_ {};
		size_t buffer_length_ = 0;
		uint64_t total_bytes_ = 0;
	};

	std::string sha256_file(const fs::path& path) {
		std::ifstream in(path, std::ios::binary);
		if (!in) {
			throw std::runtime_error("cannot read " + path.string());
		}

		Sha256 digest;
		std::array<uint8_t, 64 * 1024> chunk {};
		while (in) {
			in.read(reinterpret_cast<char*>(chunk.data()), static_cast<std::streamsize>(chunk.size()));
			const auto read = static_cast<size_t>(in.gcount());
			if (read > 0) {
				digest.update(std::span<const uint8_t>(chunk.data(), read));
			}
		}
		return digest.hex_digest();
	}

	struct Counts {
		uint64_t tiles = 0;
		size_t spawns = 0;
		size_t houses = 0;
		size_t zones = 0;
		size_t waypoints = 0;
	};

	Counts counts_of(const Map& map) {
		return Counts {
			.tiles = map.getTileCount(),
			.spawns = map.spawns.size(),
			.houses = map.houses.count(),
			.zones = map.zones.size(),
			.waypoints = map.waypoints.size(),
		};
	}

	void print_counts(std::string_view label, const Counts& counts) {
		std::cout << "  " << label << ": tiles=" << counts.tiles
				  << " spawns=" << counts.spawns
				  << " houses=" << counts.houses
				  << " zones=" << counts.zones
				  << " waypoints=" << counts.waypoints << "\n";
	}

	// Sets up a small OTBM 5 map whose state is fully representable by the
	// sidecars: one monster spawn, one NPC spawn, one house tile with a zone,
	// one house exit and one waypoint. No items are needed, so the fixture
	// stays tiny (five tiles total).
	void build_fixture(Map& map) {
		map.convert(MapVersion(MAP_OTBM_5, OTB_VERSION_NONE));
		map.setWidth(512);
		map.setHeight(512);
		map.setMapDescription("save/load round-trip fixture");
		map.setMonsterFilename("fixture-monster.xml");
		map.setNpcFilename("fixture-npc.xml");
		map.setHouseFilename("fixture-house.xml");
		map.setZoneFilename("fixture-zones.xml");
		map.setWaypointFilename("fixture-waypoint.xml");

		{
			Tile* tile = map.createTile(100, 100, 7);
			tile->spawn = std::make_unique<Spawn>(3);
			map.addSpawn(tile);

			CreatureType* type = g_creatures.addMissingCreatureType("Roundtrip Rat", false);
			tile->creature = std::make_unique<Creature>(type);
			tile->creature->setSpawnTime(60);
			tile->creature->setDirection(EAST);
		}

		{
			Tile* tile = map.createTile(110, 110, 7);
			tile->spawn = std::make_unique<Spawn>(2);
			map.addSpawn(tile);

			CreatureType* type = g_creatures.addMissingCreatureType("Roundtrip Guide", true);
			tile->creature = std::make_unique<Creature>(type);
			tile->creature->setSpawnTime(120);
			tile->creature->setDirection(SOUTH);
		}

		{
			Tile* tile = map.createTile(120, 120, 7);
			tile->setZoneIds(std::array<uint16_t, 1> { 7 });

			auto house = std::make_unique<House>(map);
			house->setID(42);
			house->name = "Roundtrip House";
			house->rent = 500;
			house->townid = 1;
			house->guildhall = false;
			house->clientid = 1234;
			house->beds = 2;
			house->setExit(Position(121, 120, 7));
			house->addTile(tile);
			map.houses.addHouse(std::move(house));
		}

		map.zones.push_back(Map::Zone { "Roundtrip Zone", 7 });
		map.max_assigned_zone_id = 7;

		map.waypoints.addWaypoint(std::make_unique<Waypoint>("roundtrip-wp", Position(105, 105, 7)));
	}

	bool save_map(Map& map, const fs::path& path) {
		IOMapOTBM saver(map.getVersion());
		return saver.saveMap(map, FileName(wxstr(path.string())));
	}

	bool load_map(Map& map, const fs::path& path) {
		IOMapOTBM loader(MapVersion(MAP_OTBM_5, OTB_VERSION_NONE));
		const bool loaded = loader.loadMap(map, FileName(wxstr(path.string())));
		if (loaded) {
			map.convert(loader.version);
		}
		return loaded;
	}

	// Makes the file read-only so the writer cannot open it and the atomic
	// replace cannot overwrite it, depending on which save path is in use.
	class ReadOnlyFile {
	public:
		explicit ReadOnlyFile(fs::path path) :
			path_(std::move(path)) {
			fs::permissions(path_, fs::perms::owner_read | fs::perms::group_read | fs::perms::others_read, fs::perm_options::replace);
		}

		~ReadOnlyFile() {
			std::error_code ec;
			fs::permissions(path_, fs::perms::owner_all | fs::perms::group_read | fs::perms::others_read, fs::perm_options::replace, ec);
		}

		ReadOnlyFile(const ReadOnlyFile&) = delete;
		ReadOnlyFile& operator=(const ReadOnlyFile&) = delete;

	private:
		fs::path path_;
	};

	bool expect(bool condition, std::string_view message) {
		if (!condition) {
			std::cerr << "FAIL: " << message << "\n";
		}
		return condition;
	}

	void remove_tree(const fs::path& root) {
		std::error_code ec;
		fs::remove_all(root, ec);
	}

} // namespace

int main() {
	std::cout.setf(std::ios::unitbuf);
	std::cerr.setf(std::ios::unitbuf);
	std::cout << "========================================================\n";
	std::cout << "  RME Redux: save/load round-trip determinism test\n";
	std::cout << "========================================================\n";

	// The whole comparison rests on SHA256; check the implementation against
	// the FIPS 180-4 vector for "abc" so a broken digest cannot pass silently.
	{
		const std::string_view known_input = "abc";
		Sha256 digest;
		digest.update(std::span<const uint8_t>(
			reinterpret_cast<const uint8_t*>(known_input.data()), known_input.size()));
		if (!expect(digest.hex_digest() == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
				"SHA256 implementation matches the FIPS 180-4 vector")) {
			return 1;
		}
	}

	// The waypoint XML only exists when the storage format asks for it.
	g_settings.setInteger(Config::WAYPOINT_STORAGE_FORMAT, static_cast<int>(Config::WaypointStorageFormat::BOTH));

	const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("rme_save_load_roundtrip_" + std::to_string(stamp));
	const fs::path generation_a = root / "a";
	const fs::path generation_b = root / "b";
	std::error_code ec;
	fs::create_directories(generation_a, ec);
	if (!expect(!ec, "create first generation directory")) {
		return 1;
	}
	fs::create_directories(generation_b, ec);
	if (!expect(!ec, "create second generation directory")) {
		remove_tree(root);
		return 1;
	}

	bool ok = true;

	try {
		// Generation A: save a map built in memory.
		Map original;
		build_fixture(original);
		const Counts original_counts = counts_of(original);
		print_counts("built map", original_counts);

		const fs::path map_a = generation_a / "fixture.otbm";
		if (!expect(save_map(original, map_a), "save generation A")) {
			remove_tree(root);
			return 1;
		}
		if (!expect(fs::exists(map_a), "generation A OTBM exists")) {
			ok = false;
		}

		const std::array<std::string_view, 5> sidecars = {
			"fixture-monster.xml",
			"fixture-npc.xml",
			"fixture-house.xml",
			"fixture-zones.xml",
			"fixture-waypoint.xml",
		};
		for (const auto name : sidecars) {
			ok &= expect(fs::exists(generation_a / name), std::string("generation A has ") + std::string(name));
		}

		// Generation B: load A with the production loader and save it again.
		Map reloaded;
		reloaded.convert(MapVersion(MAP_OTBM_5, OTB_VERSION_NONE));
		if (!expect(load_map(reloaded, map_a), "load generation A")) {
			remove_tree(root);
			return 1;
		}
		const Counts reloaded_counts = counts_of(reloaded);
		print_counts("reloaded", reloaded_counts);

		const fs::path map_b = generation_b / "fixture.otbm";
		if (!expect(save_map(reloaded, map_b), "save generation B")) {
			remove_tree(root);
			return 1;
		}

		ok &= expect(original_counts.tiles == reloaded_counts.tiles, "tile count preserved by the round trip");
		ok &= expect(original_counts.spawns == reloaded_counts.spawns, "spawn count preserved by the round trip");
		ok &= expect(original_counts.houses == reloaded_counts.houses, "house count preserved by the round trip");
		ok &= expect(original_counts.zones == reloaded_counts.zones, "zone count preserved by the round trip");
		ok &= expect(original_counts.waypoints == reloaded_counts.waypoints, "waypoint count preserved by the round trip");

		// V5 / C7: identical input must produce identical sidecar bytes. The
		// comparison is by SHA256 so a 2 KB delta in a large file cannot hide.
		for (const auto name : sidecars) {
			const fs::path a = generation_a / name;
			const fs::path b = generation_b / name;
			if (!expect(fs::exists(b), std::string("generation B has ") + std::string(name))) {
				ok = false;
				continue;
			}
			const std::string hash_a = sha256_file(a);
			const std::string hash_b = sha256_file(b);
			std::cout << "  " << name << " SHA256 " << hash_a << "\n";
			ok &= expect(hash_a == hash_b, std::string(name) + " must be byte-identical across saves");
		}

		// A successful save leaves neither staged files nor rename-away backups.
		for (const auto& entry : fs::recursive_directory_iterator(root)) {
			const std::string name = entry.path().filename().string();
			ok &= expect(name.find(".tmp") == std::string::npos && (name.empty() || name.back() != '~'),
				"no staged or backup files remain after a successful save: " + entry.path().string());
		}

		// V1/V2 failure path: a read-only canonical OTBM cannot be replaced, so
		// the previous generation must remain byte-identical.
		{
			const std::string before = sha256_file(map_a);
			{
				ReadOnlyFile readonly(map_a);
				const bool saved = save_map(reloaded, map_a);
				ok &= expect(!saved, "save must fail when the canonical OTBM is read-only");
			}
			ok &= expect(sha256_file(map_a) == before, "failed OTBM write must leave the canonical file intact");
		}

		// Same invariant for an auxiliary XML file: a failed write must not
		// truncate or replace the generation that is already on disk.
		{
			const fs::path monster = generation_a / "fixture-monster.xml";
			const std::string before = sha256_file(monster);
			{
				ReadOnlyFile readonly(monster);
				const bool saved = save_map(reloaded, map_a);
				ok &= expect(!saved, "save must fail when a sidecar XML is read-only");
			}
			ok &= expect(sha256_file(monster) == before, "failed sidecar write must leave the canonical XML intact");
		}
	} catch (const std::exception& error) {
		std::cerr << "FAIL: " << error.what() << "\n";
		ok = false;
	}

	remove_tree(root);

	if (!ok) {
		std::cerr << "========================================================\n";
		std::cerr << "  SAVE/LOAD ROUND-TRIP TEST FAILED\n";
		std::cerr << "========================================================\n";
		return 1;
	}

	std::cout << "========================================================\n";
	std::cout << "  SAVE/LOAD ROUND-TRIP TEST PASSED\n";
	std::cout << "========================================================\n";
	return 0;
}
