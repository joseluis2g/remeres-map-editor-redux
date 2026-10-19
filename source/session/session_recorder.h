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

#ifndef RME_SESSION_RECORDER_H_
#define RME_SESSION_RECORDER_H_

#include "session/session_file.h"
#include "session/session_map.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class BatchAction;
class Editor;

namespace rme::session {

class SessionRecorder {
public:
	SessionRecorder(Editor& editor, std::filesystem::path path);
	~SessionRecorder();

	[[nodiscard]] bool Start(std::string& error);
	[[nodiscard]] bool Stop(std::string& error);
	void Detach();

	[[nodiscard]] bool IsRecording() const {
		return recording_;
	}
	[[nodiscard]] bool IsOpen() const {
		return writer_.IsOpen();
	}
	[[nodiscard]] size_t StepCount() const {
		return writer_.StepCount();
	}
	[[nodiscard]] uint64_t BytesWritten() const {
		return writer_.BytesWritten();
	}
	[[nodiscard]] bool CapReached() const {
		return writer_.CapReached();
	}
	[[nodiscard]] const std::vector<StepSummary>& Summaries() const {
		return summaries_;
	}
	[[nodiscard]] const std::string& LastError() const {
		return last_error_;
	}
	[[nodiscard]] const std::filesystem::path& Path() const {
		return path_;
	}

	// Called after each recorded step, on cap and on error.
	std::function<void()> onStepRecorded;

private:
	[[nodiscard]] bool RecordBatch(const BatchAction& batch, std::string& error);
	void StopAfterFailure(const std::string& error);

	Editor* editor_ = nullptr;
	std::filesystem::path path_;
	SessionFileWriter writer_;
	std::vector<StepSummary> summaries_;
	std::shared_ptr<bool> alive_;
	bool recording_ = false;
	int previous_group_actions_ = 1;
	std::string last_error_;
};

} // namespace rme::session

#endif // RME_SESSION_RECORDER_H_
