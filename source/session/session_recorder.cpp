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

#include "session/session_recorder.h"

#include "app/settings.h"
#include "editor/action_queue.h"
#include "editor/editor.h"
#include "map/map.h"
#include "map/tile.h"

#include <map>
#include <utility>

namespace rme::session {

namespace {

const Tile* FindFirstTile(std::map<Position, const Tile*>& tiles, const Position& position, const Tile* tile) {
	const auto [it, inserted] = tiles.emplace(position, tile);
	return inserted ? tile : it->second;
}

} // namespace

SessionRecorder::SessionRecorder(Editor& editor, std::filesystem::path path) :
	editor_(&editor),
	path_(std::move(path)),
	alive_(std::make_shared<bool>(true)) {
}

SessionRecorder::~SessionRecorder() {
	Detach();
}

bool SessionRecorder::Start(std::string& error) {
	if (!editor_ || !editor_->actionQueue) {
		error = "There is no editor to record.";
		return false;
	}
	if (recording_) {
		return true;
	}
	if (editor_->live_manager.IsLive()) {
		error = "Recording is disabled in live sessions.";
		return false;
	}
	if (editor_->selection.isBusy()) {
		error = "Recording cannot start while a selection is in progress.";
		return false;
	}
	if (path_.empty()) {
		error = "No session file was selected.";
		return false;
	}

	const MapIdentity identity = BuildMapIdentity(*editor_);
	if (!writer_.Open(path_, identity, error)) {
		return false;
	}

	summaries_.clear();
	last_error_.clear();
	previous_group_actions_ = g_settings.getInteger(Config::GROUP_ACTIONS);
	g_settings.setInteger(Config::GROUP_ACTIONS, 0);
	recording_ = true;

	ActionQueue* queue = editor_->actionQueue.get();
	queue->onActionRecorded = [this, alive = alive_, queue](const BatchAction& batch) {
		if (!alive || !*alive || !recording_ || !editor_ || !editor_->actionQueue || editor_->actionQueue.get() != queue) {
			return;
		}
		std::string local_error;
		if (!RecordBatch(batch, local_error)) {
			StopAfterFailure(local_error);
		}
	};

	if (onStepRecorded) {
		onStepRecorded();
	}
	return true;
}

bool SessionRecorder::Stop(std::string& error) {
	recording_ = false;

	if (editor_ && editor_->actionQueue) {
		editor_->actionQueue->onActionRecorded = nullptr;
	}

	if (previous_group_actions_ >= 0) {
		g_settings.setInteger(Config::GROUP_ACTIONS, previous_group_actions_);
		previous_group_actions_ = -1;
	}

	if (writer_.IsOpen() && !writer_.Finalize(error)) {
		return false;
	}
	return true;
}

void SessionRecorder::Detach() {
	if (!editor_ && !recording_ && !writer_.IsOpen()) {
		return;
	}

	std::string error;
	if (recording_ || writer_.IsOpen()) {
		(void)Stop(error);
	}

	if (editor_ && editor_->actionQueue) {
		editor_->actionQueue->onActionRecorded = nullptr;
	}
	if (alive_) {
		*alive_ = false;
	}
	editor_ = nullptr;
}

bool SessionRecorder::RecordBatch(const BatchAction& batch, std::string& error) {
	if (!editor_ || !editor_->actionQueue) {
		error = "The editor is no longer available.";
		return false;
	}
	if (batch.size() == 0) {
		return true;
	}

	StepRecord step;
	step.index = static_cast<uint32_t>(writer_.StepCount());
	step.action_type = batch.getType();
	step.label = batch.getLabel().empty() ? std::string(ActionQueue::getTypeName(batch.getType())) : batch.getLabel();
	step.timestamp = batch.getTimestamp();

	std::map<Position, const Tile*> pre_tiles;
	std::map<Position, const Tile*> post_tiles;
	bool has_tile_changes = false;

	for (const auto& action_ptr : batch.getActions()) {
		if (!action_ptr) {
			continue;
		}

		for (const auto& change_ptr : action_ptr->getChanges()) {
			const Change* change = change_ptr.get();
			if (!change) {
				continue;
			}

			switch (change->getType()) {
				case CHANGE_TILE: {
					const Position& position = change->getPosition();
					const Tile* old_tile = change->getTile();
					const Tile* new_tile = editor_->map.getTile(position);
					if (!old_tile && !new_tile) {
						continue;
					}

					ChangeRecord record;
					record.kind = ChangeKind::Tile;
					record.position = position;
					step.changes.push_back(std::move(record));

					FindFirstTile(pre_tiles, position, old_tile);
					post_tiles[position] = new_tile;
					has_tile_changes = true;
					break;
				}
				case CHANGE_MOVE_HOUSE_EXIT: {
					const HouseExitChangeData* data = change->getHouseExitData();
					if (!data) {
						continue;
					}
					ChangeRecord record;
					record.kind = ChangeKind::HouseExit;
					record.position = data->pos;
					record.house_id = data->houseId;
					step.changes.push_back(std::move(record));
					break;
				}
				case CHANGE_MOVE_WAYPOINT: {
					const WaypointChangeData* data = change->getWaypointData();
					if (!data) {
						continue;
					}
					ChangeRecord record;
					record.kind = ChangeKind::Waypoint;
					record.position = data->pos;
					record.waypoint_name = data->name;
					step.changes.push_back(std::move(record));
					break;
				}
				case CHANGE_MOVE_TOWN_TEMPLE: {
					const TownTempleChangeData* data = change->getTownTempleData();
					if (!data) {
						continue;
					}
					ChangeRecord record;
					record.kind = ChangeKind::TownTemple;
					record.position = data->pos;
					record.town_id = data->townId;
					step.changes.push_back(std::move(record));
					break;
				}
				default:
					break;
			}
		}
	}

	if (step.changes.empty()) {
		return true;
	}

	if (has_tile_changes) {
		std::vector<TileSnapshot> pre_snapshots;
		pre_snapshots.reserve(pre_tiles.size());
		for (const auto& [position, tile] : pre_tiles) {
			pre_snapshots.push_back(TileSnapshot { position, tile });
		}

		std::vector<TileSnapshot> post_snapshots;
		post_snapshots.reserve(post_tiles.size());
		for (const auto& [position, tile] : post_tiles) {
			post_snapshots.push_back(TileSnapshot { position, tile });
		}

		std::vector<uint8_t> pre_blob;
		if (!BuildMiniMapBlob(editor_->map, pre_snapshots, pre_blob, error)) {
			return false;
		}
		step.pre_state_hash = HashBytes(pre_blob);

		if (!BuildMiniMapBlob(editor_->map, post_snapshots, step.new_tiles_blob, error)) {
			return false;
		}
	}

	const SessionReadResult result = writer_.WriteStep(step, error);
	if (result == SessionReadResult::Error) {
		return false;
	}
	if (result == SessionReadResult::End) {
		error = writer_.CapReached() ? "The session reached its size limit." : "The session step could not be written.";
		return false;
	}

	StepSummary summary;
	summary.index = step.index;
	summary.action_type = step.action_type;
	summary.label = step.label;
	summary.timestamp = step.timestamp;
	summary.change_count = step.changes.size();
	summary.stored_bytes = step.new_tiles_blob.size() + step.changes.size() * sizeof(ChangeRecord);
	summaries_.push_back(std::move(summary));

	if (onStepRecorded) {
		onStepRecorded();
	}
	return true;
}

void SessionRecorder::StopAfterFailure(const std::string& error) {
	last_error_ = error;
	recording_ = false;
	if (previous_group_actions_ >= 0) {
		g_settings.setInteger(Config::GROUP_ACTIONS, previous_group_actions_);
		previous_group_actions_ = -1;
	}

	if (writer_.IsOpen()) {
		std::string ignored;
		writer_.Finalize(ignored);
	}

	if (onStepRecorded) {
		onStepRecorded();
	}
}

} // namespace rme::session
