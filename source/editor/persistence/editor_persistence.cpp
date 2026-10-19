//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////

#include "app/main.h"

#include "ui/dialog_util.h"
#include "util/atomic_file.h"
#include "editor/persistence/editor_persistence.h"
#include "editor/persistence/map_backup_service.h"
#include "editor/editor.h"
#include "editor/action.h"
#include "editor/action_queue.h"
#include "editor/selection.h"
#include "map/map.h"
#include "io/iomap.h"
#include "io/map_xml_io.h"
#include "app/settings.h"
#include "app/managers/version_manager.h"
#include "ui/gui.h"
#include "lua/lua_script_manager.h"

#include <filesystem>
#include <format>
#include <algorithm>
#include <unordered_map>
#include <vector>
#include <spdlog/spdlog.h>

void EditorPersistence::loadMap(Editor& editor, const FileName& fn, const MapLoadOptions& load_options) {
	MapVersion ver;
	if (!IOMapOTBM::getVersionInfo(fn, ver)) {
		throw std::runtime_error("Could not open file \"" + nstr(fn.GetFullPath()) + "\".\nThis is not a valid OTBM file or it does not exist.");
	}

	const auto loaded_major = static_cast<uint32_t>(g_version.GetCurrentVersion().getOTBVersion().format_version);
	const bool mismatch = (g_version.GetCurrentVersion().getProtocolID() != ver.client) ||
		(ver.items_major != 0 && loaded_major != 0 && loaded_major != ver.items_major);
	if (mismatch && !load_options.force_client_mismatch) {
		throw std::runtime_error(std::format("Client version mismatch. Expected protocol {} (OTB major {}) but got protocol {} (OTB major {})", ver.client, ver.items_major, g_version.GetCurrentVersion().getProtocolID(), loaded_major));
	}

	// Report the file being opened and its size up front; the loader then
	// reports its own stages (decompression, tile blocks, node types).
	std::error_code size_ec;
	const auto file_bytes = std::filesystem::file_size(std::filesystem::path(fn.GetFullPath().utf8_string()), size_ec);
	wxString load_message = wxstr(std::format("Loading {}", nstr(fn.GetFullName())));
	if (!size_ec) {
		load_message = wxstr(std::format("Loading {} ({:.1f} MB)", nstr(fn.GetFullName()), static_cast<double>(file_bytes) / (1024.0 * 1024.0)));
	}
	ScopedLoadingBar loadingBar(load_message);
	editor.map.open(std::string(fn.GetFullPath().utf8_str()));
}

