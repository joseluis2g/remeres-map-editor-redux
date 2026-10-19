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

#include "ui/action_history/action_history_panel.h"

#include "app/settings.h"
#include "editor/editor.h"
#include "editor/editor_tabs.h"
#include "palette/controls/palette_search_ctrl.h"
#include "ui/gui.h"
#include "ui/theme.h"
#include "util/image_manager.h"
#include "util/nanovg_table_ctrl.h"

#include <wx/aui/aui.h>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/datetime.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/stattext.h>

#include <algorithm>
#include <array>
#include <format>
#include <string_view>
#include <vector>

namespace {

struct FilterType {
	ActionIdentifier type;
	const char* label;
};

constexpr std::array<FilterType, 13> kFilterTypes = { {
	{ ACTION_DRAW, "Draw" },
	{ ACTION_MOVE, "Move" },
	{ ACTION_SELECT, "Select" },
	{ ACTION_DELETE_TILES, "Delete" },
	{ ACTION_CUT_TILES, "Cut" },
	{ ACTION_PASTE_TILES, "Paste" },
	{ ACTION_RANDOMIZE, "Randomize" },
	{ ACTION_BORDERIZE, "Borderize" },
	{ ACTION_SWITCHDOOR, "Door" },
	{ ACTION_ROTATE_ITEM, "Rotate" },
	{ ACTION_REPLACE_ITEMS, "Replace" },
	{ ACTION_CHANGE_PROPERTIES, "Properties" },
	{ ACTION_LUA_SCRIPT, "Script" },
} };

[[nodiscard]] std::string_view IconForType(ActionIdentifier type) {
	switch (type) {
		case ACTION_DRAW: return ICON_PAINTBRUSH;
		case ACTION_MOVE: return ICON_ARROWS_UP_DOWN_LEFT_RIGHT;
		case ACTION_SELECT: return ICON_SQUARE;
		case ACTION_DELETE_TILES: return ICON_TRASH;
		case ACTION_CUT_TILES: return ICON_SCISSORS;
		case ACTION_PASTE_TILES: return ICON_PASTE;
		case ACTION_RANDOMIZE: return ICON_SHUFFLE;
		case ACTION_BORDERIZE: return ICON_BORDER_ALL;
		case ACTION_SWITCHDOOR: return ICON_DOOR_OPEN;
		case ACTION_ROTATE_ITEM: return ICON_ROTATE;
		case ACTION_REPLACE_ITEMS: return ICON_RIGHT_LEFT;
		case ACTION_CHANGE_PROPERTIES: return ICON_SLIDERS;
		case ACTION_LUA_SCRIPT: return ICON_CODE;
		default: return ICON_HISTORY;
	}
}

} // namespace

ActionHistoryPanel::ActionHistoryPanel(wxWindow* parent, wxWindowID id) :
	wxPanel(parent, id),
	alive_(std::make_shared<bool>(true)) {
	SetBackgroundColour(Theme::Get(Theme::Role::Surface));

	BuildLayout();
	BindEvents();

	if (g_gui.tabbook) {
		g_gui.tabbook->onEditorChanged = [this](Editor* editor) {
			OnEditorChanged(editor);
		};
	}
	OnEditorChanged(g_gui.GetCurrentEditor());
}

ActionHistoryPanel::~ActionHistoryPanel() {
	Detach();
}

void ActionHistoryPanel::Detach() {
	if (detached_) {
		return;
	}
	detached_ = true;

	if (g_gui.tabbook) {
		g_gui.tabbook->onEditorChanged = nullptr;
	}
	if (alive_) {
		*alive_ = false;
	}
}

void ActionHistoryPanel::SaveSettings() {
	SaveFilters();
}

