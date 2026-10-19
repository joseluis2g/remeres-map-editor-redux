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

#include "session/session_file.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <format>
#include <limits>
#include <system_error>

#include <zlib.h>

namespace rme::session {

namespace {

constexpr char kMagic[8] = { 'R', 'M', 'E', 'S', 'E', 'S', 'S', '\0' };
constexpr uint32_t kMaxHeaderBytes = 1024 * 1024;
constexpr uint32_t kMaxStepPayloadBytes = 64 * 1024 * 1024;

uint32_t Crc32(const uint8_t* data, size_t size) {
	static uint32_t table[256] = {};
	static bool initialized = false;
	if (!initialized) {
		for (uint32_t i = 0; i < 256; ++i) {
			uint32_t crc = i;
			for (int j = 0; j < 8; ++j) {
				crc = (crc & 1) ? (0xEDB88320u ^ (crc >> 1)) : (crc >> 1);
			}
			table[i] = crc;
		}
		initialized = true;
	}

	uint32_t crc = 0xFFFFFFFFu;
	for (size_t i = 0; i < size; ++i) {
		crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
	}
	return crc ^ 0xFFFFFFFFu;
}

void WriteU8(std::vector<uint8_t>& out, uint8_t value) {
	out.push_back(value);
}

void WriteU16(std::vector<uint8_t>& out, uint16_t value) {
	out.push_back(static_cast<uint8_t>(value & 0xFFu));
	out.push_back(static_cast<uint8_t>((value >> 8) & 0xFFu));
}

void WriteU32(std::vector<uint8_t>& out, uint32_t value) {
	for (int i = 0; i < 4; ++i) {
		out.push_back(static_cast<uint8_t>((value >> (i * 8)) & 0xFFu));
	}
}

void WriteU64(std::vector<uint8_t>& out, uint64_t value) {
	for (int i = 0; i < 8; ++i) {
		out.push_back(static_cast<uint8_t>((value >> (i * 8)) & 0xFFu));
	}
}

void WriteString(std::vector<uint8_t>& out, const std::string& value) {
	WriteU32(out, static_cast<uint32_t>(value.size()));
	out.insert(out.end(), value.begin(), value.end());
}

void WriteBytes(std::vector<uint8_t>& out, const std::vector<uint8_t>& bytes) {
	WriteU32(out, static_cast<uint32_t>(bytes.size()));
	out.insert(out.end(), bytes.begin(), bytes.end());
}

bool ReadU8(const std::vector<uint8_t>& in, size_t& offset, uint8_t& value) {
	if (offset + 1 > in.size()) {
		return false;
	}
	value = in[offset++];
	return true;
}

bool ReadU16(const std::vector<uint8_t>& in, size_t& offset, uint16_t& value) {
	if (offset + 2 > in.size()) {
		return false;
	}
	value = static_cast<uint16_t>(in[offset] | (in[offset + 1] << 8));
	offset += 2;
	return true;
}

bool ReadU32(const std::vector<uint8_t>& in, size_t& offset, uint32_t& value) {
	if (offset + 4 > in.size()) {
		return false;
	}
	value = 0;
	for (int i = 0; i < 4; ++i) {
		value |= static_cast<uint32_t>(in[offset + i]) << (i * 8);
	}
	offset += 4;
	return true;
}

bool ReadU64(const std::vector<uint8_t>& in, size_t& offset, uint64_t& value) {
	if (offset + 8 > in.size()) {
		return false;
	}
	value = 0;
	for (int i = 0; i < 8; ++i) {
		value |= static_cast<uint64_t>(in[offset + i]) << (i * 8);
	}
	offset += 8;
	return true;
}

bool ReadString(const std::vector<uint8_t>& in, size_t& offset, std::string& value) {
	uint32_t size = 0;
	if (!ReadU32(in, offset, size)) {
		return false;
	}
	if (offset + size > in.size()) {
		return false;
	}
	value.assign(reinterpret_cast<const char*>(in.data() + offset), size);
	offset += size;
	return true;
}

bool ReadBytes(const std::vector<uint8_t>& in, size_t& offset, std::vector<uint8_t>& value) {
	uint32_t size = 0;
	if (!ReadU32(in, offset, size)) {
		return false;
	}
	if (offset + size > in.size()) {
		return false;
	}
	value.assign(in.begin() + offset, in.begin() + offset + size);
	offset += size;
	return true;
}

void WriteU16File(std::ofstream& file, uint16_t value) {
	const uint8_t bytes[2] = {
		static_cast<uint8_t>(value & 0xFFu),
		static_cast<uint8_t>((value >> 8) & 0xFFu)
	};
	file.write(reinterpret_cast<const char*>(bytes), sizeof(bytes));
}

void WriteU32File(std::ofstream& file, uint32_t value) {
	const uint8_t bytes[4] = {
		static_cast<uint8_t>(value & 0xFFu),
		static_cast<uint8_t>((value >> 8) & 0xFFu),
		static_cast<uint8_t>((value >> 16) & 0xFFu),
		static_cast<uint8_t>((value >> 24) & 0xFFu)
	};
	file.write(reinterpret_cast<const char*>(bytes), sizeof(bytes));
}

void WriteU64File(std::ofstream& file, uint64_t value) {
	const uint8_t bytes[8] = {
		static_cast<uint8_t>(value & 0xFFu),
		static_cast<uint8_t>((value >> 8) & 0xFFu),
		static_cast<uint8_t>((value >> 16) & 0xFFu),
		static_cast<uint8_t>((value >> 24) & 0xFFu),
		static_cast<uint8_t>((value >> 32) & 0xFFu),
		static_cast<uint8_t>((value >> 40) & 0xFFu),
		static_cast<uint8_t>((value >> 48) & 0xFFu),
		static_cast<uint8_t>((value >> 56) & 0xFFu)
	};
	file.write(reinterpret_cast<const char*>(bytes), sizeof(bytes));
}

bool ReadU16File(std::ifstream& file, uint16_t& value) {
	uint8_t bytes[2] = {};
	file.read(reinterpret_cast<char*>(bytes), sizeof(bytes));
	if (!file.good()) {
		return false;
	}
	value = static_cast<uint16_t>(bytes[0] | (bytes[1] << 8));
	return true;
}

bool ReadU32File(std::ifstream& file, uint32_t& value) {
	uint8_t bytes[4] = {};
	file.read(reinterpret_cast<char*>(bytes), sizeof(bytes));
	if (!file.good()) {
		return false;
	}
	value = 0;
	for (int i = 0; i < 4; ++i) {
		value |= static_cast<uint32_t>(bytes[i]) << (i * 8);
	}
	return true;
}

bool ReadU64File(std::ifstream& file, uint64_t& value) {
	uint8_t bytes[8] = {};
	file.read(reinterpret_cast<char*>(bytes), sizeof(bytes));
	if (!file.good()) {
		return false;
	}
	value = 0;
	for (int i = 0; i < 8; ++i) {
		value |= static_cast<uint64_t>(bytes[i]) << (i * 8);
	}
	return true;
}

bool ZlibCompress(const std::vector<uint8_t>& input, std::vector<uint8_t>& output) {
	if (input.empty()) {
		output.clear();
		return true;
	}

	uLongf bound = compressBound(static_cast<uLong>(input.size()));
	output.resize(bound);
	const int result = compress2(output.data(), &bound, input.data(), static_cast<uLong>(input.size()), Z_DEFAULT_COMPRESSION);
	if (result != Z_OK) {
		output.clear();
		return false;
	}
	output.resize(bound);
	return true;
}

bool ZlibUncompress(const std::vector<uint8_t>& input, size_t uncompressed_size, std::vector<uint8_t>& output) {
	if (uncompressed_size == 0) {
		output.clear();
		return true;
	}

	output.resize(uncompressed_size);
	uLongf actual = static_cast<uLongf>(uncompressed_size);
	const int result = uncompress(output.data(), &actual, input.data(), static_cast<uLong>(input.size()));
	if (result != Z_OK || actual != uncompressed_size) {
		output.clear();
		return false;
	}
	return true;
}

bool WriteHeader(std::ofstream& file, const SessionHeader& header, uint64_t& bytes_written) {
	std::vector<uint8_t> payload;
	WriteU64(payload, header.created_unix);
	WriteU64(payload, header.identity.identity_hash);
	WriteU16(payload, header.identity.map_width);
	WriteU16(payload, header.identity.map_height);
	WriteU32(payload, header.identity.otbm_version);
	WriteU32(payload, header.identity.client_version);
	WriteU32(payload, header.identity.items_major);
	WriteString(payload, header.identity.map_path);
	WriteString(payload, header.identity.map_name);
	WriteU32(payload, Crc32(payload.data(), payload.size()));

	file.write(kMagic, sizeof(kMagic));
	WriteU16File(file, kFormatVersion);
	WriteU16File(file, static_cast<uint16_t>(payload.size()));
	file.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));