bool EditorPersistence::saveMap(Editor& editor, FileName filename, bool showdialog) {
	std::string savefile = filename.GetFullPath().mb_str(wxConvUTF8).data();
	bool save_as = false;

	if (savefile.empty()) {
		savefile = editor.map.getFilename();
	} else {
		FileName c1(wxstr(savefile));
		FileName c2(wxstr(editor.map.getFilename()));
		save_as = c1 != c2;
	}

	const std::string prev_filename = editor.map.getFilename();
	const std::string prev_name = editor.map.getName();
	const bool prev_unnamed = editor.map.unnamed;
	const std::string prev_spawn = editor.map.getSpawnFilename();
	const std::string prev_monster = editor.map.getMonsterFilename();
	const std::string prev_npc = editor.map.getNpcFilename();
	const std::string prev_house = editor.map.getHouseFilename();
	const std::string prev_zone = editor.map.getZoneFilename();
	const std::string prev_waypoint = editor.map.getWaypointFilename();

	// If not named yet, propagate the file name to the auxilliary files
	if (editor.map.unnamed) {
		FileName _name(filename);
		_name.SetExt("xml");

		_name.SetName(filename.GetName() + "-spawn");
		editor.map.setSpawnFilename(nstr(_name.GetFullName()));
		_name.SetName(filename.GetName() + "-monster");
		editor.map.setMonsterFilename(nstr(_name.GetFullName()));
		_name.SetName(filename.GetName() + "-npc");
		editor.map.setNpcFilename(nstr(_name.GetFullName()));
		_name.SetName(filename.GetName() + "-house");
		editor.map.setHouseFilename(nstr(_name.GetFullName()));
		_name.SetName(filename.GetName() + "-zones");
		editor.map.setZoneFilename(nstr(_name.GetFullName()));
		_name.SetName(filename.GetName() + "-waypoint");
		editor.map.setWaypointFilename(nstr(_name.GetFullName()));

		editor.map.unnamed = false;
	}

	// File object to convert between local paths etc.
	FileName converter;
	converter.Assign(wxstr(savefile));

	// Every file this save will touch. The OTBM is the first one; the sidecars
	// follow the same rules as IOMapOTBM::saveMapToDisk.
	std::vector<std::string> save_targets = MapXMLIO::collectSaveTargets(editor.map, converter);
	save_targets.insert(save_targets.begin(), savefile);
	spdlog::info("EditorPersistence: save '{}' ({} target(s), backup={}, save_as={})", savefile, save_targets.size(),
		g_settings.getInteger(Config::ALWAYS_MAKE_BACKUP), save_as);

	// ALWAYS_MAKE_BACKUP keeps the previous generation as a timestamped copy.
	// The canonical file is never renamed away anymore, so the copy has to be
	// taken before the atomic replace. Save As has no previous generation at
	// this path, which matches the old behaviour.
	std::vector<std::string> backed_up_targets;
	if (!save_as && g_settings.getInteger(Config::ALWAYS_MAKE_BACKUP)) {
		const std::string date_str = MapBackupService::GenerateTimestampString(false);
		for (const std::string& target : save_targets) {
			std::error_code exists_ec;
			if (!std::filesystem::is_regular_file(target, exists_ec)) {
				continue;
			}

			const std::string backup = MapBackupService::BackupPathFor(target, date_str);
			std::error_code copy_ec;
			std::filesystem::copy_file(target, backup, std::filesystem::copy_options::overwrite_existing, copy_ec);
			std::string sync_error;
			const bool synced = !copy_ec && AtomicFile::SyncToDisk(AtomicFile::FromUtf8(backup), sync_error);
			if (copy_ec || !synced) {
				const std::string reason = copy_ec ? copy_ec.message() : sync_error;
				spdlog::error("EditorPersistence: could not back up '{}' to '{}': {}", target, backup, reason);
				for (const std::string& created : backed_up_targets) {
					std::error_code remove_ec;
					std::filesystem::remove(MapBackupService::BackupPathFor(created, date_str), remove_ec);
				}
				if (showdialog) {
					DialogUtil::PopupDialog(
						"Save failed",
						wxstr(std::format("Could not create the backup copy '{}'.\n\nThe map was not saved and the previous file is untouched.", backup)),
						wxOK | wxICON_ERROR
					);
				}
				editor.map.filename = prev_filename;
				editor.map.name = prev_name;
				editor.map.unnamed = prev_unnamed;
				editor.map.setSpawnFilename(prev_spawn);
				editor.map.setMonsterFilename(prev_monster);
				editor.map.setNpcFilename(prev_npc);
				editor.map.setHouseFilename(prev_house);
				editor.map.setZoneFilename(prev_zone);
				editor.map.setWaypointFilename(prev_waypoint);
				return false;
			}
			backed_up_targets.push_back(target);
			spdlog::info("EditorPersistence: previous generation of '{}' kept as '{}'", target, backup);
		}
	}

	{

		// Set up the Map paths
		wxFileName fn = wxstr(savefile);
		editor.map.filename = fn.GetFullPath().mb_str(wxConvUTF8);
		editor.map.name = fn.GetFullName().mb_str(wxConvUTF8);

		if (showdialog) {
			g_gui.CreateLoadBar("Saving map...", true, "Saving");
		}

		// Perform the actual save
		IOMapOTBM mapsaver(editor.map.getVersion());
		const bool success = mapsaver.saveMap(editor.map, fn);
		const bool cancelled = showdialog && g_gui.WasLoadCancelled();

		// Check for errors...
		if (!success) {
			if (cancelled) {
				// Staged files are already discarded by SaveStaging, so the
				// rollback is instantaneous; keep the message up for it.
				if (showdialog) {
					g_gui.SetLoadText("Cancelling...");
				}
				g_gui.SetStatusText("Saving cancelled.");
			} else if (showdialog) {
				// Error path: the bar has to go before the modal error dialog.
				g_gui.DestroyLoadBar();
			}

			if (!cancelled) {
				wxString message = "Could not save the map. The previous file was left untouched.";
				const std::string& save_error = mapsaver.getSaveError();
				if (!save_error.empty()) {
					message += "\n\n" + wxstr(save_error);
				}
				DialogUtil::PopupDialog("Save failed", message, wxOK | wxICON_ERROR);
			}
		}

		if (showdialog) {
			g_gui.DestroyLoadBar();
		}

		// If failure, don't run the rest of the function
		if (!success) {
			editor.map.filename = prev_filename;
			editor.map.name = prev_name;
			editor.map.unnamed = prev_unnamed;
			editor.map.setSpawnFilename(prev_spawn);
			editor.map.setMonsterFilename(prev_monster);
			editor.map.setNpcFilename(prev_npc);
			editor.map.setHouseFilename(prev_house);
			editor.map.setZoneFilename(prev_zone);
			editor.map.setWaypointFilename(prev_waypoint);
			return false;
		}
	}

	// Keep the timestamped copies bounded when ALWAYS_MAKE_BACKUP is on. A
	// failed save keeps its copies: they may be the only previous-generation
	// copy of a sidecar that had already been replaced.
	const int retention = g_settings.getInteger(Config::BACKUP_RETENTION_COUNT);
	if (retention > 0) {
		for (const std::string& target : backed_up_targets) {
			MapBackupService::PruneBackups(target, static_cast<size_t>(retention));
		}
	}

	editor.map.clearChanges();
	return true;
}

