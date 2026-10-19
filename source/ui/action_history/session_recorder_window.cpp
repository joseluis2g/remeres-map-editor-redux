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

#include "app/main.h"

#include "ui/action_history/session_recorder_window.h"

#include "app/settings.h"
#include "editor/action_queue.h"
#include "editor/editor.h"
#include "session/session_recorder.h"
#include "session/session_replay.h"
#include "ui/gui.h"
#include "ui/map_window.h"
#include "ui/replace_tool/card_panel.h"
#include "ui/theme.h"
#include "util/file_system.h"
#include "util/image_manager.h"
#include "util/nanovg_table_ctrl.h"

#include <wx/button.h>
#include <wx/datetime.h>
#include <wx/display.h>
#include <wx/filedlg.h>
#include <wx/gauge.h>
#include <wx/msgdlg.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <string_view>

namespace {

constexpr uint64_t kSessionCap = 256ull * 1024ull * 1024ull;

} // namespace

SessionRecorderWindow::SessionRecorderWindow(wxWindow* parent, Editor* editor) :
	wxDialog(parent, wxID_ANY, "Session Recorder", wxPoint(0, 0), wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX | wxMINIMIZE_BOX),
	editor_(editor) {
	SetBackgroundColour(Theme::Get(Theme::Role::Surface));

	InitLayout();
	BindEvents();

	const int width = g_settings.getInteger(Config::SESSION_RECORDER_WINDOW_WIDTH);
	const int height = g_settings.getInteger(Config::SESSION_RECORDER_WINDOW_HEIGHT);
	if (width < 600 || height < 420) {
		SetSize(FromDIP(wxSize(760, 560)));
	} else {
		SetSize(wxSize(width, height));
	}
	SetMinSize(FromDIP(wxSize(600, 420)));
	PositionNearParent();

	RefreshState();
	RefreshSteps();
}

SessionRecorderWindow::~SessionRecorderWindow() {
	DetachEditor();
}

void SessionRecorderWindow::DetachEditor() {
	if (recorder_ && recorder_->IsRecording()) {
		std::string error;
		(void)recorder_->Stop(error);
	}
	recorder_.reset();
	replay_.reset();
	playing_ = false;
	paused_ = false;
	editor_ = nullptr;
}

void SessionRecorderWindow::PositionNearParent() {
	wxWindow* parent = GetParent();
	if (!parent) {
		CenterOnParent();
		return;
	}

	const wxRect parent_rect = parent->GetScreenRect();
	const wxSize size = GetSize();
	const int margin = FromDIP(24);

	wxRect work_area(0, 0, 1920, 1080);
	const int display_index = wxDisplay::GetFromWindow(parent);
	if (display_index != wxNOT_FOUND) {
		work_area = wxDisplay(display_index).GetClientArea();
	}

	const int max_x = std::max(work_area.GetLeft(), work_area.GetRight() - size.x);
	const int max_y = std::max(work_area.GetTop(), work_area.GetBottom() - size.y);
	const int x = std::clamp(parent_rect.GetRight() - size.x - margin, work_area.GetLeft(), max_x);
	const int y = std::clamp(parent_rect.GetBottom() - size.y - margin, work_area.GetTop(), max_y);
	SetPosition(wxPoint(x, y));
}