void ActionHistoryPanel::BuildLayout() {
	auto* root = newd wxBoxSizer(wxVERTICAL);

	search_ctrl = newd PaletteSearchCtrl(this, wxID_ANY);
	search_ctrl->SetDescriptiveText("Search actions...");
	search_ctrl->SetFont(Theme::GetFont(9, false));
	root->Add(search_ctrl, 0, wxEXPAND | wxALL, 5);

	type_choice = newd wxChoice(this, wxID_ANY);
	type_choice->SetFont(Theme::GetFont(9, false));
	type_choice->Append("All types");
	for (const auto& filter : kFilterTypes) {
		type_choice->Append(filter.label);
	}
	type_choice->SetSelection(0);
	root->Add(type_choice, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 5);

	history_table = newd NanoVGTableCtrl(this, wxID_ANY);
	history_table->SetRowHeight(36);
	history_table->SetColumns({
		{ "index", "#", 40, NVG_ALIGN_RIGHT, false },
		{ "icon", "", 24, NVG_ALIGN_CENTER, false },
		{ "action", "Action", 0, NVG_ALIGN_LEFT, false },
		{ "state", "State", 52, NVG_ALIGN_CENTER, false },
	});
	root->Add(history_table, 1, wxEXPAND | wxLEFT | wxRIGHT, 5);

	status_label = newd wxStaticText(this, wxID_ANY, "");
	status_label->SetForegroundColour(Theme::Get(Theme::Role::TextSubtle));
	status_label->SetFont(Theme::GetFont(9, false));
	root->Add(status_label, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 5);

	limit_label = newd wxStaticText(this, wxID_ANY, "");
	limit_label->SetForegroundColour(Theme::Get(Theme::Role::TextSubtle));
	limit_label->SetFont(Theme::GetFont(9, false));
	limit_label->Hide();
	root->Add(limit_label, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 2);

	auto make_button = [this](const wxString& label, std::string_view icon) {
		auto* button = newd wxButton(this, wxID_ANY, label);
		button->SetBitmap(IMAGE_MANAGER.GetBitmap(icon, wxSize(16, 16)));
		button->SetFont(Theme::GetFont(9, false));
		return button;
	};

	auto* button_grid = newd wxGridSizer(2, 2, 4, 4);
	undo_button = make_button("Undo", ICON_UNDO);
	redo_button = make_button("Redo", ICON_REDO);
	jump_button = make_button("Jump to Current", ICON_LOCATION_ARROW);
	clear_button = make_button("Clear History", ICON_TRASH);
	button_grid->Add(undo_button, 1, wxEXPAND);
	button_grid->Add(redo_button, 1, wxEXPAND);
	button_grid->Add(jump_button, 1, wxEXPAND);
	button_grid->Add(clear_button, 1, wxEXPAND);
	root->Add(button_grid, 0, wxEXPAND | wxALL, 5);

	SetSizer(root);

	// Restore filters.
	filter_type_ = g_settings.getInteger(Config::ACTION_HISTORY_FILTER_TYPE);
	filter_text_ = g_settings.getString(Config::ACTION_HISTORY_FILTER_TEXT);
	if (filter_text_.size() > 128) {
		filter_text_.resize(128);
	}
	search_ctrl->ChangeValue(wxstr(filter_text_));

	int selection = 0;
	for (size_t i = 0; i < kFilterTypes.size(); ++i) {
		if (filter_type_ == static_cast<int>(kFilterTypes[i].type)) {
			selection = static_cast<int>(i) + 1;
			break;
		}
	}
	if (selection == 0) {
		filter_type_ = -1;
	}
	type_choice->SetSelection(selection);
}

void ActionHistoryPanel::BindEvents() {
	undo_button->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
		if (CanUseMapActions()) {
			g_gui.DoUndo();
		}
	});
	redo_button->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
		if (CanUseMapActions()) {
			g_gui.DoRedo();
		}
	});
	jump_button->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
		JumpToCurrent();
	});
	clear_button->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
		ConfirmClearHistory();
	});

	search_ctrl->Bind(wxEVT_TEXT, &ActionHistoryPanel::OnSearchChanged, this);
	search_ctrl->Bind(wxEVT_TEXT_ENTER, &ActionHistoryPanel::OnSearchEnter, this);
	search_ctrl->Bind(wxEVT_KILL_FOCUS, &ActionHistoryPanel::OnSearchFocusLost, this);
	type_choice->Bind(wxEVT_CHOICE, &ActionHistoryPanel::OnTypeChanged, this);

	history_table->SetOnActivate([this](int, const TableRow& row) {
		JumpToRow(row);
	});
	history_table->SetOnContextMenu([this](int, const TableRow* row, const wxPoint& pos) {
		ShowContextMenu(row, pos);
	});
	history_table->Bind(wxEVT_LEFT_UP, &ActionHistoryPanel::OnTableLeftUp, this);

	Bind(wxEVT_CHAR_HOOK, &ActionHistoryPanel::OnCharHook, this);
	Bind(wxEVT_SHOW, &ActionHistoryPanel::OnShow, this);

	Bind(wxEVT_MENU, &ActionHistoryPanel::OnContextJump, this, ID_CONTEXT_JUMP);
	Bind(wxEVT_MENU, &ActionHistoryPanel::OnContextUndo, this, ID_CONTEXT_UNDO);
	Bind(wxEVT_MENU, &ActionHistoryPanel::OnContextRedo, this, ID_CONTEXT_REDO);
	Bind(wxEVT_MENU, &ActionHistoryPanel::OnContextGoCurrent, this, ID_CONTEXT_GO_CURRENT);
	Bind(wxEVT_MENU, &ActionHistoryPanel::OnContextClear, this, ID_CONTEXT_CLEAR);
}