void EditorPersistence::importTowns(Editor& editor, Map& imported_map, const Position& offset, ImportType house_import_type, std::unordered_map<uint32_t, uint32_t>& town_id_map) {
	if (house_import_type == IMPORT_DONT) {
		return;
	}

	for (auto tit = imported_map.towns.begin(); tit != imported_map.towns.end();) {
		Town* imported_town = tit->second.get();
		Town* current_town = editor.map.towns.getTown(imported_town->getID());

		Position oldexit = imported_town->getTemplePosition();
		Position newexit = oldexit + offset;

		bool skip = false;
		switch (house_import_type) {
			case IMPORT_MERGE: {
				town_id_map[imported_town->getID()] = imported_town->getID();
				if (current_town) {
					skip = true;
				}
				break;
			}
			case IMPORT_SMART_MERGE: {
				if (current_town) {
					// Compare and insert/merge depending on parameters
					if (current_town->getName() == imported_town->getName() && current_town->getID() == imported_town->getID()) {
						// Just add to map
						town_id_map[imported_town->getID()] = current_town->getID();
						skip = true;
					} else {
						// Conflict! Find a new id and replace old
						uint32_t old_id = imported_town->getID();
						uint32_t new_id = editor.map.towns.getEmptyID();
						imported_town->setID(new_id);
						town_id_map[old_id] = new_id;
					}
				} else {
					town_id_map[imported_town->getID()] = imported_town->getID();
				}
				break;
			}
			case IMPORT_INSERT: {
				// Find a new id and replace old
				uint32_t old_id = imported_town->getID();
				uint32_t new_id = editor.map.towns.getEmptyID();
				imported_town->setID(new_id);
				town_id_map[old_id] = new_id;
				break;
			}
			case IMPORT_DONT: {
				skip = true;
				break;
			}
		}

		if (skip) {
			++tit;
			continue;
		}

		if (newexit.isValid()) {
			imported_town->setTemplePosition(newexit);
			editor.map.getOrCreateTile(newexit)->getLocation()->increaseTownCount();
		}

		uint32_t town_id = imported_town->getID();
		if (!editor.map.towns.addTown(std::move(tit->second))) {
			spdlog::warn("Failed to add town {} during import (duplicate ID)", town_id);
		}

		tit = imported_map.towns.erase(tit);
	}
}

void EditorPersistence::importHouses(Editor& editor, Map& imported_map, const Position& offset, ImportType house_import_type, const std::unordered_map<uint32_t, uint32_t>& town_id_map, std::unordered_map<uint32_t, uint32_t>& house_id_map) {
	if (house_import_type == IMPORT_DONT) {
		return;
	}

	for (auto hit = imported_map.houses.begin(); hit != imported_map.houses.end();) {
		House* imported_house = hit->second.get();
		House* current_house = editor.map.houses.getHouse(imported_house->getID());

		if (auto it = town_id_map.find(imported_house->townid); it != town_id_map.end()) {
			imported_house->townid = it->second;
		} else {
			imported_house->townid = 0;
		}

		Position oldexit = imported_house->getExit();
		imported_house->setExit(nullptr, Position()); // Reset it

		bool skip = false;
		switch (house_import_type) {
			case IMPORT_MERGE: {
				house_id_map[imported_house->getID()] = imported_house->getID();
				if (current_house) {
					skip = true;
					Position newexit = oldexit + offset;
					if (newexit.isValid()) {
						current_house->setExit(&editor.map, newexit);
					}
				}
				break;
			}
			case IMPORT_SMART_MERGE: {
				if (current_house) {
					// Compare and insert/merge depending on parameters
					if (current_house->name == imported_house->name && current_house->townid == imported_house->townid) {
						// Just add to map
						house_id_map[imported_house->getID()] = current_house->getID();
						skip = true;
						Position newexit = oldexit + offset;
						if (newexit.isValid()) {
							current_house->setExit(&editor.map, newexit);
						}
					} else {
						// Conflict! Find a newd id and replace old
						uint32_t new_id = editor.map.houses.getEmptyID();
						house_id_map[imported_house->getID()] = new_id;
						imported_house->setID(new_id);
					}
				} else {
				}
				break;
			}
			case IMPORT_INSERT: {
				// Find a newd id and replace old
				uint32_t new_id = editor.map.houses.getEmptyID();
				house_id_map[imported_house->getID()] = new_id;
				imported_house->setID(new_id);
				break;
			}
			default:
				break;
		}

		if (skip) {
			++hit;
			continue;
		}

		Position newexit = oldexit + offset;
		if (newexit.isValid()) {
			imported_house->setExit(&editor.map, newexit);
		}
		uint32_t house_id = imported_house->getID();
		if (!editor.map.houses.addHouse(std::move(hit->second))) {
			spdlog::warn("Failed to add house {} during import (duplicate ID)", house_id);
		}

		hit = imported_map.houses.erase(hit);
	}
}

