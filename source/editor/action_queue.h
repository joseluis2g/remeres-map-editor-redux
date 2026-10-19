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

#ifndef RME_EDITOR_ACTION_QUEUE_H
#define RME_EDITOR_ACTION_QUEUE_H

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include "editor/action.h"

class Editor;
class Action;
class BatchAction;

class ActionQueue {
public:
	ActionQueue(Editor& editor);
	virtual ~ActionQueue();

	using ActionList = std::deque<std::unique_ptr<BatchAction>>;

	struct HistoryEntry {
		size_t index = 0;
		ActionIdentifier type = ACTION_MOVE;
		std::string label;
		std::string type_name;
		int64_t timestamp = 0;
		size_t action_count = 0;
		size_t memory_size = 0;
	};

	struct HistorySnapshot {
		std::vector<HistoryEntry> entries;
		size_t current = 0;
		size_t memory_size = 0;
		size_t dropped_front = 0;
		size_t dropped_redo = 0;
		size_t max_actions = 0;
		size_t max_memory_bytes = 0;
	};

	void resetTimer();

	virtual std::unique_ptr<Action> createAction(ActionIdentifier ident);
	virtual std::unique_ptr<Action> createAction(BatchAction* parent);
	virtual std::unique_ptr<BatchAction> createBatch(ActionIdentifier ident);

	void addBatch(std::unique_ptr<BatchAction> action, int stacking_delay = 0);
	void addAction(std::unique_ptr<Action> action, int stacking_delay = 0);

	void undo();
	void redo();
	void clear();
	bool jumpTo(size_t target);

	[[nodiscard]] bool canUndo() const {
		return current > 0;
	}
	[[nodiscard]] bool canRedo() const {
		return current < actions.size();
	}

	[[nodiscard]] size_t getCurrentIndex() const {
		return current;
	}
	[[nodiscard]] size_t getSize() const {
		return actions.size();
	}
	[[nodiscard]] std::string getActionName(size_t index) const;
	[[nodiscard]] static std::string_view getTypeName(ActionIdentifier type);
	[[nodiscard]] HistorySnapshot getHistorySnapshot() const;

	// Observer used by UI panels. Called after add/undo/redo/clear/jump.
	std::function<void()> onHistoryChange;

	// Observer used by the session recorder. Receives the batch before it is
	// merged or trimmed; the map already contains the committed changes.
	std::function<void(const BatchAction&)> onActionRecorded;

protected:
	void notifyHistoryChange();

	size_t current;
	size_t memory_size;
	size_t dropped_front = 0;
	size_t dropped_redo = 0;
	Editor& editor;
	ActionList actions;
};

#endif
