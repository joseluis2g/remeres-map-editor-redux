//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#include "io/otbm/otbm_raw.h"

#include "util/atomic_file.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <fstream>
#include <limits>
#include <system_error>

#include <zlib.h>

namespace otbm_raw {
namespace {

std::string path_to_utf8(const std::filesystem::path& path) {
	const auto u8 = path.u8string();
	return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

struct NodeRef {
	uint8_t type = 0;
	uint32_t start = 0;
	uint32_t props_begin = 0;
	uint32_t props_end = 0;
};

class PropReader {
public:
	PropReader(const Document& document, uint32_t begin, uint32_t end) :
		bytes_(document.bytes), p_(begin), end_(end) { }

	[[nodiscard]] bool ok() const {
		return ok_;
	}
	[[nodiscard]] uint32_t position() const {
		return p_;
	}
	[[nodiscard]] bool has_more() const {
		return p_ < end_;
	}

	uint8_t u8() {
		if (p_ >= end_) {
			ok_ = false;
			return 0;
		}
		if (bytes_[p_] == kEscape) {
			++p_;
			if (p_ >= end_) {
				ok_ = false;
				return 0;
			}
		}
		return bytes_[p_++];
	}

	uint16_t u16() {
		const uint8_t a = u8();
		const uint8_t b = u8();
		return static_cast<uint16_t>(a | (b << 8));
	}

	uint32_t u32() {
		const uint32_t a = u8();
		const uint32_t b = u8();
		const uint32_t c = u8();
		const uint32_t d = u8();
		return a | (b << 8) | (c << 16) | (d << 24);
	}

	std::string str(size_t max_length) {
		const uint16_t length = u16();
		if (!ok_ || length > max_length || static_cast<size_t>(end_ - p_) < length) {
			ok_ = false;
			return {};
		}
		std::string out;
		out.reserve(length);
		for (uint16_t i = 0; i < length; ++i) {
			out.push_back(static_cast<char>(u8()));
		}
		if (!ok_) {
			out.clear();
		}
		return out;
	}

private:
	const std::vector<uint8_t>& bytes_;
	uint32_t p_ = 0;
	uint32_t end_ = 0;
	bool ok_ = true;
};

bool begin_node(const Document& document, uint32_t& cursor, NodeRef& out, std::string& error) {
	const auto& bytes = document.bytes;
	if (cursor >= bytes.size() || bytes[cursor] != kNodeStart) {
		error = std::format("expected node start at offset {}, found 0x{:02x}", cursor, cursor < bytes.size() ? bytes[cursor] : 0);
		return false;
	}

	out.start = cursor;
	++cursor;
	if (cursor >= bytes.size()) {
		error = "truncated node header";
		return false;
	}
	out.type = bytes[cursor++];
	out.props_begin = cursor;

	while (cursor < bytes.size()) {
		const uint8_t value = bytes[cursor];
		if (value == kEscape) {
			if (cursor + 1 >= bytes.size()) {
				error = "truncated escape sequence";
				return false;
			}
			cursor += 2;
			continue;
		}
		if (value == kNodeStart || value == kNodeEnd) {
			break;
		}
		++cursor;
	}
	out.props_end = cursor;
	if (cursor >= bytes.size()) {
		error = "node without terminator";
		return false;
	}
	return true;
}

// Cursor is at the first child node or at the node end marker.
bool skip_node_body(const Document& document, uint32_t& cursor, std::string& error) {
	static thread_local int depth = 0;
	if (depth > 64) {
		error = std::format("node nesting too deep at offset {} (possible desync)", cursor);
		return false;
	}
	++depth;
	struct DepthGuard {
		int& value;
		~DepthGuard() {
			--value;
		}
	} guard { depth };

	const auto& bytes = document.bytes;
	while (cursor < bytes.size()) {
		const uint8_t value = bytes[cursor];
		if (value == kNodeEnd) {
			++cursor;
			return true;
		}
		if (value != kNodeStart) {
			error = std::format("unexpected 0x{:02x} inside node body at offset {}", value, cursor);
			return false;
		}
		NodeRef child;
		if (!begin_node(document, cursor, child, error) || !skip_node_body(document, cursor, error)) {
			return false;
		}
	}
	error = "unterminated node body";
	return false;
}

// The map attribute parser needs the raw bytes and their range. Keeping the
// PropReader construction local avoids exposing it in the header.
bool parse_map_attributes(const Document& document, const NodeRef& map_data, Header& header) {
	PropReader reader(document, map_data.props_begin, map_data.props_end);
	while (reader.ok() && reader.has_more()) {
		const uint8_t attribute = reader.u8();
		switch (attribute) {
			case 1:
				header.description = reader.str(0xFFFF);
				break;
			case 2: // OTBM_ATTR_EXT_FILE, unused by RME
				(void)reader.str(0xFFFF);
				break;
			case 11:
				header.spawn_file = reader.str(4096);
				break;
			case 13:
				header.house_file = reader.str(4096);
				break;
			case 23:
				header.npc_file = reader.str(4096);
				break;
			case 24:
				header.zone_file = reader.str(4096);
				break;
			default:
				// Unknown attribute: the raw bytes are still preserved for the
				// global file, but we cannot know how to skip its value.
				return true;
		}
	}
	return reader.ok();
}

bool parse_area(const Document& document, uint32_t& cursor, const NodeRef& area_node, Document& out, std::string& error) {
	PropReader props(document, area_node.props_begin, area_node.props_end);
	const uint16_t base_x = props.u16();
	const uint16_t base_y = props.u16();
	const uint8_t base_z = props.u8();
	if (!props.ok()) {
		error = "invalid tile area header";
		return false;
	}

	AreaRef area;
	area.start = area_node.start;
	area.children_begin = cursor;
	area.base_x = base_x;
	area.base_y = base_y;
	area.base_z = base_z;

	while (cursor < document.bytes.size()) {
		if (document.bytes[cursor] == kNodeEnd) {
			area.end_marker = cursor;
			++cursor;
			out.areas.push_back(area);
			return true;
		}

		NodeRef child;
		if (!begin_node(document, cursor, child, error)) {
			return false;
		}

		if (child.type == Tile || child.type == HouseTile) {
			++area.tiles;
			++out.tile_count;

			PropReader tile(document, child.props_begin, child.props_end);
			const uint8_t offset_x = tile.u8();
			const uint8_t offset_y = tile.u8();
			if (!tile.ok()) {
				error = "invalid tile header";
				return false;
			}
			if (child.type == HouseTile) {
				const uint32_t house_id = tile.u32();
				if (!tile.ok()) {
					error = "invalid house tile header";
					return false;
				}
				out.house_tiles.push_back(HouseTileRef {
					.x = static_cast<uint16_t>(base_x + offset_x),
					.y = static_cast<uint16_t>(base_y + offset_y),
					.z = base_z,
					.house = house_id,
				});
			}
		}

		if (!skip_node_body(document, cursor, error)) {
			return false;
		}
	}

	error = "unterminated tile area";
	return false;
}

bool parse_towns_or_waypoints(const Document& document, uint32_t& cursor, const NodeRef& node, Span& span, std::string& error) {
	span.begin = node.start;
	if (!skip_node_body(document, cursor, error)) {
		return false;
	}
	span.end = cursor;
	return true;
}

} // namespace

bool for_each_tile(const Document& document, const AreaRef& area, const TileVisitor& visitor, std::string& error) {
	uint32_t cursor = area.children_begin;
	while (cursor < area.end_marker) {
		NodeRef child;
		if (!begin_node(document, cursor, child, error)) {
			return false;
		}
		if (child.type != Tile && child.type != HouseTile) {
			if (!skip_node_body(document, cursor, error)) {
				return false;
			}
			continue;
		}

		PropReader props(document, child.props_begin, child.props_end);
		const uint8_t offset_x = props.u8();
		const uint8_t offset_y = props.u8();
		if (!props.ok()) {
			error = "invalid tile header while walking area";
			return false;
		}

		TileNode tile;
		tile.type = child.type;
		tile.x = static_cast<uint16_t>(area.base_x + offset_x);
		tile.y = static_cast<uint16_t>(area.base_y + offset_y);
		tile.z = area.base_z;
		tile.start = child.start;
		tile.after_offsets = props.position();

		if (!skip_node_body(document, cursor, error)) {
			return false;
		}
		tile.end = cursor;

		if (!visitor(tile)) {
			error = "tile walk aborted by visitor";
			return false;
		}
	}
	return cursor == area.end_marker;
}

namespace {

bool write_adjusted_tile(const Document& document, GzipWriter& writer, const AreaRef& area, const NodeRef& tile, uint32_t tile_end, const TileFlagAdjuster& adjust, uint64_t& adjusted, std::string& error) {
	PropReader props(document, tile.props_begin, tile.props_end);
	const uint8_t offset_x = props.u8();
	const uint8_t offset_y = props.u8();
	if (!props.ok()) {
		error = "invalid tile header while rewriting";
		return false;
	}

	uint32_t house_id = 0;
	uint32_t after_house = props.position();
	if (tile.type == HouseTile) {
		house_id = props.u32();
		if (!props.ok()) {
			error = "invalid house tile header while rewriting";
			return false;
		}
		after_house = props.position();
	}

	uint32_t flags = 0;
	uint32_t after_flags = after_house;
	if (after_house < tile.props_end && document.bytes[after_house] == 3) {
		PropReader flag_reader(document, after_house + 1, tile.props_end);
		flags = flag_reader.u32();
		if (!flag_reader.ok()) {
			error = "invalid tile flags while rewriting";
			return false;
		}
		after_flags = flag_reader.position();
	}

	const uint16_t x = static_cast<uint16_t>(area.base_x + offset_x);
	const uint16_t y = static_cast<uint16_t>(area.base_y + offset_y);
	const uint32_t new_flags = adjust(x, y, area.base_z, flags);
	if (new_flags == flags) {
		const size_t length = tile_end - tile.start;
		return writer.write_raw(document.bytes.data() + tile.start, length);
	}

	if (!writer.write_byte_raw(kNodeStart) || !writer.write_byte_raw(tile.type) ||
		!writer.write_u8_escaped(offset_x) || !writer.write_u8_escaped(offset_y)) {
		error = "cannot write tile header";
		return false;
	}
	if (tile.type == HouseTile && !writer.write_u32_escaped(house_id)) {
		error = "cannot write house tile id";
		return false;
	}
	if (new_flags != 0) {
		if (!writer.write_byte_raw(3) || !writer.write_u32_escaped(new_flags)) {
			error = "cannot write tile flags";
			return false;
		}
	}
	if (after_flags < tile.props_end) {
		if (!writer.write_raw(document.bytes.data() + after_flags, tile.props_end - after_flags)) {
			error = "cannot copy tile attributes";
			return false;
		}
	}
	if (tile.props_end < tile_end) {
		if (!writer.write_raw(document.bytes.data() + tile.props_end, tile_end - tile.props_end)) {
			error = "cannot copy tile body";
			return false;
		}
	}
	++adjusted;
	return true;
}

} // namespace

bool rewrite_tile_flags(const Document& document, GzipWriter& writer, const TileFlagAdjuster& adjust, uint64_t& adjusted, std::string& error) {
	adjusted = 0;

	if (!writer.write_raw(document.bytes.data(), 4)) {
		error = "cannot write OTBM magic";
		return false;
	}
	if (!writer.write_byte_raw(kNodeStart) || !writer.write_byte_raw(Root) ||
		!writer.write_u32_escaped(document.header.version) ||
		!writer.write_u16_escaped(document.header.width) ||
		!writer.write_u16_escaped(document.header.height) ||
		!writer.write_u32_escaped(document.header.items_major) ||
		!writer.write_u32_escaped(document.header.items_minor) ||
		!writer.write_byte_raw(kNodeStart) || !writer.write_byte_raw(MapData)) {
		error = "cannot write OTBM header";
		return false;
	}
	if (!document.header.map_attrs.empty() &&
		!writer.write_raw(document.header.map_attrs.data(), document.header.map_attrs.size())) {
		error = "cannot write map attributes";
		return false;
	}

	for (const AreaRef& area : document.areas) {
		if (!writer.write_byte_raw(kNodeStart) || !writer.write_byte_raw(TileArea) ||
			!writer.write_u16_escaped(area.base_x) ||
			!writer.write_u16_escaped(area.base_y) ||
			!writer.write_u8_escaped(area.base_z)) {
			error = "cannot write tile area header";
			return false;
		}

		uint32_t cursor = area.children_begin;
		while (cursor < area.end_marker) {
			NodeRef child;
			if (!begin_node(document, cursor, child, error)) {
				return false;
			}
			const uint32_t start = child.start;
			if (!skip_node_body(document, cursor, error)) {
				return false;
			}
			const uint32_t end = cursor;

			if (child.type == Tile || child.type == HouseTile) {
				if (!write_adjusted_tile(document, writer, area, child, end, adjust, adjusted, error)) {
					return false;
				}
			} else if (!writer.write_raw(document.bytes.data() + start, end - start)) {
				error = "cannot copy area child";
				return false;
			}
		}
		if (!writer.write_byte_raw(kNodeEnd)) {
			error = "cannot close tile area";
			return false;
		}
	}

	if (document.towns.valid() &&
		!writer.write_raw(document.bytes.data() + document.towns.begin, document.towns.size())) {
		error = "cannot copy towns";
		return false;
	}
	if (document.waypoints.valid() &&
		!writer.write_raw(document.bytes.data() + document.waypoints.begin, document.waypoints.size())) {
		error = "cannot copy waypoints";
		return false;
	}

	if (!writer.write_byte_raw(kNodeEnd) || !writer.write_byte_raw(kNodeEnd)) {
		error = "cannot close OTBM";
		return false;
	}
	return true;
}

bool read_file_maybe_gzip(const std::filesystem::path& path, std::vector<uint8_t>& out, bool& was_gzip, std::string& error) {
	out.clear();
	was_gzip = false;

	{
		std::ifstream probe(path, std::ios::binary);
		if (!probe.is_open()) {
			error = "cannot open file: " + path.string();
			return false;
		}
		std::array<uint8_t, 2> signature {};
		probe.read(reinterpret_cast<char*>(signature.data()), 2);
		if (probe.gcount() != 2) {
			error = "file is too small: " + path.string();
			return false;
		}
		was_gzip = signature[0] == 0x1F && signature[1] == 0x8B;
	}

	if (!was_gzip) {
		std::ifstream file(path, std::ios::binary | std::ios::ate);
		if (!file.is_open()) {
			error = "cannot open file: " + path.string();
			return false;
		}
		const std::streamoff size = file.tellg();
		if (size < 0) {
			error = "cannot size file: " + path.string();
			return false;
		}
		file.seekg(0, std::ios::beg);
		out.resize(static_cast<size_t>(size));
		if (size > 0) {
			file.read(reinterpret_cast<char*>(out.data()), size);
			if (!file) {
				error = "read error: " + path.string();
				return false;
			}
		}
		return true;
	}

	gzFile file = gzopen(path_to_utf8(path).c_str(), "rb");
	if (file == nullptr) {
		error = "cannot open gzip file: " + path.string();
		return false;
	}

	std::vector<uint8_t> chunk(1 << 20);
	for (;;) {
		const int read = gzread(file, chunk.data(), static_cast<unsigned int>(chunk.size()));
		if (read < 0) {
			int zerror = 0;
			const char* message = gzerror(file, &zerror);
			error = std::format("gzip read error in {}: {}", path.string(), message != nullptr ? message : "unknown");
			gzclose(file);
			return false;
		}
		if (read == 0) {
			break;
		}
		out.insert(out.end(), chunk.data(), chunk.data() + read);
	}
	const int close_result = gzclose(file);
	if (close_result != Z_OK) {
		error = "gzip close error: " + path.string();
		return false;
	}
	return true;
}

bool parse_document(std::vector<uint8_t>&& bytes, Document& out, std::string& error) {
	if (bytes.size() < 5) {
		error = "file is too small to be OTBM";
		return false;
	}
	const bool known_magic = std::memcmp(bytes.data(), "OTBM", 4) == 0 ||
		(bytes[0] == 0 && bytes[1] == 0 && bytes[2] == 0 && bytes[3] == 0);
	if (!known_magic || bytes[4] != kNodeStart) {
		error = "not an OTBM file (bad magic or missing root node)";
		return false;
	}

	out = Document {};
	out.bytes = std::move(bytes);

	uint32_t cursor = 4;
	NodeRef root;
	if (!begin_node(out, cursor, root, error)) {
		return false;
	}
	if (root.type != Root) {
		error = std::format("root node has type {}, expected 0", root.type);
		return false;
	}

	{
		PropReader props(out, root.props_begin, root.props_end);
		out.header.version = props.u32();
		out.header.width = props.u16();
		out.header.height = props.u16();
		out.header.items_major = props.u32();
		out.header.items_minor = props.u32();
		if (!props.ok()) {
			error = "invalid root header";
			return false;
		}
	}

	bool seen_map_data = false;
	bool root_closed = false;
	while (cursor < out.bytes.size()) {
		if (out.bytes[cursor] == kNodeEnd) {
			++cursor;
			root_closed = true;
			break;
		}

		NodeRef child;
		if (!begin_node(out, cursor, child, error)) {
			return false;
		}

		if (child.type == MapData) {
			if (seen_map_data) {
				error = "duplicate OTBM_MAP_DATA node";
				return false;
			}
			seen_map_data = true;
			out.header.map_attrs.assign(out.bytes.begin() + child.props_begin, out.bytes.begin() + child.props_end);
			if (!parse_map_attributes(out, child, out.header)) {
				error = "invalid map attributes";
				return false;
			}

			bool map_closed = false;
			while (cursor < out.bytes.size()) {
				if (out.bytes[cursor] == kNodeEnd) {
					++cursor;
					map_closed = true;
					break;
				}

				NodeRef sub;
				if (!begin_node(out, cursor, sub, error)) {
					return false;
				}

				if (sub.type == TileArea) {
					if (!parse_area(out, cursor, sub, out, error)) {
						return false;
					}
					continue;
				}
				if (sub.type == Towns) {
					if (out.towns.valid()) {
						error = "duplicate OTBM_TOWNS node";
						return false;
					}
					if (!parse_towns_or_waypoints(out, cursor, sub, out.towns, error)) {
						return false;
					}
					continue;
				}
				if (sub.type == Waypoints) {
					if (out.waypoints.valid()) {
						error = "duplicate OTBM_WAYPOINTS node";
						return false;
					}
					if (!parse_towns_or_waypoints(out, cursor, sub, out.waypoints, error)) {
						return false;
					}
					continue;
				}

				if (!skip_node_body(out, cursor, error)) {
					return false;
				}
			}

			if (!map_closed) {
				error = "unterminated OTBM_MAP_DATA node";
				return false;
			}
			continue;
		}

		if (child.type == Towns) {
			if (!parse_towns_or_waypoints(out, cursor, child, out.towns, error)) {
				return false;
			}
			continue;
		}
		if (child.type == Waypoints) {
			if (!parse_towns_or_waypoints(out, cursor, child, out.waypoints, error)) {
				return false;
			}
			continue;
		}

		if (!skip_node_body(out, cursor, error)) {
			return false;
		}
	}

	if (!root_closed) {
		error = "unterminated root node";
		return false;
	}
	if (!seen_map_data) {
		error = "missing OTBM_MAP_DATA node";
		return false;
	}

	return true;
}

bool load_document(const std::filesystem::path& path, Document& out, std::string& error) {
	std::vector<uint8_t> bytes;
	bool was_gzip = false;
	if (!read_file_maybe_gzip(path, bytes, was_gzip, error)) {
		return false;
	}
	if (!parse_document(std::move(bytes), out, error)) {
		error = path.string() + ": " + error;
		return false;
	}
	out.was_gzip = was_gzip;
	return true;
}

GzipWriter::~GzipWriter() {
	if (file_ != nullptr) {
		abort();
	}
}

bool GzipWriter::open(const std::filesystem::path& target, int level, std::string& error) {
	if (file_ != nullptr) {
		error = "writer already open";
		return false;
	}

	level = std::clamp(level, 1, 9);
	target_ = target;
	tmp_path_ = target;
	tmp_path_ += ".tmp";

	std::error_code ec;
	if (!target.parent_path().empty()) {
		std::filesystem::create_directories(target.parent_path(), ec);
		if (ec) {
			error = "cannot create directory " + target.parent_path().string() + ": " + ec.message();
			return false;
		}
	}

	file_ = gzopen(path_to_utf8(tmp_path_).c_str(), std::format("wb{}", level).c_str());
	if (file_ == nullptr) {
		error = "cannot open gzip output: " + tmp_path_.string();
		return false;
	}
	return true;
}

bool GzipWriter::write_raw(const void* data, size_t size) {
	if (file_ == nullptr) {
		return false;
	}
	const auto* bytes = static_cast<const uint8_t*>(data);
	size_t written = 0;
	while (written < size) {
		const size_t chunk = std::min<size_t>(size - written, std::numeric_limits<unsigned int>::max());
		const int result = gzwrite(static_cast<gzFile>(file_), bytes + written, static_cast<unsigned int>(chunk));
		if (result <= 0) {
			return false;
		}
		written += static_cast<size_t>(result);
	}
	return true;
}

bool GzipWriter::write_escaped(const void* data, size_t size) {
	if (file_ == nullptr) {
		return false;
	}
	const auto* bytes = static_cast<const uint8_t*>(data);
	escape_buffer_.clear();
	escape_buffer_.reserve(std::min<size_t>(size * 2, 64 * 1024));

	for (size_t i = 0; i < size; ++i) {
		const uint8_t value = bytes[i];
		if (value == kNodeStart || value == kNodeEnd || value == kEscape) {
			escape_buffer_.push_back(kEscape);
		}
		escape_buffer_.push_back(value);
		if (escape_buffer_.size() >= 64 * 1024) {
			if (!write_raw(escape_buffer_.data(), escape_buffer_.size())) {
				return false;
			}
			escape_buffer_.clear();
		}
	}
	if (!escape_buffer_.empty() && !write_raw(escape_buffer_.data(), escape_buffer_.size())) {
		return false;
	}
	return true;
}

bool GzipWriter::write_u8_escaped(uint8_t value) {
	return write_escaped(&value, 1);
}

bool GzipWriter::write_u16_escaped(uint16_t value) {
	const std::array<uint8_t, 2> bytes { static_cast<uint8_t>(value & 0xFF), static_cast<uint8_t>((value >> 8) & 0xFF) };
	return write_escaped(bytes.data(), bytes.size());
}

bool GzipWriter::write_u32_escaped(uint32_t value) {
	const std::array<uint8_t, 4> bytes {
		static_cast<uint8_t>(value & 0xFF),
		static_cast<uint8_t>((value >> 8) & 0xFF),
		static_cast<uint8_t>((value >> 16) & 0xFF),
		static_cast<uint8_t>((value >> 24) & 0xFF)
	};
	return write_escaped(bytes.data(), bytes.size());
}

bool GzipWriter::commit(std::string& error) {
	if (file_ == nullptr) {
		error = "writer is not open";
		return false;
	}

	const int close_result = gzclose(static_cast<gzFile>(file_));
	file_ = nullptr;
	if (close_result != Z_OK) {
		error = "gzip close failed: " + tmp_path_.string();
		std::error_code ignored;
		std::filesystem::remove(tmp_path_, ignored);
		return false;
	}

	if (!util::fsync_file(tmp_path_, error)) {
		std::error_code ignored;
		std::filesystem::remove(tmp_path_, ignored);
		return false;
	}
	if (!util::replace_file(tmp_path_, target_, error)) {
		std::error_code ignored;
		std::filesystem::remove(tmp_path_, ignored);
		return false;
	}

	std::string fsync_error;
	(void)util::fsync_directory(target_.parent_path(), fsync_error);
	return true;
}

bool GzipWriter::abort() {
	if (file_ != nullptr) {
		gzclose(static_cast<gzFile>(file_));
		file_ = nullptr;
	}
	std::error_code ignored;
	std::filesystem::remove(tmp_path_, ignored);
	return true;
}

} // namespace otbm_raw