	bytes_written += sizeof(kMagic) + sizeof(uint16_t) * 2 + payload.size();
	return file.good();
}

bool ParseHeader(std::ifstream& file, SessionHeader& header) {
	char magic[sizeof(kMagic)] = {};
	file.read(magic, sizeof(magic));
	if (!file.good() || std::memcmp(magic, kMagic, sizeof(magic)) != 0) {
		return false;
	}

	uint16_t version = 0;
	if (!ReadU16File(file, version) || version > kFormatVersion) {
		return false;
	}

	uint16_t header_size = 0;
	if (!ReadU16File(file, header_size) || header_size > kMaxHeaderBytes) {
		return false;
	}

	std::vector<uint8_t> payload(header_size);
	file.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
	if (!file.good()) {
		return false;
	}

	size_t offset = 0;
	uint32_t crc_stored = 0;
	uint64_t created_unix = 0;
	uint64_t identity_hash = 0;
	uint16_t width = 0;
	uint16_t height = 0;
	uint32_t otbm_version = 0;
	uint32_t client_version = 0;
	uint32_t items_major = 0;
	std::string map_path;
	std::string map_name;

	if (!ReadU64(payload, offset, created_unix) ||
		!ReadU64(payload, offset, identity_hash) ||
		!ReadU16(payload, offset, width) ||
		!ReadU16(payload, offset, height) ||
		!ReadU32(payload, offset, otbm_version) ||
		!ReadU32(payload, offset, client_version) ||
		!ReadU32(payload, offset, items_major) ||
		!ReadString(payload, offset, map_path) ||
		!ReadString(payload, offset, map_name) ||
		!ReadU32(payload, offset, crc_stored)) {
		return false;
	}

	if (offset != payload.size()) {
		return false;
	}
	if (Crc32(payload.data(), payload.size() - 4) != crc_stored) {
		return false;
	}

	header.created_unix = created_unix;
	header.identity.identity_hash = identity_hash;
	header.identity.map_width = width;
	header.identity.map_height = height;
	header.identity.otbm_version = otbm_version;
	header.identity.client_version = client_version;
	header.identity.items_major = items_major;
	header.identity.map_path = std::move(map_path);
	header.identity.map_name = std::move(map_name);
	return true;
}

} // namespace

