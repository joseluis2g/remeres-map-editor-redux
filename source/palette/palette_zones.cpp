//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////

#include "app/main.h"

#include "palette/palette_zones.h"

#include "brushes/managers/brush_manager.h"
#include "brushes/zone/zone_brush.h"
#include "editor/editor.h"
#include "editor/action_queue.h"
#include "map/map.h"
#include "ui/gui.h"
#include "util/image_manager.h"

#include <wx/textdlg.h>

#include <wx/menu.h>

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <ranges>
#include <span>

ZonePalettePanel::ZonePalettePanel(wxWindow* parent, wxWindowID id) :
	PalettePanel(parent, id) {
	auto* sidesizer = newd wxStaticBoxSizer(wxVERTICAL, this, "Zones");
	wxWindow* box = sidesizer->GetStaticBox();

	zone_list = newd wxListCtrl(box, PALETTE_ZONE_LISTBOX, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_SINGLE_SEL);
	zone_list->InsertColumn(0, "Id", wxLIST_FORMAT_RIGHT, 50);
	zone_list->InsertColumn(1, "Name", wxLIST_FORMAT_LEFT, 150);
	zone_list->InsertColumn(2, "Tiles", wxLIST_FORMAT_RIGHT, 70);
	sidesizer->Add(zone_list, 1, wxEXPAND);

	auto* buttons = newd wxBoxSizer(wxHORIZONTAL);
	add_button = newd wxButton(box, PALETTE_ZONE_ADD, "Add");
	add_button->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_PLUS, wxSize(16, 16)));
	rename_button = newd wxButton(box, PALETTE_ZONE_RENAME, "Rename");
	rename_button->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_PEN, wxSize(16, 16)));
	remove_button = newd wxButton(box, PALETTE_ZONE_REMOVE, "Remove");
	remove_button->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_MINUS, wxSize(16, 16)));
	buttons->Add(add_button, 1, wxEXPAND);
	buttons->Add(rename_button, 1, wxEXPAND);
	buttons->Add(remove_button, 1, wxEXPAND);
	sidesizer->Add(buttons, 0, wxEXPAND);

	SetSizerAndFit(sidesizer);

	Bind(wxEVT_LIST_ITEM_SELECTED, &ZonePalettePanel::OnSelectZone, this, PALETTE_ZONE_LISTBOX);
	Bind(wxEVT_LIST_ITEM_ACTIVATED, &ZonePalettePanel::OnActivateZone, this, PALETTE_ZONE_LISTBOX);
	Bind(wxEVT_LIST_ITEM_RIGHT_CLICK, &ZonePalettePanel::OnZoneContextMenu, this, PALETTE_ZONE_LISTBOX);
	Bind(wxEVT_BUTTON, &ZonePalettePanel::OnClickAdd, this, PALETTE_ZONE_ADD);
	Bind(wxEVT_BUTTON, &ZonePalettePanel::OnClickRename, this, PALETTE_ZONE_RENAME);
	Bind(wxEVT_BUTTON, &ZonePalettePanel::OnClickRemove, this, PALETTE_ZONE_REMOVE);
	Bind(wxEVT_MENU, &ZonePalettePanel::OnGoToZone, this, PALETTE_ZONE_GOTO);
	Bind(wxEVT_MENU, &ZonePalettePanel::OnClickRename, this, PALETTE_ZONE_RENAME);
	Bind(wxEVT_MENU, &ZonePalettePanel::OnClickRemove, this, PALETTE_ZONE_REMOVE);
}



wxString ZonePalettePanel::GetName() const {
	return "Zone";
}

void ZonePalettePanel::SetMap(Map* m) {
	map = m;
	OnUpdate();
}

bool ZonePalettePanel::supportsZones() const {
	return map && map->getVersion().otbm == MAP_OTBM_5;
}

uint16_t ZonePalettePanel::selectedZoneId() const {
	return selectedRow().zone;
}