void ActionHistoryPanel::OnEditorChanged(Editor* editor) {
	if (editor && editor->actionQueue) {
		ActionQueue* queue = editor->actionQueue.get();
		queue->onHistoryChange = [this, alive = alive_, queue]() {
			if (!alive || !*alive) {
				return;
			}
			Editor* current = g_gui.GetCurrentEditor();
			if (!current || current->actionQueue.get() != queue) {
				return;
			}
			OnHistoryChanged();
		};
	}

	RefreshFromEditor();
}

void ActionHistoryPanel::OnHistoryChanged() {
	RefreshFromEditor();

	Editor* editor = g_gui.GetCurrentEditor();
	if (editor && editor->selection.isBusy()) {
		RequestDeferredRefresh();
	}
}

void ActionHistoryPanel::RequestDeferredRefresh() {
	if (deferred_refresh_) {
		return;
	}
	deferred_refresh_ = true;

	std::shared_ptr<bool> alive = alive_;
	CallAfter([this, alive]() {
		if (!alive || !*alive) {
			return;
		}
		deferred_refresh_ = false;
		RefreshFromEditor();
	});
}

void ActionHistoryPanel::RefreshFromEditor() {
	Editor* editor = g_gui.GetCurrentEditor();
	if (!editor || !editor->actionQueue) {
		snapshot_ = {};
		history_table->ClearRows();
		status_label->SetLabel("No map open.");
		status_label->SetToolTip("Undo limit: unavailable");
		limit_label->SetLabel("");
		limit_label->Hide();
		Layout();
		UpdateButtons();
		return;
	}

	snapshot_ = editor->actionQueue->getHistorySnapshot();
	RebuildRows(true);
	RefreshStatus();
	UpdateButtons();
}

void ActionHistoryPanel::RebuildRows(bool select_current) {
	std::vector<TableRow> rows;

	if (!snapshot_.entries.empty()) {
		TableRow start;
		start.id = 1;
		start.key = "start";
		start.icon_col = 1;
		start.icon_name = std::string(ICON_FLAG);
		start.cells = { "0", "", "Session start\nBeginning of undo history", StateForRow(0) };
		rows.push_back(std::move(start));
	}

	for (const auto& entry : snapshot_.entries) {
		if (!MatchesFilter(entry)) {
			continue;
		}

		TableRow row;
		row.id = static_cast<uint64_t>(entry.index) + 2;
		row.key = std::format("action:{}", entry.index);
		row.icon_col = 1;
		row.icon_name = std::string(IconForType(entry.type));

		std::string second_line = entry.type_name;
		const std::string time = FormatTime(entry.timestamp);
		if (!time.empty()) {
			second_line += " · " + time;
		}

		row.cells = {
			std::to_string(entry.index + 1),
			"",
			entry.label + "\n" + second_line,
			StateForRow(entry.index + 1)
		};
		rows.push_back(std::move(row));
	}

	history_table->SetRows(std::move(rows));

	if (select_current && !snapshot_.entries.empty()) {
		history_table->SelectById(static_cast<uint64_t>(snapshot_.current) + 1);
	}
}

