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

#ifndef RME_SESSION_FILE_H_
#define RME_SESSION_FILE_H_

#include "editor/action.h"
#include "map/position.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace rme::session {

constexpr uint16_t kFormatVersion = 1;
constexpr uint64_t kMaxSessionBytes = 256ull * 1024ull * 1024ull;
constexpr uint64_t kMaxSteps = 1000000ull;
constexpr uint32_t kFooterMarker = 0xFFFFFFFFu;
constexpr uint32_t kFooterMagic = 0x524D4545u; // "RMEE"

enum class ChangeKind : uint8_t {
	Tile = 0,
	HouseExit = 1,
	Waypoint = 2,
	TownTemple = 3,
};

enum class Compression : uint8_t {
	None = 0,
	Zlib = 1,
};

struct MapIdentity {
	std::string map_path;
	std::string map_name;
	uint16_t map_width = 0;
	uint16_t map_height = 0;
	uint32_t otbm_version = 0;
	uint32_t client_version = 0;
	uint32_t items_major = 0;
	uint64_t identity_hash = 0;
};

struct ChangeRecord {
	ChangeKind kind = ChangeKind::Tile;
	Position position;
	uint32_t house_id = 0;
	uint32_t town_id = 0;
	std::string waypoint_name;
};

struct StepRecord {
	uint32_t index = 0;
	ActionIdentifier action_type = ACTION_MOVE;
	std::string label;
	int64_t timestamp = 0;
	std::vector<ChangeRecord> changes;
	uint64_t pre_state_hash = 0;
	std::vector<uint8_t> new_tiles_blob;
	uint32_t uncompressed_blob_size = 0;
	Compression compression = Compression::None;
};

struct SessionHeader {
	MapIdentity identity;
	uint64_t created_unix = 0;
};

struct StepSummary {
	uint32_t index = 0;
	ActionIdentifier action_type = ACTION_MOVE;
	std::string label;
	int64_t timestamp = 0;
	size_t change_count = 0;
	uint64_t stored_bytes = 0;
};

enum class SessionReadResult {
	Ok,
	End,
	Error,
};

class SessionFileWriter {
public:
	SessionFileWriter() = default;
	~SessionFileWriter();

	bool Open(const std::filesystem::path& path, const MapIdentity& identity, std::string& error);
	SessionReadResult WriteStep(const StepRecord& step, std::string& error);
	bool Finalize(std::string& error);
	void Close();

	[[nodiscard]] bool IsOpen() const {
		return file_.is_open();
	}
	[[nodiscard]] size_t StepCount() const {
		return step_count_;
	}
	[[nodiscard]] uint64_t BytesWritten() const {
		return bytes_written_;
	}
	[[nodiscard]] bool CapReached() const {
		return cap_reached_;
	}

private:
	std::ofstream file_;
	SessionHeader header_;
	size_t step_count_ = 0;
	uint64_t total_changes_ = 0;
	uint64_t bytes_written_ = 0;
	bool cap_reached_ = false;
};

class SessionFileReader {
public:
	SessionFileReader() = default;

	bool Open(const std::filesystem::path& path, std::string& error);
	SessionReadResult ReadStep(StepRecord& step, std::string& error);
	void Close();

	[[nodiscard]] const SessionHeader& Header() const {
		return header_;
	}
	[[nodiscard]] bool IsOpen() const {
		return file_.is_open();
	}
	[[nodiscard]] size_t StepCount() const {
		return step_count_;
	}
	[[nodiscard]] bool AtEnd() const {
		return at_end_;
	}

private:
	bool ReadHeader(std::string& error);
	bool ReadFooter(std::string& error);

	std::ifstream file_;
	SessionHeader header_;
	size_t step_count_ = 0;
	bool header_read_ = false;
	bool at_end_ = false;
};

[[nodiscard]] uint64_t ComputeIdentityHash(const MapIdentity& identity);
[[nodiscard]] uint64_t HashBytes(const std::vector<uint8_t>& bytes);
[[nodiscard]] std::string DescribeIdentityMismatch(const MapIdentity& expected, const MapIdentity& actual);

} // namespace rme::session

#endif // RME_SESSION_FILE_H_