void SessionRecorderWindow::InitLayout() {
	auto* root = newd wxBoxSizer(wxVERTICAL);

	session_card = newd CardPanel(this, wxID_ANY);
	session_card->SetTitle("SESSION");
	session_card->SetShowFooter(false);
	wxSizer* session_content = session_card->GetContentSizer();

	auto* file_row = newd wxBoxSizer(wxHORIZONTAL);
	auto* file_label = newd wxStaticText(session_card, wxID_ANY, "File:");
	file_label->SetFont(Theme::GetFont(9, false));
	file_label->SetForegroundColour(Theme::Get(Theme::Role::TextSubtle));
	file_row->Add(file_label, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, Theme::Grid(1));

	file_text = newd wxTextCtrl(session_card, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxTE_READONLY);
	file_text->SetFont(Theme::GetFont(9, false));
	file_row->Add(file_text, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, Theme::Grid(1));

	browse_button = newd wxButton(session_card, wxID_ANY, "Browse...");
	browse_button->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_FOLDER_OPEN, wxSize(16, 16)));
	browse_button->SetFont(Theme::GetFont(9, false));
	file_row->Add(browse_button, 0, wxALIGN_CENTER_VERTICAL);

	session_content->Add(file_row, 0, wxEXPAND | wxALL, Theme::Grid(2));

	auto make_button = [this](const wxString& label, std::string_view icon) {
		auto* button = newd wxButton(session_card, wxID_ANY, label, wxDefaultPosition, FromDIP(wxSize(-1, 32)));
		button->SetBitmap(IMAGE_MANAGER.GetBitmap(icon, wxSize(16, 16)));
		button->SetFont(Theme::GetFont(9, false));
		return button;
	};

	auto* transport = newd wxGridSizer(2, 2, 6, 6);
	record_button = make_button("Record", ICON_RECORD_VINYL);
	play_button = make_button("Play", ICON_PLAY);
	pause_button = make_button("Pause", ICON_PAUSE);
	stop_button = make_button("Stop", ICON_STOP);
	play_button->SetFont(Theme::GetFont(10, true));
	transport->Add(record_button, 1, wxEXPAND);
	transport->Add(play_button, 1, wxEXPAND);
	transport->Add(pause_button, 1, wxEXPAND);
	transport->Add(stop_button, 1, wxEXPAND);
	session_content->Add(transport, 0, wxEXPAND | wxLEFT | wxRIGHT, Theme::Grid(2));

	state_label = newd wxStaticText(session_card, wxID_ANY, "");
	state_label->SetFont(Theme::GetFont(9, false));
	state_label->SetForegroundColour(Theme::Get(Theme::Role::TextSubtle));
	session_content->Add(state_label, 0, wxEXPAND | wxALL, Theme::Grid(2));

	progress = newd wxGauge(session_card, wxID_ANY, 1000, wxDefaultPosition, FromDIP(wxSize(-1, 12)), wxGA_HORIZONTAL);
	session_content->Add(progress, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, Theme::Grid(2));

	root->Add(session_card, 0, wxEXPAND | wxALL, Theme::Grid(1));

	steps_card = newd CardPanel(this, wxID_ANY);
	steps_card->SetTitle("RECORDED STEPS");
	steps_card->SetShowFooter(false);

	steps_table = newd NanoVGTableCtrl(steps_card, wxID_ANY);
	steps_table->SetRowHeight(34);
	steps_table->SetColumns({
		{ "step", "Step", 40, NVG_ALIGN_RIGHT, false },
		{ "type", "Type", 90, NVG_ALIGN_LEFT, false },
		{ "label", "Label", 0, NVG_ALIGN_LEFT, false },
		{ "time", "Time", 60, NVG_ALIGN_CENTER, false },
		{ "changes", "Chg", 60, NVG_ALIGN_RIGHT, false },
		{ "size", "Size", 70, NVG_ALIGN_RIGHT, false },
	});
	steps_card->GetContentSizer()->Add(steps_table, 1, wxEXPAND | wxALL, Theme::Grid(2));
	root->Add(steps_card, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, Theme::Grid(1));

	auto* footer = newd wxBoxSizer(wxHORIZONTAL);
	footer->AddStretchSpacer(1);

	minimize_button = newd wxButton(this, wxID_ANY, "Minimize", wxDefaultPosition, FromDIP(wxSize(-1, 32)));
	minimize_button->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_WINDOW_MINIMIZE, wxSize(16, 16)));
	minimize_button->SetFont(Theme::GetFont(9, false));
	footer->Add(minimize_button, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, Theme::Grid(1));

	close_button = newd wxButton(this, wxID_ANY, "Close", wxDefaultPosition, FromDIP(wxSize(-1, 32)));
	close_button->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_XMARK, wxSize(16, 16)));
	close_button->SetFont(Theme::GetFont(10, true));
	footer->Add(close_button, 0, wxALIGN_CENTER_VERTICAL);
	root->Add(footer, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, Theme::Grid(2));

	SetSizer(root);
}