ZonePalettePanel::RowRef ZonePalettePanel::selectedRow() const {
	const long item = zone_list->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
	if (item < 0 || static_cast<size_t>(item) >= rows_.size()) {
		return {};
	}
	return rows_[static_cast<size_t>(item)];
}

Brush* ZonePalettePanel::GetSelectedBrush() const {
	const uint16_t id = supportsZones() ? selectedZoneId() : 0;
	g_brush_manager.zone_brush->setZone(id);
	return id != 0 ? g_brush_manager.zone_brush : nullptr;
}

bool ZonePalettePanel::SelectBrush(const Brush* whatbrush) {
	return whatbrush == g_brush_manager.zone_brush;
}

void ZonePalettePanel::OnSwitchIn() {
	PalettePanel::OnSwitchIn();
	OnUpdate();
}

void ZonePalettePanel::OnUpdate() {
	const uint16_t keep = g_brush_manager.zone_brush ? g_brush_manager.zone_brush->getZone() : 0;
	const bool enabled = supportsZones();
	const RowRef prev_selected = selectedRow();

	refreshing = true;
	zone_list->Freeze();
	zone_list->DeleteAllItems();
	rows_.clear();
	if (enabled) {
		for (const auto& zone : map->zones) {
			const size_t total_tiles = map->getZoneTilePositions(zone.id).size();
			const long item = zone_list->InsertItem(zone_list->GetItemCount(), wxString::Format("%u", zone.id));
			zone_list->SetItem(item, 1, wxstr(zone.name));
			zone_list->SetItem(item, 2, wxString::Format("%zu", total_tiles));
			rows_.push_back({ zone.id, -1 });

			bool item_selected = false;
			if (prev_selected.zone == zone.id && prev_selected.cluster == -1) {
				zone_list->SetItemState(item, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
				item_selected = true;
			}

			// Detached regions of the same zone as sub-rows so each region can
			// be jumped to individually (8-connected clusters from ZoneIndex).
			const auto& clusters = map->getZoneClusters(zone.id);
			for (size_t ci = 0; ci < clusters.size(); ++ci) {
				const long region = zone_list->InsertItem(zone_list->GetItemCount(), wxEmptyString);
				zone_list->SetItem(region, 1, wxstr(std::format("\u21B3 Region {} \u00B7 {} tiles", ci + 1, clusters[ci].tile_count)));
				zone_list->SetItem(region, 2, wxString::Format("%u", clusters[ci].tile_count));
				rows_.push_back({ zone.id, static_cast<int>(ci) });

				if (prev_selected.zone == zone.id && prev_selected.cluster == static_cast<int>(ci)) {
					zone_list->SetItemState(region, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
					item_selected = true;
				}
			}

			if (!item_selected && zone.id == keep && prev_selected.zone == 0) {
				zone_list->SetItemState(item, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
			}
		}
	}
	zone_list->Thaw();
	refreshing = false;

	zone_list->Enable(enabled);
	add_button->Enable(enabled);
	rename_button->Enable(enabled);
	remove_button->Enable(enabled);
	zone_list->SetToolTip(enabled || !map ? wxString() : wxString("Zones require an OTBM 5 map (Canary / Crystal Server)."));
}

void ZonePalettePanel::OnSelectZone(wxListEvent& /*event*/) {
	if (!refreshing) {
		g_gui.SelectBrush();
	}
}

void ZonePalettePanel::OnActivateZone(wxListEvent& /*event*/) {
	wxCommandEvent unused;
	OnGoToZone(unused);
}

void ZonePalettePanel::OnZoneContextMenu(wxListEvent& event) {
	if (!supportsZones() || event.GetIndex() < 0) {
		return;
	}
	zone_list->SetItemState(event.GetIndex(), wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);

	wxMenu menu;
	menu.Append(PALETTE_ZONE_GOTO, "Go to zone (double-click)")->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_MAP_PIN, wxSize(16, 16)));
	menu.AppendSeparator();
	menu.Append(PALETTE_ZONE_RENAME, "Rename...")->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_PEN, wxSize(16, 16)));
	menu.Append(PALETTE_ZONE_REMOVE, "Remove...")->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_MINUS, wxSize(16, 16)));
	PopupMenu(&menu);
}