SessionFileWriter::~SessionFileWriter() {
	Close();
}

bool SessionFileWriter::Open(const std::filesystem::path& path, const MapIdentity& identity, std::string& error) {
	Close();
	step_count_ = 0;
	total_changes_ = 0;
	bytes_written_ = 0;
	cap_reached_ = false;

	std::error_code ec;
	const auto parent = path.parent_path();
	if (!parent.empty()) {
		std::filesystem::create_directories(parent, ec);
		if (ec) {
			error = std::format("Could not create session directory: {}", ec.message());
			return false;
		}
	}

	file_.open(path, std::ios::binary | std::ios::trunc);
	if (!file_.is_open()) {
		error = "Could not open the session file for writing.";
		return false;
	}

	header_.identity = identity;
	header_.created_unix = static_cast<uint64_t>(std::time(nullptr));

	if (!WriteHeader(file_, header_, bytes_written_)) {
		error = "Could not write the session header.";
		Close();
		return false;
	}

	return true;
}

SessionReadResult SessionFileWriter::WriteStep(const StepRecord& step, std::string& error) {
	if (!file_.is_open()) {
		error = "The session file is not open.";
		return SessionReadResult::Error;
	}
	if (cap_reached_) {
		return SessionReadResult::End;
	}
	if (step_count_ >= kMaxSteps) {
		cap_reached_ = true;
		return SessionReadResult::End;
	}

	std::vector<uint8_t> blob = step.new_tiles_blob;
	uint32_t uncompressed_size = static_cast<uint32_t>(blob.size());
	Compression compression = Compression::None;

	if (!blob.empty()) {
		std::vector<uint8_t> compressed;
		if (ZlibCompress(blob, compressed) && compressed.size() < blob.size()) {
			blob = std::move(compressed);
			compression = Compression::Zlib;
		}
	}

	std::vector<uint8_t> payload;
	WriteU32(payload, step.index);
	WriteU16(payload, static_cast<uint16_t>(step.action_type));
	WriteString(payload, step.label);
	WriteU64(payload, static_cast<uint64_t>(step.timestamp));
	WriteU32(payload, static_cast<uint32_t>(step.changes.size()));
	for (const auto& change : step.changes) {
		WriteU8(payload, static_cast<uint8_t>(change.kind));
		WriteU16(payload, static_cast<uint16_t>(std::clamp(change.position.x, 0, 65535)));
		WriteU16(payload, static_cast<uint16_t>(std::clamp(change.position.y, 0, 65535)));
		WriteU8(payload, static_cast<uint8_t>(std::clamp(change.position.z, 0, 255)));
		WriteU32(payload, change.house_id);
		WriteU32(payload, change.town_id);
		WriteString(payload, change.waypoint_name);
	}
	WriteU64(payload, step.pre_state_hash);
	WriteU32(payload, uncompressed_size);
	WriteU8(payload, static_cast<uint8_t>(compression));
	WriteBytes(payload, blob);

	const uint64_t projected = bytes_written_ + 4 + payload.size() + 4;
	if (projected > kMaxSessionBytes || payload.size() > std::numeric_limits<uint32_t>::max()) {
		cap_reached_ = true;
		return SessionReadResult::End;
	}

	const uint32_t payload_size = static_cast<uint32_t>(payload.size());
	const uint32_t crc = Crc32(payload.data(), payload.size());
	WriteU32File(file_, payload_size);
	file_.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
	WriteU32File(file_, crc);
	if (!file_.good()) {
		error = "Could not write the session step.";
		return SessionReadResult::Error;
	}

	bytes_written_ = projected;
	total_changes_ += step.changes.size();
	++step_count_;
	return SessionReadResult::Ok;
}

