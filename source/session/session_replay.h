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

#ifndef RME_SESSION_REPLAY_H_
#define RME_SESSION_REPLAY_H_

#include "session/session_file.h"

#include <filesystem>
#include <string>
#include <vector>

class Editor;

namespace rme::session {

class SessionReplay {
public:
	SessionReplay(Editor& editor, std::filesystem::path path);
	~SessionReplay() = default;

	[[nodiscard]] bool Open(std::string& error);
	[[nodiscard]] bool Step(std::string& error);

	[[nodiscard]] bool IsOpen() const {
		return open_;
	}
	[[nodiscard]] bool IsFinished() const {
		return next_step_ >= steps_.size();
	}
	[[nodiscard]] size_t StepCount() const {
		return steps_.size();
	}
	[[nodiscard]] size_t CurrentStep() const {
		return next_step_;
	}
	[[nodiscard]] const std::vector<StepSummary>& Summaries() const {
		return summaries_;
	}

private:
	[[nodiscard]] bool VerifyPreState(const StepRecord& step, std::string& error);
	[[nodiscard]] bool ApplyStep(const StepRecord& step, std::string& error);

	Editor* editor_ = nullptr;
	std::filesystem::path path_;
	SessionFileReader reader_;
	std::vector<StepRecord> steps_;
	std::vector<StepSummary> summaries_;
	size_t next_step_ = 0;
	bool open_ = false;
};

} // namespace rme::session

#endif // RME_SESSION_REPLAY_H_
