//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#ifndef RME_IO_OTBM_OTBM_RAW_H_
#define RME_IO_OTBM_OTBM_RAW_H_

#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace otbm_raw {

inline constexpr uint8_t kNodeStart = 0xFE;
inline constexpr uint8_t kNodeEnd = 0xFF;
inline constexpr uint8_t kEscape = 0xFD;

enum NodeType : uint8_t {
	Root = 0,
	MapData = 2,
	TileArea = 4,
	Tile = 5,
	Item = 6,
	Towns = 12,
	Town = 13,
	HouseTile = 14,
	Waypoints = 15,
	Waypoint = 16,
	TileZone = 19
};

struct Span {
	uint32_t begin = 0;
	uint32_t end = 0;

	[[nodiscard]] size_t size() const {
		return end > begin ? static_cast<size_t>(end - begin) : 0;
	}
	[[nodiscard]] bool valid() const {
		return end > begin;
	}
};

struct Header {
	uint32_t version = 0;
	uint16_t width = 0;
	uint16_t height = 0;
	uint32_t items_major = 0;
	uint32_t items_minor = 0;

	std::string description;
	std::string spawn_file; // OTBM_ATTR_EXT_SPAWN_FILE / monster file on OTBM 5
	std::string npc_file;
	std::string house_file;
	std::string zone_file;

	// Raw escaped attribute bytes of OTBM_MAP_DATA, copied verbatim into
	// world-global.otbm.
	std::vector<uint8_t> map_attrs;
};

struct HouseTileRef {
	uint16_t x = 0;
	uint16_t y = 0;
	uint8_t z = 0;
	uint32_t house = 0;
};

struct AreaRef {
	uint32_t start = 0;
	uint32_t children_begin = 0;
	uint32_t end_marker = 0;
	uint16_t base_x = 0;
	uint16_t base_y = 0;
	uint8_t base_z = 0;
	uint32_t tiles = 0;

	[[nodiscard]] bool aligned() const {
		return (base_x & 0xFF) == 0 && (base_y & 0xFF) == 0;
	}
};

struct TileNode {
	uint8_t type = 0;
	uint16_t x = 0; // absolute
	uint16_t y = 0; // absolute
	uint8_t z = 0;
	uint32_t start = 0;
	uint32_t after_offsets = 0; // first byte after the two local offsets
	uint32_t end = 0; // one past the tile end marker
};

using TileVisitor = std::function<bool(const TileNode&)>;

struct Document;

// Visits every OTBM_TILE / OTBM_HOUSETILE child of the area. The tile body is
// skipped after the callback so spans stay valid.
[[nodiscard]] bool for_each_tile(const Document& document, const AreaRef& area, const TileVisitor& visitor, std::string& error);

using TileFlagAdjuster = std::function<uint32_t(uint16_t x, uint16_t y, uint8_t z, uint32_t flags)>;

class GzipWriter;

// Rewrites the document to writer, adjusting each tile's OTBM_TILE_FLAGS.
// Tiles whose flags do not change are copied verbatim; other attributes and
// item bytes are preserved. `adjusted` receives the number of changed tiles.
[[nodiscard]] bool rewrite_tile_flags(const Document& document, GzipWriter& writer, const TileFlagAdjuster& adjust, uint64_t& adjusted, std::string& error);

struct Document {
	std::vector<uint8_t> bytes;
	Header header;
	std::vector<AreaRef> areas;
	Span towns;
	Span waypoints;
	std::vector<HouseTileRef> house_tiles;
	uint64_t tile_count = 0;
	bool was_gzip = false;
};

// Reads a raw or gzip file into memory. Gzip is detected by its magic bytes.
[[nodiscard]] bool read_file_maybe_gzip(const std::filesystem::path& path, std::vector<uint8_t>& out, bool& was_gzip, std::string& error);

[[nodiscard]] bool parse_document(std::vector<uint8_t>&& bytes, Document& out, std::string& error);
[[nodiscard]] bool load_document(const std::filesystem::path& path, Document& out, std::string& error);

// Writes to <target>.tmp and only replaces target on commit().
class GzipWriter {
public:
	GzipWriter() = default;
	~GzipWriter();

	GzipWriter(const GzipWriter&) = delete;
	GzipWriter& operator=(const GzipWriter&) = delete;

	[[nodiscard]] bool open(const std::filesystem::path& target, int level, std::string& error);
	[[nodiscard]] bool write_raw(const void* data, size_t size);
	[[nodiscard]] bool write_raw(const Span& span, const Document& document) {
		return write_raw(document.bytes.data() + span.begin, span.size());
	}
	// Escapes node markers and writes the payload.
	[[nodiscard]] bool write_escaped(const void* data, size_t size);
	[[nodiscard]] bool write_u8_escaped(uint8_t value);
	[[nodiscard]] bool write_u16_escaped(uint16_t value);
	[[nodiscard]] bool write_u32_escaped(uint32_t value);
	[[nodiscard]] bool write_byte_raw(uint8_t value) {
		return write_raw(&value, 1);
	}
	[[nodiscard]] bool commit(std::string& error);
	bool abort();

	[[nodiscard]] const std::filesystem::path& temp_path() const {
		return tmp_path_;
	}

private:
	void* file_ = nullptr;
	std::filesystem::path target_;
	std::filesystem::path tmp_path_;
	std::vector<uint8_t> escape_buffer_;
};

// Little-endian helpers used by readers and writers.
[[nodiscard]] constexpr uint16_t read_le16(const uint8_t* p) {
	return static_cast<uint16_t>(p[0] | (p[1] << 8));
}
[[nodiscard]] constexpr uint32_t read_le32(const uint8_t* p) {
	return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
		(static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

} // namespace otbm_raw

#endif // RME_IO_OTBM_OTBM_RAW_H_