bool SessionFileWriter::Finalize(std::string& error) {
	if (!file_.is_open()) {
		error = "The session file is not open.";
		return false;
	}

	const uint64_t steps = step_count_;
	const uint64_t changes = total_changes_;
	const uint64_t size = bytes_written_;
	std::vector<uint8_t> crc_input;
	WriteU64(crc_input, steps);
	WriteU64(crc_input, changes);
	WriteU64(crc_input, size);
	WriteU32(crc_input, kFooterMagic);
	const uint32_t crc = Crc32(crc_input.data(), crc_input.size());

	WriteU32File(file_, kFooterMarker);
	WriteU64File(file_, steps);
	WriteU64File(file_, changes);
	WriteU64File(file_, size);
	WriteU32File(file_, kFooterMagic);
	WriteU32File(file_, crc);

	if (!file_.good()) {
		error = "Could not write the session footer.";
		Close();
		return false;
	}

	file_.flush();
	file_.close();
	return true;
}

void SessionFileWriter::Close() {
	if (file_.is_open()) {
		file_.close();
	}
}

bool SessionFileReader::Open(const std::filesystem::path& path, std::string& error) {
	Close();

	file_.open(path, std::ios::binary);
	if (!file_.is_open()) {
		error = "Could not open the session file.";
		return false;
	}

	if (!ParseHeader(file_, header_)) {
		error = "The file is not a valid RME session or the header is damaged.";
		Close();
		return false;
	}

	header_read_ = true;
	return true;
}