void EditorPersistence::importSpawns(Editor& editor, Map& imported_map, const Position& offset, ImportType spawn_import_type, std::map<Position, std::unique_ptr<Spawn>>& spawn_map) {
	if (spawn_import_type == IMPORT_DONT) {
		return;
	}

	for (auto siter = imported_map.spawns.begin(); siter != imported_map.spawns.end();) {
		Position old_spawn_pos = *siter;
		Position new_spawn_pos = *siter + offset;
		bool skip = false;

		switch (spawn_import_type) {
			case IMPORT_SMART_MERGE:
			case IMPORT_INSERT:
			case IMPORT_MERGE: {
				Tile* imported_tile = imported_map.getTile(old_spawn_pos);
				if (imported_tile) {
					ASSERT(imported_tile->spawn);
					spawn_map[new_spawn_pos] = std::move(imported_tile->spawn);
				}
				break;
			}
			case IMPORT_DONT: {
				skip = true;
				break;
			}
		}

		if (skip) {
			++siter;
		} else {
			Tile* imported_tile = imported_map.getTile(old_spawn_pos);
			if (imported_tile) {
				siter = imported_map.spawns.erase(siter);
			} else {
				++siter;
			}
		}
	}
}

bool EditorPersistence::importMap(Editor& editor, FileName filename, int import_x_offset, int import_y_offset, ImportType house_import_type, ImportType spawn_import_type) {
	editor.selection.clear();
	editor.actionQueue->clear();

	Map imported_map;
	bool loaded = imported_map.open(std::string(filename.GetFullPath().utf8_str()));

	if (!loaded) {
		DialogUtil::PopupDialog("Error", "Error loading map!\n" + imported_map.getError(), wxOK | wxICON_INFORMATION);
		return false;
	}
	DialogUtil::ListDialog("Warning", imported_map.getWarnings());

	Position offset(import_x_offset, import_y_offset, 0);

	g_gui.CreateLoadBar("Merging maps...");

	std::unordered_map<uint32_t, uint32_t> town_id_map;
	town_id_map.reserve(imported_map.towns.count());
	std::unordered_map<uint32_t, uint32_t> house_id_map;
	house_id_map.reserve(imported_map.houses.count());

	importTowns(editor, imported_map, offset, house_import_type, town_id_map);
	importHouses(editor, imported_map, offset, house_import_type, town_id_map, house_id_map);

	std::unordered_map<uint16_t, uint16_t> zone_id_map;
	if (editor.map.getVersion().otbm == MAP_OTBM_5 && imported_map.getVersion().otbm == MAP_OTBM_5) {
		zone_id_map.reserve(imported_map.zones.size());
		for (const auto& imported_zone : imported_map.zones) {
			if (const auto* existing = editor.map.findZone(imported_zone.name)) {
				zone_id_map[imported_zone.id] = existing->id;
			} else {
				const uint16_t new_id = editor.map.addZone(imported_zone.name);
				if (new_id != 0) {
					zone_id_map[imported_zone.id] = new_id;
				}
			}
		}
	}

	std::map<Position, std::unique_ptr<Spawn>> spawn_map;
	importSpawns(editor, imported_map, offset, spawn_import_type, spawn_map);

	// Plain merge of waypoints, very simple! :)
	for (auto& [name, waypoint] : imported_map.waypoints) {
		waypoint->pos += offset;
		editor.map.waypoints.addWaypoint(std::move(waypoint));
	}
	imported_map.waypoints.waypoints.clear();

	uint64_t tiles_merged = 0;
	uint64_t tiles_to_import = imported_map.getTileCount();

	bool resizemap = false;
	bool resize_asked = false;
	int newsize_x = editor.map.getWidth();
	int newsize_y = editor.map.getHeight();
	int discarded_tiles = 0;

	for (MapIterator mit = imported_map.begin(); mit != imported_map.end(); ++mit) {
		if (tiles_merged % 8092 == 0) {
			g_gui.SetLoadDone(static_cast<int>(100.0 * static_cast<double>(tiles_merged) / static_cast<double>(tiles_to_import)));
		}
		++tiles_merged;

		Tile* import_tile = mit->get();
		Position new_pos = import_tile->getPosition() + offset;
		if (!new_pos.isValid()) {
			++discarded_tiles;
			continue;
		}

		if (!resizemap && (new_pos.x > editor.map.getWidth() || new_pos.y > editor.map.getHeight())) {
			if (resize_asked) {
				++discarded_tiles;
				continue;
			}
			
			resize_asked = true;
			int ret = DialogUtil::PopupDialog("Collision", "The imported tiles are outside the current map scope. Do you want to resize the map? (Else additional tiles will be removed)", wxYES | wxNO);
			if (ret == wxID_YES) {
				// ...
				resizemap = true;
			} else {
				++discarded_tiles;
				continue;
			}
		}

		newsize_x = std::max(newsize_x, int(new_pos.x));
		newsize_y = std::max(newsize_y, int(new_pos.y));

		std::unique_ptr<Tile> moved_tile = imported_map.setTile(import_tile->getPosition(), nullptr);
		TileLocation* location = editor.map.createTileL(new_pos);

		// Check if we should update any houses
		uint32_t new_houseid = 0;
		if (auto it = house_id_map.find(import_tile->getHouseID()); it != house_id_map.end()) {
			new_houseid = it->second;
		}

		House* house = editor.map.houses.getHouse(new_houseid);
		if (import_tile->isHouseTile() && house_import_type != IMPORT_DONT && house) {
			// We need to notify houses of the tile moving
			house->removeTile(import_tile);
			import_tile->setLocation(location);
			house->addTile(import_tile);
		} else {
			import_tile->setLocation(location);
		}

		if (offset != Position(0, 0, 0)) {
			for (auto& item : import_tile->items) {
				if (Teleport* teleport = dynamic_cast<Teleport*>(item.get())) {
					teleport->setDestination(teleport->getDestination() + offset);
				}
			}
		}

		Tile* old_tile = editor.map.getTile(new_pos);
		if (old_tile) {
			editor.map.removeSpawn(old_tile);
		}

		import_tile->spawn.reset();

		if (editor.map.getVersion().otbm == MAP_OTBM_5) {
			if (import_tile->hasZones()) {
				std::vector<uint16_t> remapped_zones;
				for (const uint16_t zid : import_tile->getZoneIds()) {
					if (auto it = zone_id_map.find(zid); it != zone_id_map.end()) {
						remapped_zones.push_back(it->second);
					}
				}
				std::sort(remapped_zones.begin(), remapped_zones.end());
				const auto last = std::unique(remapped_zones.begin(), remapped_zones.end());
				remapped_zones.erase(last, remapped_zones.end());
				import_tile->setZoneIds(remapped_zones);
			}
		} else if (import_tile->hasZones()) {
			import_tile->setZoneIds({});
		}

		(void)editor.map.setTile(new_pos, std::move(moved_tile));
	}

	for (auto& spawn_entry : spawn_map) {
		Position pos = spawn_entry.first;
		TileLocation* location = editor.map.createTileL(pos);
		Tile* tile = location->get();
		if (!tile) {
			tile = editor.map.createTile(pos.x, pos.y, pos.z);
		} else if (tile->spawn) {
			editor.map.removeSpawn(tile);
			tile->spawn.reset();
		}
		tile->spawn = std::move(spawn_entry.second);

		editor.map.addSpawn(tile);
	}

	if (editor.map.getVersion().otbm == MAP_OTBM_5) {
		editor.map.rebuildZoneIndex();
	}

	g_gui.DestroyLoadBar();

	editor.map.setWidth(newsize_x);
	editor.map.setHeight(newsize_y);
	DialogUtil::PopupDialog("Success", "Map imported successfully, " + i2ws(discarded_tiles) + " tiles were discarded as invalid.", wxOK);

	g_gui.RefreshPalettes();
	g_gui.FitViewToMap();

	return true;
}
bool EditorPersistence::importMiniMap(Editor& editor, FileName filename, int import, int import_x_offset, int import_y_offset, int import_z_offset) {
	return false;
}