void ActionHistoryPanel::RefreshStatus() {
	Editor* editor = g_gui.GetCurrentEditor();
	const size_t total = snapshot_.entries.size();

	size_t shown = 0;
	for (const auto& entry : snapshot_.entries) {
		if (MatchesFilter(entry)) {
			++shown;
		}
	}

	const bool live = editor && editor->live_manager.IsLive();
	const bool busy = editor && editor->selection.isBusy();
	const bool limit_disabled = editor && (snapshot_.max_actions == 0 || snapshot_.max_memory_bytes == 0);

	std::string base;
	std::string detail;

	if (!editor) {
		base = "No map open.";
	} else if (total == 0) {
		base = "No actions yet.";
		detail = "Draw on the map to start the history.";
	} else {
		if (shown == 0) {
			base = std::format("{} actions (0 shown).", total);
		} else if (shown < total) {
			base = std::format("Step {} of {}. {} shown.", snapshot_.current, total, shown);
		} else {
			base = std::format("Step {} of {}.", snapshot_.current, total);
		}

		if (snapshot_.current == 0) {
			detail = "Nothing to undo.";
		} else if (snapshot_.current == total) {
			detail = "Nothing to redo.";
		}

		if (snapshot_.current > 0 && snapshot_.current <= total) {
			const auto& current_entry = snapshot_.entries[snapshot_.current - 1];
			if (!MatchesFilter(current_entry)) {
				if (!detail.empty()) {
					detail += "\n";
				}
				detail += "Current step hidden by the filter.";
			}
		}

		if (live) {
			if (!detail.empty()) {
				detail += "\n";
			}
			detail += "Live: jump and clear disabled.";
		}
		if (busy) {
			if (!detail.empty()) {
				detail += "\n";
			}
			detail += "Busy: selection in progress.";
		}
	}

	if (editor && limit_disabled) {
		if (!detail.empty()) {
			detail += "\n";
		}
		detail += "Undo history disabled by the current limit.";
	}
	if (snapshot_.dropped_front > 0) {
		if (!detail.empty()) {
			detail += "\n";
		}
		detail += std::format("{} older actions dropped by the undo limit.", snapshot_.dropped_front);
	}
	if (snapshot_.dropped_redo > 0) {
		if (!detail.empty()) {
			detail += "\n";
		}
		detail += std::format("{} redo actions discarded.", snapshot_.dropped_redo);
	}

	status_label->SetLabel(wxstr(base));
	status_label->SetToolTip(wxString::Format(
		"Undo limit: %zu actions / %zu MB",
		snapshot_.max_actions,
		snapshot_.max_memory_bytes / (1024 * 1024)));

	limit_label->SetLabel(wxstr(detail));
	limit_label->SetForegroundColour(Theme::Get(
		(snapshot_.dropped_front > 0 || snapshot_.dropped_redo > 0 || limit_disabled)
			? Theme::Role::Warning
			: Theme::Role::TextSubtle));
	limit_label->Show(!detail.empty());
	Layout();
}

void ActionHistoryPanel::UpdateButtons() {
	Editor* editor = g_gui.GetCurrentEditor();
	const bool has_editor = editor != nullptr;
	const bool busy = has_editor && editor->selection.isBusy();
	const bool live = has_editor && editor->live_manager.IsLive();
	const bool has_history = has_editor && !snapshot_.entries.empty();

	undo_button->Enable(has_editor && !busy && snapshot_.current > 0);
	redo_button->Enable(has_editor && !busy && snapshot_.current < snapshot_.entries.size());
	jump_button->Enable(has_history);
	clear_button->Enable(has_history && !live && !busy);
}

bool ActionHistoryPanel::CanJump() const {
	Editor* editor = g_gui.GetCurrentEditor();
	return editor && !editor->live_manager.IsLive() && !editor->selection.isBusy() && !snapshot_.entries.empty();
}

bool ActionHistoryPanel::CanUseMapActions() const {
	Editor* editor = g_gui.GetCurrentEditor();
	return editor && !editor->selection.isBusy();
}

bool ActionHistoryPanel::CanClearHistory() const {
	Editor* editor = g_gui.GetCurrentEditor();
	return editor && !editor->live_manager.IsLive() && !editor->selection.isBusy() && !snapshot_.entries.empty();
}

