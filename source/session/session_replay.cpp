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

#include "session/session_replay.h"

#include "editor/action_queue.h"
#include "editor/editor.h"
#include "map/map.h"
#include "map/tile.h"
#include "session/session_map.h"

#include <format>
#include <map>
#include <memory>

namespace rme::session {

SessionReplay::SessionReplay(Editor& editor, std::filesystem::path path) :
	editor_(&editor),
	path_(std::move(path)) {
}

bool SessionReplay::Open(std::string& error) {
	if (!editor_) {
		error = "There is no editor to replay into.";
		return false;
	}
	if (!reader_.Open(path_, error)) {
		return false;
	}

	const MapIdentity current = BuildMapIdentity(*editor_);
	const MapIdentity& expected = reader_.Header().identity;
	if (current.identity_hash != expected.identity_hash) {
		error = DescribeIdentityMismatch(expected, current);
		return false;
	}

	steps_.clear();
	summaries_.clear();
	next_step_ = 0;

	while (true) {
		StepRecord step;
		const SessionReadResult result = reader_.ReadStep(step, error);
		if (result == SessionReadResult::Ok) {
			StepSummary summary;
			summary.index = step.index;
			summary.action_type = step.action_type;
			summary.label = step.label;
			summary.timestamp = step.timestamp;
			summary.change_count = step.changes.size();
			summary.stored_bytes = step.new_tiles_blob.size() + step.changes.size() * sizeof(ChangeRecord);
			summaries_.push_back(std::move(summary));
			steps_.push_back(std::move(step));
			continue;
		}
		if (result == SessionReadResult::End) {
			if (!reader_.AtEnd()) {
				error = "The session file is truncated or has no valid footer.";
				return false;
			}
			break;
		}
		return false;
	}

	open_ = true;
	return true;
}

bool SessionReplay::Step(std::string& error) {
	if (!open_) {
		error = "The session file is not open.";
		return false;
	}
	if (next_step_ >= steps_.size()) {
		return false;
	}
	if (!ApplyStep(steps_[next_step_], error)) {
		return false;
	}
	++next_step_;
	return true;
}

bool SessionReplay::VerifyPreState(const StepRecord& step, std::string& error) {
	bool has_tile_changes = false;
	for (const auto& change : step.changes) {
		if (change.kind == ChangeKind::Tile) {
			has_tile_changes = true;
			break;
		}
	}
	if (!has_tile_changes) {
		return true;
	}

	std::vector<TileSnapshot> snapshots;
	snapshots.reserve(step.changes.size());
	for (const auto& change : step.changes) {
		if (change.kind != ChangeKind::Tile) {
			continue;
		}
		snapshots.push_back(TileSnapshot { change.position, editor_->map.getTile(change.position) });
	}

	std::vector<uint8_t> blob;
	if (!BuildMiniMapBlob(editor_->map, snapshots, blob, error)) {
		return false;
	}
	if (HashBytes(blob) != step.pre_state_hash) {
		error = std::format(
			"Map diverged at step {}. The map is not at the recording start state. "
			"Undo the recorded steps or reload the map before replaying.",
			step.index);
		return false;
	}
	return true;
}

bool SessionReplay::ApplyStep(const StepRecord& step, std::string& error) {
	if (step.changes.empty()) {
		return true;
	}
	if (editor_->live_manager.IsLive()) {
		error = "Session replay is disabled in live sessions.";
		return false;
	}
	if (editor_->selection.isBusy()) {
		error = "Session replay is disabled while a selection is in progress.";
		return false;
	}
	if (!VerifyPreState(step, error)) {
		return false;
	}

	Map post_map;
	if (!step.new_tiles_blob.empty()) {
		if (!LoadMiniMapBlob(step.new_tiles_blob, editor_->map.getVersion(), post_map, error)) {
			return false;
		}
	}

	auto batch = editor_->actionQueue->createBatch(step.action_type);
	auto action = editor_->actionQueue->createAction(batch.get());

	for (const auto& change : step.changes) {
		switch (change.kind) {
			case ChangeKind::Tile: {
				const Tile* new_tile = post_map.getTile(change.position);
				if (new_tile) {
					action->addChange(std::make_unique<Change>(new_tile->deepCopy(), change.position));
				} else {
					action->addChange(std::make_unique<Change>(std::unique_ptr<Tile>(), change.position));
				}
				break;
			}
			case ChangeKind::HouseExit: {
				House* house = editor_->map.houses.getHouse(change.house_id);
				if (!house) {
					error = std::format("House {} no longer exists.", change.house_id);
					return false;
				}
				action->addChange(std::unique_ptr<Change>(Change::Create(house, change.position)));
				break;
			}
			case ChangeKind::Waypoint: {
				Waypoint* waypoint = editor_->map.waypoints.getWaypoint(change.waypoint_name);
				if (!waypoint) {
					error = std::format("Waypoint \"{}\" no longer exists.", change.waypoint_name);
					return false;
				}
				action->addChange(std::unique_ptr<Change>(Change::Create(waypoint, change.position)));
				break;
			}
			case ChangeKind::TownTemple: {
				Town* town = editor_->map.towns.getTown(change.town_id);
				if (!town) {
					error = std::format("Town {} no longer exists.", change.town_id);
					return false;
				}
				action->addChange(std::unique_ptr<Change>(Change::Create(town, change.position)));
				break;
			}
			default:
				error = "The session contains an unknown change type.";
				return false;
		}
	}

	batch->addAndCommitAction(std::move(action));
	editor_->addBatch(std::move(batch), 0);
	return true;
}

} // namespace rme::session