bool SessionFileReader::ReadFooter(std::string& error) {
	uint64_t steps = 0;
	uint64_t changes = 0;
	uint64_t size = 0;
	uint32_t magic = 0;
	uint32_t crc = 0;

	if (!ReadU64File(file_, steps) ||
		!ReadU64File(file_, changes) ||
		!ReadU64File(file_, size) ||
		!ReadU32File(file_, magic) ||
		!ReadU32File(file_, crc)) {
		error = "The session footer is incomplete.";
		return false;
	}
	if (magic != kFooterMagic) {
		error = "The session footer is invalid.";
		return false;
	}

	std::vector<uint8_t> crc_input;
	WriteU64(crc_input, steps);
	WriteU64(crc_input, changes);
	WriteU64(crc_input, size);
	WriteU32(crc_input, magic);
	if (Crc32(crc_input.data(), crc_input.size()) != crc) {
		error = "The session footer checksum does not match.";
		return false;
	}
	if (steps != step_count_) {
		error = "The session step count does not match the footer.";
		return false;
	}

	at_end_ = true;
	return true;
}

SessionReadResult SessionFileReader::ReadStep(StepRecord& step, std::string& error) {
	if (!header_read_ || !file_.is_open()) {
		error = "The session file is not open.";
		return SessionReadResult::Error;
	}
	if (at_end_) {
		return SessionReadResult::End;
	}

	uint32_t payload_size = 0;
	if (!ReadU32File(file_, payload_size)) {
		if (file_.eof()) {
			return SessionReadResult::End;
		}
		error = "Could not read the session step size.";
		return SessionReadResult::Error;
	}
	if (payload_size == kFooterMarker) {
		if (!ReadFooter(error)) {
			return SessionReadResult::Error;
		}
		return SessionReadResult::End;
	}
	if (payload_size > kMaxStepPayloadBytes) {
		error = "The session step is too large.";
		return SessionReadResult::Error;
	}

	std::vector<uint8_t> payload(payload_size);
	file_.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
	if (!file_.good()) {
		error = "The session step payload is incomplete.";
		return SessionReadResult::Error;
	}

	uint32_t crc_stored = 0;
	if (!ReadU32File(file_, crc_stored)) {
		error = "The session step checksum is missing.";
		return SessionReadResult::Error;
	}
	if (Crc32(payload.data(), payload.size()) != crc_stored) {
		error = "The session step checksum does not match.";
		return SessionReadResult::Error;
	}

	size_t offset = 0;
	uint32_t index = 0;
	uint16_t action_type = 0;
	std::string label;
	uint64_t timestamp = 0;
	uint32_t change_count = 0;
	uint64_t pre_state_hash = 0;
	uint32_t uncompressed_size = 0;
	uint8_t compression = 0;
	std::vector<uint8_t> blob;

	if (!ReadU32(payload, offset, index) ||
		!ReadU16(payload, offset, action_type) ||
		!ReadString(payload, offset, label) ||
		!ReadU64(payload, offset, timestamp) ||
		!ReadU32(payload, offset, change_count)) {
		error = "The session step header is damaged.";
		return SessionReadResult::Error;
	}
	if (change_count > 32u * 1024u * 1024u) {
		error = "The session step has too many changes.";
		return SessionReadResult::Error;
	}

	std::vector<ChangeRecord> changes;
	changes.reserve(change_count);
	for (uint32_t i = 0; i < change_count; ++i) {
		ChangeRecord change;
		uint8_t kind = 0;
		uint16_t x = 0;
		uint16_t y = 0;
		uint8_t z = 0;
		if (!ReadU8(payload, offset, kind) ||
			!ReadU16(payload, offset, x) ||
			!ReadU16(payload, offset, y) ||
			!ReadU8(payload, offset, z) ||
			!ReadU32(payload, offset, change.house_id) ||
			!ReadU32(payload, offset, change.town_id) ||
			!ReadString(payload, offset, change.waypoint_name)) {
			error = "The session step change list is damaged.";
			return SessionReadResult::Error;
		}
		change.kind = static_cast<ChangeKind>(kind);
		change.position = Position(x, y, z);
		changes.push_back(std::move(change));
	}

	if (!ReadU64(payload, offset, pre_state_hash) ||
		!ReadU32(payload, offset, uncompressed_size) ||
		!ReadU8(payload, offset, compression) ||
		!ReadBytes(payload, offset, blob)) {
		error = "The session step payload is damaged.";
		return SessionReadResult::Error;
	}
	if (offset != payload.size()) {
		error = "The session step payload has trailing data.";
		return SessionReadResult::Error;
	}

	if (compression == static_cast<uint8_t>(Compression::Zlib)) {
		std::vector<uint8_t> inflated;
		if (!ZlibUncompress(blob, uncompressed_size, inflated)) {
			error = "The session tile blob could not be decompressed.";
			return SessionReadResult::Error;
		}
		blob = std::move(inflated);
	} else if (blob.size() != uncompressed_size) {
		error = "The session tile blob size does not match.";
		return SessionReadResult::Error;
	}

	step.index = index;
	step.action_type = static_cast<ActionIdentifier>(action_type);
	step.label = std::move(label);
	step.timestamp = static_cast<int64_t>(timestamp);
	step.changes = std::move(changes);
	step.pre_state_hash = pre_state_hash;
	step.new_tiles_blob = std::move(blob);
	step.uncompressed_blob_size = uncompressed_size;
	step.compression = static_cast<Compression>(compression);

	++step_count_;
	return SessionReadResult::Ok;
}