void SessionRecorderWindow::BindEvents() {
	browse_button->Bind(wxEVT_BUTTON, &SessionRecorderWindow::OnBrowse, this);
	record_button->Bind(wxEVT_BUTTON, &SessionRecorderWindow::OnRecord, this);
	play_button->Bind(wxEVT_BUTTON, &SessionRecorderWindow::OnPlay, this);
	pause_button->Bind(wxEVT_BUTTON, &SessionRecorderWindow::OnPause, this);
	stop_button->Bind(wxEVT_BUTTON, &SessionRecorderWindow::OnStop, this);
	minimize_button->Bind(wxEVT_BUTTON, &SessionRecorderWindow::OnMinimize, this);
	close_button->Bind(wxEVT_BUTTON, &SessionRecorderWindow::OnCloseButton, this);

	Bind(wxEVT_CLOSE_WINDOW, &SessionRecorderWindow::OnClose, this);
	Bind(wxEVT_CHAR_HOOK, &SessionRecorderWindow::OnCharHook, this);
}

bool SessionRecorderWindow::Recording() const {
	return recorder_ && recorder_->IsRecording();
}

bool SessionRecorderWindow::Playing() const {
	return playing_;
}

bool SessionRecorderWindow::CanRecord() const {
	return editor_ && !editor_->live_manager.IsLive() && !editor_->selection.isBusy() && !playing_;
}

bool SessionRecorderWindow::CanPlay() const {
	return editor_ && !editor_->live_manager.IsLive() && !editor_->selection.isBusy()
		&& !Recording() && !path_.empty() && std::filesystem::exists(path_)
		&& (!recorder_ || recorder_->StepCount() > 0);
}

void SessionRecorderWindow::RefreshState() {
	const bool recording = Recording();
	const bool playing = Playing();

	file_text->ChangeValue(wxstr(path_.string()));

	record_button->Enable(CanRecord() && !recording);
	play_button->Enable(CanPlay() && !playing && !replay_finished_);
	pause_button->Enable(playing);
	pause_button->SetLabel(paused_ ? "Resume" : "Pause");
	stop_button->Enable(recording || playing);
	browse_button->Enable(!recording && !playing);
	close_button->SetLabel(recording ? "Stop and Close" : "Close");

	if (recording) {
		const size_t steps = recorder_->StepCount();
		const uint64_t bytes = recorder_->BytesWritten();
		state_label->SetLabel(wxString::Format(
			"Recording... %zu step(s), %s.",
			steps,
			wxstr(FormatSize(bytes))));
		progress->SetRange(1000);
		progress->SetValue(static_cast<int>(std::min<uint64_t>(1000, bytes * 1000 / kSessionCap)));
	} else if (playing) {
		const size_t total = replay_ ? replay_->StepCount() : 0;
		const size_t current = replay_ ? replay_->CurrentStep() : 0;
		state_label->SetLabel(wxString::Format(
			paused_ ? "Paused at step %zu of %zu." : "Playing step %zu of %zu...",
			current,
			total));
		progress->SetRange(static_cast<int>(std::max<size_t>(1, total)));
		progress->SetValue(static_cast<int>(current));
	} else if (!last_error_.empty()) {
		state_label->SetLabel(wxstr("Error: " + last_error_));
		progress->SetRange(1);
		progress->SetValue(0);
	} else if (recorder_) {
		state_label->SetLabel(wxString::Format(
			"Recorded %zu step(s), %s. Ready to replay.",
			recorder_->StepCount(),
			wxstr(FormatSize(recorder_->BytesWritten()))));
		progress->SetRange(1);
		progress->SetValue(1);
	} else if (replay_finished_) {
		state_label->SetLabel("Playback finished. Use Undo to revert the applied steps.");
		progress->SetRange(1);
		progress->SetValue(1);
	} else if (!path_.empty()) {
		state_label->SetLabel("Ready. Press Record to start or Play to replay.");
		progress->SetRange(1);
		progress->SetValue(0);
	} else {
		state_label->SetLabel("Idle. Choose a session file or press Record.");
		progress->SetRange(1);
		progress->SetValue(0);
	}
}