bool ActionHistoryPanel::MatchesFilter(const ActionQueue::HistoryEntry& entry) const {
	if (filter_type_ != -1 && static_cast<int>(entry.type) != filter_type_) {
		return false;
	}
	if (filter_text_.empty()) {
		return true;
	}

	const wxString haystack = wxstr(entry.label + " " + entry.type_name).Lower();
	const wxString needle = wxstr(filter_text_).Lower();
	return haystack.Contains(needle);
}

int ActionHistoryPanel::SelectedFilterType() const {
	if (!type_choice) {
		return -1;
	}
	const int selection = type_choice->GetSelection();
	if (selection <= 0) {
		return -1;
	}
	const size_t index = static_cast<size_t>(selection - 1);
	if (index >= kFilterTypes.size()) {
		return -1;
	}
	return static_cast<int>(kFilterTypes[index].type);
}

std::string ActionHistoryPanel::FormatTime(int64_t timestamp) const {
	if (timestamp <= 0) {
		return {};
	}
	wxDateTime date(static_cast<time_t>(timestamp));
	return nstr(date.Format("%H:%M:%S"));
}

std::string ActionHistoryPanel::StateForRow(size_t full_row) const {
	if (full_row < snapshot_.current) {
		return "Done";
	}
	if (full_row == snapshot_.current) {
		return "Now";
	}
	return "Redo";
}

void ActionHistoryPanel::OnTableLeftUp(wxMouseEvent& event) {
	event.Skip();

	if (!CanJump()) {
		return;
	}

	const int row_index = history_table->GetRowAtY(event.GetY());
	if (row_index < 0) {
		return;
	}
	const TableRow* row = history_table->GetRow(static_cast<size_t>(row_index));
	if (row) {
		JumpToRow(*row);
	}
}

void ActionHistoryPanel::JumpToRow(const TableRow& row) {
	if (row.id == 0) {
		return;
	}
	JumpToTarget(static_cast<size_t>(row.id - 1));
}

void ActionHistoryPanel::JumpToTarget(size_t target) {
	if (!CanJump()) {
		return;
	}

	target = std::min(target, snapshot_.entries.size());
	if (target == snapshot_.current) {
		return;
	}
	g_gui.DoJumpToHistory(target);
}

void ActionHistoryPanel::JumpToCurrent() {
	if (snapshot_.entries.empty()) {
		return;
	}

	filter_text_.clear();
	filter_type_ = -1;
	search_ctrl->ChangeValue("");
	type_choice->SetSelection(0);
	SaveFilters();

	RefreshFromEditor();
	history_table->SetFocus();
}

void ActionHistoryPanel::JumpToSelected() {
	const TableRow* row = history_table->GetSelectedRow();
	if (row) {
		JumpToRow(*row);
	}
}

void ActionHistoryPanel::ConfirmClearHistory() {
	if (!CanClearHistory()) {
		return;
	}

	wxString message = wxString::Format(
		"Revert all %zu applied step(s) and clear the undo history (%zu retained step(s))?\n\nThe map will return to the state at the start of the retained history. This cannot be undone.",
		snapshot_.current,
		snapshot_.entries.size());
	if (snapshot_.dropped_front > 0) {
		message += wxString::Format(
			"\n\n%zu older step(s) were already dropped by the undo limit and cannot be reverted.",
			snapshot_.dropped_front);
	}
	if (wxMessageBox(message, "Clear Action History", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) != wxYES) {
		return;
	}

	g_gui.ClearActionHistory();
}

void ActionHistoryPanel::HidePane() {
	if (!g_gui.aui_manager) {
		return;
	}
	wxAuiPaneInfo& pane = g_gui.aui_manager->GetPane(this);
	if (pane.IsOk()) {
		pane.Hide();
		g_gui.aui_manager->Update();
	}
}