void SessionFileReader::Close() {
	if (file_.is_open()) {
		file_.close();
	}
	header_read_ = false;
	at_end_ = false;
	step_count_ = 0;
}

uint64_t ComputeIdentityHash(const MapIdentity& identity) {
	uint64_t hash = 1469598103934665603ull;
	const auto mix = [&hash](const void* data, size_t size) {
		const auto* bytes = static_cast<const uint8_t*>(data);
		for (size_t i = 0; i < size; ++i) {
			hash ^= bytes[i];
			hash *= 1099511628211ull;
		}
	};

	mix(identity.map_path.data(), identity.map_path.size());
	mix(identity.map_name.data(), identity.map_name.size());
	const uint16_t width = identity.map_width;
	const uint16_t height = identity.map_height;
	mix(&width, sizeof(width));
	mix(&height, sizeof(height));
	mix(&identity.otbm_version, sizeof(identity.otbm_version));
	mix(&identity.client_version, sizeof(identity.client_version));
	mix(&identity.items_major, sizeof(identity.items_major));
	return hash;
}

uint64_t HashBytes(const std::vector<uint8_t>& bytes) {
	uint64_t hash = 1469598103934665603ull;
	for (uint8_t byte : bytes) {
		hash ^= byte;
		hash *= 1099511628211ull;
	}
	return hash == 0 ? 1 : hash;
}

std::string DescribeIdentityMismatch(const MapIdentity& expected, const MapIdentity& actual) {
	if (expected.identity_hash == actual.identity_hash) {
		return {};
	}

	std::string detail = "The map changed since the session was recorded.";
	if (expected.map_name != actual.map_name) {
		detail += std::format(" Recorded map: \"{}\".", expected.map_name);
	}
	if (expected.map_width != actual.map_width || expected.map_height != actual.map_height) {
		detail += std::format(" Recorded size: {}x{}.", expected.map_width, expected.map_height);
	}
	return detail;
}

} // namespace rme::session