void SessionRecorderWindow::RefreshSteps() {
	std::vector<TableRow> rows;

	const std::vector<rme::session::StepSummary>* summaries = nullptr;
	if (recorder_) {
		summaries = &recorder_->Summaries();
	} else if (replay_) {
		summaries = &replay_->Summaries();
	}

	if (summaries) {
		for (const auto& summary : *summaries) {
			TableRow row;
			row.id = static_cast<uint64_t>(summary.index) + 1;
			row.cells = {
				std::to_string(summary.index + 1),
				std::string(ActionQueue::getTypeName(summary.action_type)),
				summary.label,
				FormatTime(summary.timestamp),
				std::to_string(summary.change_count),
				FormatSize(summary.stored_bytes),
			};
			rows.push_back(std::move(row));
		}
	}

	steps_table->SetRows(std::move(rows));
}

void SessionRecorderWindow::ChooseDefaultPath() {
	std::filesystem::path directory = nstr(FileSystem::GetLocalDataDirectory());
	directory /= "sessions";
	std::error_code ec;
	std::filesystem::create_directories(directory, ec);

	std::string base = editor_ ? editor_->map.getName() : std::string("session");
	if (base.empty()) {
		base = "session";
	}
	std::string sanitized;
	for (char c : base) {
		sanitized.push_back(std::isalnum(static_cast<unsigned char>(c)) ? c : '-');
	}

	const std::string stamp = nstr(wxDateTime::Now().Format("%Y%m%d-%H%M%S"));
	path_ = directory / (sanitized + "-" + stamp + ".rmsession");
}

