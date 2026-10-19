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

#ifndef RME_UI_SESSION_RECORDER_WINDOW_H_
#define RME_UI_SESSION_RECORDER_WINDOW_H_

#include "app/main.h"

#include <filesystem>
#include <memory>

class Editor;
class MapWindow;
class CardPanel;
class NanoVGTableCtrl;
class wxButton;
class wxGauge;
class wxStaticText;
class wxTextCtrl;

namespace rme::session {
	class SessionRecorder;
	class SessionReplay;
}

class SessionRecorderWindow : public wxDialog {
public:
	SessionRecorderWindow(wxWindow* parent, Editor* editor);
	~SessionRecorderWindow() override;

	void DetachEditor();
	void PositionNearParent();
	void OnClose(wxCloseEvent& event);

private:
	void InitLayout();
	void BindEvents();

	void OnBrowse(wxCommandEvent& event);
	void OnRecord(wxCommandEvent& event);
	void OnPlay(wxCommandEvent& event);
	void OnPause(wxCommandEvent& event);
	void OnStop(wxCommandEvent& event);
	void OnMinimize(wxCommandEvent& event);
	void OnCloseButton(wxCommandEvent& event);
	void OnCharHook(wxKeyEvent& event);

	void RefreshState();
	void RefreshSteps();
	void PlayNext();
	void UpdateProgress();
	void ChooseDefaultPath();
	void SaveSettings();

	[[nodiscard]] bool CanRecord() const;
	[[nodiscard]] bool CanPlay() const;
	[[nodiscard]] bool Recording() const;
	[[nodiscard]] bool Playing() const;
	[[nodiscard]] std::string FormatSize(uint64_t bytes) const;
	[[nodiscard]] std::string FormatTime(int64_t timestamp) const;

	Editor* editor_ = nullptr;
	CardPanel* session_card = nullptr;
	CardPanel* steps_card = nullptr;
	wxTextCtrl* file_text = nullptr;
	wxButton* browse_button = nullptr;
	wxButton* record_button = nullptr;
	wxButton* play_button = nullptr;
	wxButton* pause_button = nullptr;
	wxButton* stop_button = nullptr;
	wxButton* minimize_button = nullptr;
	wxButton* close_button = nullptr;
	wxGauge* progress = nullptr;
	wxStaticText* state_label = nullptr;
	NanoVGTableCtrl* steps_table = nullptr;

	std::unique_ptr<rme::session::SessionRecorder> recorder_;
	std::unique_ptr<rme::session::SessionReplay> replay_;
	std::filesystem::path path_;
	bool playing_ = false;
	bool paused_ = false;
	bool replay_finished_ = false;
	size_t record_start_index_ = 0;
	std::string last_error_;
};

#endif // RME_UI_SESSION_RECORDER_WINDOW_H_