void ZonePalettePanel::OnGoToZone(wxCommandEvent& /*event*/) {
	const RowRef row = supportsZones() ? selectedRow() : RowRef{};
	if (row.zone == 0) {
		return;
	}
	wxBusyCursor busy;
	const auto& clusters = map->getZoneClusters(row.zone);
	if (!clusters.empty()) {
		if (row.cluster >= 0 && static_cast<size_t>(row.cluster) < clusters.size()) {
			const auto& region = clusters[static_cast<size_t>(row.cluster)];
			g_gui.SetScreenCenterPosition(region.centroid_pos);
			g_gui.SetStatusText(wxstr(std::format("Zone {} region {}/{}: {} tiles", row.zone, row.cluster + 1, clusters.size(), region.tile_count)));
		} else {
			const auto it = std::ranges::max_element(clusters, {}, &ZoneCluster::tile_count);
			g_gui.SetScreenCenterPosition(it->centroid_pos);
			const size_t total_tiles = map->getZoneTilePositions(row.zone).size();
			g_gui.SetStatusText(wxstr(std::format("Zone {}: {} tiles across {} region(s)", row.zone, total_tiles, clusters.size())));
		}
	} else {
		g_gui.SetStatusText("This zone has no tiles yet.");
	}
}

void ZonePalettePanel::OnClickAdd(wxCommandEvent& /*event*/) {
	if (!supportsZones()) {
		return;
	}
	const std::string name = nstr(wxGetTextFromUser("Zone name:", "Add Zone", wxEmptyString, this).Trim().Trim(false));
	if (name.empty()) {
		return;
	}
	const uint16_t id = map->addZone(name);
	if (id == 0) {
		g_gui.SetStatusText("A zone with this name already exists.");
		return;
	}
	g_brush_manager.zone_brush->setZone(id);
	OnUpdate();
	g_gui.SelectBrush();
}

void ZonePalettePanel::OnClickRename(wxCommandEvent& /*event*/) {
	const uint16_t id = selectedZoneId();
	const Map::Zone* zone = supportsZones() && id != 0 ? map->findZone(id) : nullptr;
	if (!zone) {
		return;
	}
	const std::string name = nstr(wxGetTextFromUser("Zone name:", "Rename Zone", wxstr(zone->name), this).Trim().Trim(false));
	if (name.empty() || name == zone->name) {
		return;
	}
	if (!map->renameZone(id, name)) {
		g_gui.SetStatusText("A zone with this name already exists.");
		return;
	}
	OnUpdate();
}

void ZonePalettePanel::OnClickRemove(wxCommandEvent& /*event*/) {
	const uint16_t id = selectedZoneId();
	const Map::Zone* zone = supportsZones() && id != 0 ? map->findZone(id) : nullptr;
	if (!zone) {
		return;
	}
	const wxString question = wxstr(std::format("Remove zone \"{}\" (id {}) and clear it from every tile?\nThis cannot be undone.", zone->name, id));
	if (wxMessageBox(question, "Remove Zone", wxYES_NO | wxICON_WARNING, this) != wxYES) {
		return;
	}
	map->removeZone(id);
	// Zone removal is not an undoable action. Clearing history keeps a later
	// Ctrl+Z from restoring tiles that still reference the now-undefined id,
	// which would leave orphan zone ids in the map and the saved OTBM.
	if (Editor* editor = g_gui.GetCurrentEditor()) {
		editor->actionQueue->clear();
	}
	g_brush_manager.zone_brush->setZone(0);
	OnUpdate();
	g_gui.SelectBrush();
	g_gui.RefreshView();
}