void ActionHistoryPanel::ShowContextMenu(const TableRow* row, const wxPoint& pos) {
	if (!row) {
		return;
	}

	context_target_ = row->id > 0 ? static_cast<size_t>(row->id - 1) : 0;

	wxMenu menu;
	menu.Append(ID_CONTEXT_JUMP, "Jump to This Step");
	menu.Append(ID_CONTEXT_UNDO, "Undo");
	menu.Append(ID_CONTEXT_REDO, "Redo");
	menu.AppendSeparator();
	menu.Append(ID_CONTEXT_GO_CURRENT, "Go to Current");
	menu.Append(ID_CONTEXT_CLEAR, "Clear History...");

	menu.Enable(ID_CONTEXT_JUMP, CanJump() && context_target_ != snapshot_.current);
	menu.Enable(ID_CONTEXT_UNDO, undo_button->IsEnabled());
	menu.Enable(ID_CONTEXT_REDO, redo_button->IsEnabled());
	menu.Enable(ID_CONTEXT_GO_CURRENT, !snapshot_.entries.empty());
	menu.Enable(ID_CONTEXT_CLEAR, clear_button->IsEnabled());

	PopupMenu(&menu, pos);
}

void ActionHistoryPanel::OnContextJump(wxCommandEvent&) {
	JumpToTarget(context_target_);
}

void ActionHistoryPanel::OnContextUndo(wxCommandEvent&) {
	if (CanUseMapActions()) {
		g_gui.DoUndo();
	}
}

void ActionHistoryPanel::OnContextRedo(wxCommandEvent&) {
	if (CanUseMapActions()) {
		g_gui.DoRedo();
	}
}

void ActionHistoryPanel::OnContextGoCurrent(wxCommandEvent&) {
	JumpToCurrent();
}

void ActionHistoryPanel::OnContextClear(wxCommandEvent&) {
	ConfirmClearHistory();
}

void ActionHistoryPanel::OnSearchChanged(wxCommandEvent&) {
	filter_text_ = nstr(search_ctrl->GetValue());
	if (filter_text_.size() > 128) {
		filter_text_.resize(128);
	}
	RebuildRows(false);
	RefreshStatus();
}

void ActionHistoryPanel::OnSearchEnter(wxCommandEvent&) {
	SaveFilters();
}

void ActionHistoryPanel::OnSearchFocusLost(wxFocusEvent& event) {
	filter_text_ = nstr(search_ctrl->GetValue());
	if (filter_text_.size() > 128) {
		filter_text_.resize(128);
	}
	SaveFilters();
	event.Skip();
}

void ActionHistoryPanel::OnTypeChanged(wxCommandEvent&) {
	filter_type_ = SelectedFilterType();
	RebuildRows(false);
	RefreshStatus();
	SaveFilters();
}

void ActionHistoryPanel::OnShow(wxShowEvent& event) {
	if (event.IsShown()) {
		RefreshFromEditor();
	}
	event.Skip();
}

void ActionHistoryPanel::OnCharHook(wxKeyEvent& event) {
	wxWindow* focus = wxWindow::FindFocus();
	if (focus == search_ctrl || (search_ctrl && focus && search_ctrl->IsDescendant(focus))) {
		event.Skip();
		return;
	}
	const int key = event.GetKeyCode();
	if (focus && wxDynamicCast(focus, wxChoice)) {
		if (key == WXK_RETURN || key == WXK_NUMPAD_ENTER || key == WXK_UP || key == WXK_DOWN) {
			event.Skip();
			return;
		}
	}
	if (focus && wxDynamicCast(focus, wxButton)) {
		if (key == WXK_RETURN || key == WXK_NUMPAD_ENTER || key == WXK_SPACE) {
			event.Skip();
			return;
		}
	}

	if (key == WXK_ESCAPE) {
		HidePane();
		return;
	}
	if (key == WXK_RETURN || key == WXK_NUMPAD_ENTER) {
		JumpToSelected();
		return;
	}

	if (event.ControlDown()) {
		if (key == 'Z' || key == 'z') {
			if (event.ShiftDown()) {
				if (CanUseMapActions()) {
					g_gui.DoRedo();
				}
			} else if (CanUseMapActions()) {
				g_gui.DoUndo();
			}
			return;
		}
		if (key == 'Y' || key == 'y') {
			if (CanUseMapActions()) {
				g_gui.DoRedo();
			}
			return;
		}
	}

	event.Skip();
}

void ActionHistoryPanel::SaveFilters() {
	g_settings.setInteger(Config::ACTION_HISTORY_FILTER_TYPE, filter_type_);
	g_settings.setString(Config::ACTION_HISTORY_FILTER_TEXT, filter_text_);
}
