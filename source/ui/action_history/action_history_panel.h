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

#ifndef RME_UI_ACTION_HISTORY_PANEL_H_
#define RME_UI_ACTION_HISTORY_PANEL_H_

#include "app/main.h"
#include "editor/action_queue.h"

#include <memory>
#include <string>

class Editor;
class MapTabbook;
class NanoVGTableCtrl;
class PaletteSearchCtrl;
struct TableRow;
class wxButton;
class wxChoice;
class wxStaticText;

class ActionHistoryPanel : public wxPanel {
public:
	ActionHistoryPanel(wxWindow* parent, wxWindowID id = wxID_ANY);
	~ActionHistoryPanel() override;

	// Drop observers before the editor/AUI manager goes away.
	void Detach();

	// Persist filters (called from LayoutManager::SavePerspective and UI events).
	void SaveSettings();

private:
	enum : int {
		ID_CONTEXT_JUMP = wxID_HIGHEST + 700,
		ID_CONTEXT_UNDO,
		ID_CONTEXT_REDO,
		ID_CONTEXT_GO_CURRENT,
		ID_CONTEXT_CLEAR
	};

	void BuildLayout();
	void BindEvents();

	void OnEditorChanged(Editor* editor);
	void OnHistoryChanged();
	void RefreshFromEditor();
	void RebuildRows(bool select_current);
	void RefreshStatus();
	void UpdateButtons();

	void OnTableLeftUp(wxMouseEvent& event);
	void OnSearchChanged(wxCommandEvent& event);
	void OnSearchEnter(wxCommandEvent& event);
	void OnSearchFocusLost(wxFocusEvent& event);
	void OnTypeChanged(wxCommandEvent& event);
	void OnShow(wxShowEvent& event);
	void OnCharHook(wxKeyEvent& event);

	void JumpToRow(const TableRow& row);
	void JumpToTarget(size_t target);
	void JumpToCurrent();
	void JumpToSelected();
	void ConfirmClearHistory();
	void HidePane();

	void ShowContextMenu(const TableRow* row, const wxPoint& pos);
	void OnContextJump(wxCommandEvent& event);
	void OnContextUndo(wxCommandEvent& event);
	void OnContextRedo(wxCommandEvent& event);
	void OnContextGoCurrent(wxCommandEvent& event);
	void OnContextClear(wxCommandEvent& event);

	[[nodiscard]] bool CanJump() const;
	[[nodiscard]] bool CanUseMapActions() const;
	[[nodiscard]] bool CanClearHistory() const;
	[[nodiscard]] bool MatchesFilter(const ActionQueue::HistoryEntry& entry) const;
	[[nodiscard]] int SelectedFilterType() const;
	[[nodiscard]] std::string FormatTime(int64_t timestamp) const;
	[[nodiscard]] std::string StateForRow(size_t full_row) const;

	void SaveFilters();
	void RequestDeferredRefresh();

	PaletteSearchCtrl* search_ctrl = nullptr;
	wxChoice* type_choice = nullptr;
	NanoVGTableCtrl* history_table = nullptr;
	wxStaticText* status_label = nullptr;
	wxStaticText* limit_label = nullptr;
	wxButton* undo_button = nullptr;
	wxButton* redo_button = nullptr;
	wxButton* jump_button = nullptr;
	wxButton* clear_button = nullptr;

	ActionQueue::HistorySnapshot snapshot_;
	std::string filter_text_;
	int filter_type_ = -1;
	size_t context_target_ = 0;
	bool deferred_refresh_ = false;
	bool detached_ = false;
	std::shared_ptr<bool> alive_;
};

#endif // RME_UI_ACTION_HISTORY_PANEL_H_