void SessionRecorderWindow::OnBrowse(wxCommandEvent&) {
	if (Recording() || Playing()) {
		return;
	}

	std::filesystem::path directory = path_.parent_path();
	if (directory.empty()) {
		directory = nstr(FileSystem::GetLocalDataDirectory());
		directory /= "sessions";
	}

	const wxString default_file = path_.filename().empty() ? wxString("session.rmsession") : wxstr(path_.filename().string());
	wxFileDialog dialog(
		this,
		"Session file",
		wxstr(directory.string()),
		default_file,
		"RME Session (*.rmsession)|*.rmsession",
		wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
	if (dialog.ShowModal() != wxID_OK) {
		return;
	}

	path_ = std::filesystem::path(nstr(dialog.GetPath()));
	recorder_.reset();
	replay_.reset();
	playing_ = false;
	paused_ = false;
	replay_finished_ = false;
	last_error_.clear();
	RefreshSteps();
	RefreshState();
}

void SessionRecorderWindow::OnRecord(wxCommandEvent&) {
	if (Recording()) {
		return;
	}
	if (!editor_) {
		wxMessageBox("No map is open.", "Session Recorder", wxOK | wxICON_INFORMATION, this);
		return;
	}
	if (editor_->live_manager.IsLive()) {
		wxMessageBox("Recording is disabled in live sessions.", "Session Recorder", wxOK | wxICON_WARNING, this);
		return;
	}
	if (path_.empty()) {
		ChooseDefaultPath();
	}
	if (std::filesystem::exists(path_)) {
		const int answer = wxMessageBox(
			"The session file already exists. Overwrite it?",
			"Session Recorder",
			wxYES_NO | wxNO_DEFAULT | wxICON_WARNING,
			this);
		if (answer != wxYES) {
			return;
		}
	}

	replay_.reset();
	playing_ = false;
	paused_ = false;
	replay_finished_ = false;
	last_error_.clear();
	record_start_index_ = editor_->actionQueue ? editor_->actionQueue->getCurrentIndex() : 0;

	recorder_ = std::make_unique<rme::session::SessionRecorder>(*editor_, path_);
	recorder_->onStepRecorded = [this]() {
		RefreshState();
		RefreshSteps();
	};

	std::string error;
	if (!recorder_->Start(error)) {
		last_error_ = error;
		recorder_.reset();
		RefreshSteps();
		RefreshState();
		wxMessageBox(wxstr(error), "Session Recorder", wxOK | wxICON_ERROR, this);
		return;
	}

	RefreshSteps();
	RefreshState();
}

void SessionRecorderWindow::OnPlay(wxCommandEvent&) {
	if (Playing()) {
		return;
	}
	if (!editor_) {
		wxMessageBox("No map is open.", "Session Recorder", wxOK | wxICON_INFORMATION, this);
		return;
	}
	if (editor_->live_manager.IsLive()) {
		wxMessageBox("Session replay is disabled in live sessions.", "Session Recorder", wxOK | wxICON_WARNING, this);
		return;
	}
	if (Recording()) {
		std::string error;
		if (recorder_ && !recorder_->Stop(error)) {
			last_error_ = error;
			RefreshState();
			wxMessageBox(wxstr(error), "Session Recorder", wxOK | wxICON_ERROR, this);
			return;
		}
	}
	if (path_.empty() || !std::filesystem::exists(path_)) {
		wxMessageBox("Choose an existing .rmsession file first.", "Session Recorder", wxOK | wxICON_INFORMATION, this);
		return;
	}
	if (!editor_->actionQueue) {
		wxMessageBox("The editor has no action queue.", "Session Recorder", wxOK | wxICON_ERROR, this);
		return;
	}

	if (recorder_ && recorder_->StepCount() > 0) {
		const size_t recorded = recorder_->StepCount();
		const size_t start = record_start_index_;
		const size_t current = editor_->actionQueue->getCurrentIndex();

		if (current == start + recorded) {
			const int answer = wxMessageBox(
				"The map is at the end of the recorded session. Rewind to the start before replaying?",
				"Session Replay",
				wxYES_NO | wxICON_QUESTION,
				this);
			if (answer != wxYES) {
				return;
			}
			if (!g_gui.DoJumpToHistory(start)) {
				wxMessageBox("Could not rewind the map to the recording start.", "Session Replay", wxOK | wxICON_ERROR, this);
				return;
			}
		} else if (current != start) {
			wxMessageBox(
				"The map is not at the state where recording started. Undo the edits (or reload the map) before replaying.",
				"Session Replay",
				wxOK | wxICON_WARNING,
				this);
			return;
		}
	}

	recorder_.reset();
	replay_ = std::make_unique<rme::session::SessionReplay>(*editor_, path_);
	std::string error;
	if (!replay_->Open(error)) {
		last_error_ = error;
		replay_.reset();
		RefreshSteps();
		RefreshState();
		wxMessageBox(wxstr(error), "Session Replay", wxOK | wxICON_ERROR, this);
		return;
	}

	playing_ = true;
	paused_ = false;
	replay_finished_ = false;
	last_error_.clear();
	RefreshSteps();
	RefreshState();
	CallAfter([this]() {
		PlayNext();
	});
}

void SessionRecorderWindow::OnPause(wxCommandEvent&) {
	if (!Playing()) {
		return;
	}
	paused_ = !paused_;
	RefreshState();
	if (!paused_) {
		CallAfter([this]() {
			PlayNext();
		});
	}
}

void SessionRecorderWindow::OnStop(wxCommandEvent&) {
	if (Recording()) {
		std::string error;
		if (recorder_ && !recorder_->Stop(error)) {
			last_error_ = error;
			wxMessageBox(wxstr(error), "Session Recorder", wxOK | wxICON_ERROR, this);
		}
	}
	playing_ = false;
	paused_ = false;
	RefreshState();
}

void SessionRecorderWindow::PlayNext() {
	if (!playing_ || paused_ || !replay_ || !editor_) {
		return;
	}

	std::string error;
	if (!replay_->Step(error)) {
		if (replay_->IsFinished()) {
			playing_ = false;
			replay_finished_ = true;
			last_error_.clear();
		} else {
			playing_ = false;
			last_error_ = error;
			wxMessageBox(wxstr(error), "Session Replay", wxOK | wxICON_ERROR, this);
		}
		RefreshState();
		return;
	}

	RefreshState();
	if (playing_ && !paused_) {
		CallAfter([this]() {
			PlayNext();
		});
	}
}

void SessionRecorderWindow::OnMinimize(wxCommandEvent&) {
	Iconize(true);
}

void SessionRecorderWindow::OnCloseButton(wxCommandEvent&) {
	Close();
}

void SessionRecorderWindow::OnClose(wxCloseEvent& event) {
	if (Recording()) {
		const int answer = wxMessageBox(
			"The session is still recording.\n\n"
			"Yes: stop recording and close.\n"
			"No: minimize the recorder and keep recording.\n"
			"Cancel: keep the window open.",
			"Session Recorder",
			wxYES_NO | wxCANCEL | wxNO_DEFAULT | wxICON_QUESTION,
			this);
		if (answer == wxCANCEL) {
			event.Veto();
			return;
		}
		if (answer == wxNO) {
			Iconize(true);
			event.Veto();
			return;
		}

		std::string error;
		if (recorder_ && !recorder_->Stop(error)) {
			wxMessageBox(wxstr(error), "Session Recorder", wxOK | wxICON_ERROR, this);
			event.Veto();
			return;
		}
	}

	playing_ = false;
	paused_ = false;
	SaveSettings();

	if (auto* owner = wxDynamicCast(GetParent(), MapWindow)) {
		owner->ForgetSessionRecorderDialog();
	}
	Destroy();
}

void SessionRecorderWindow::OnCharHook(wxKeyEvent& event) {
	wxWindow* focus = wxWindow::FindFocus();
	if (focus && (wxDynamicCast(focus, wxButton) || wxDynamicCast(focus, wxTextCtrl))) {
		event.Skip();
		return;
	}

	const int key = event.GetKeyCode();
	if (key == WXK_ESCAPE) {
		if (Playing()) {
			playing_ = false;
			paused_ = false;
			RefreshState();
		} else {
			Close();
		}
		return;
	}
	if (event.ControlDown() && (key == 'R' || key == 'r')) {
		wxCommandEvent dummy;
		if (Recording()) {
			OnStop(dummy);
		} else {
			OnRecord(dummy);
		}
		return;
	}
	if (event.ControlDown() && event.ShiftDown() && (key == 'B' || key == 'b')) {
		wxCommandEvent dummy;
		OnBrowse(dummy);
		return;
	}
	if (key == WXK_RETURN || key == WXK_NUMPAD_ENTER) {
		if (CanPlay() && !Playing()) {
			wxCommandEvent dummy;
			OnPlay(dummy);
		}
		return;
	}
	if (key == WXK_SPACE && Playing()) {
		wxCommandEvent dummy;
		OnPause(dummy);
		return;
	}

	event.Skip();
}

void SessionRecorderWindow::SaveSettings() {
	if (!IsMaximized()) {
		const wxSize size = GetSize();
		g_settings.setInteger(Config::SESSION_RECORDER_WINDOW_WIDTH, size.GetWidth());
		g_settings.setInteger(Config::SESSION_RECORDER_WINDOW_HEIGHT, size.GetHeight());
	}
	if (!path_.empty()) {
		g_settings.setString(Config::SESSION_LAST_DIRECTORY, path_.parent_path().string());
	}
}

std::string SessionRecorderWindow::FormatSize(uint64_t bytes) const {
	if (bytes < 1024) {
		return std::format("{} B", bytes);
	}
	if (bytes < 1024ull * 1024ull) {
		return std::format("{:.1f} KB", static_cast<double>(bytes) / 1024.0);
	}
	return std::format("{:.1f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
}

std::string SessionRecorderWindow::FormatTime(int64_t timestamp) const {
	if (timestamp <= 0) {
		return {};
	}
	wxDateTime date(static_cast<time_t>(timestamp));
	return nstr(date.Format("%H:%M:%S"));
}
