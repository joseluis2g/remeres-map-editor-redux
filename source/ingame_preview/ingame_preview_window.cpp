#include <iostream>
#include "ingame_preview/ingame_preview_window.h"
#include "ingame_preview/ingame_preview_canvas.h"
#include "ui/dialogs/outfit_chooser_dialog.h"
#include "ui/controls/outfit_color_palette.h"
#include "game/preview_preferences.h"
#include "util/image_manager.h"

#include "editor/editor.h"
#include "ui/gui.h"
#include "rendering/ui/map_display.h"
#include "rendering/core/light_defaults.h"
#include <cmath>
#include <filesystem>
#include <wx/tglbtn.h>

#ifdef RME_WITH_LUA
#include "server/app/emulator_session.h"
#include "lua/lua_script_manager.h"
#endif

namespace IngamePreview {

	enum {
		ID_FOLLOW_SELECTION = 10001,
		ID_ENABLE_LIGHTING,
		ID_CHOOSE_OUTFIT,
		ID_AMBIENT_SLIDER,
		ID_INTENSITY_SLIDER,
		ID_SERVER_COLOR_BUTTON,
		ID_VIEWPORT_W_UP,
		ID_VIEWPORT_W_DOWN,
		ID_VIEWPORT_H_UP,
		ID_VIEWPORT_H_DOWN,
		ID_TOGGLE_EMULATE,
		ID_SERVER_RELOAD,
		ID_SERVER_SPAWN,
		ID_SERVER_USE,
		ID_SERVER_SCRIPTS,
		ID_SERVER_RUN,
		ID_UPDATE_TIMER
	};

	IngamePreviewWindow::IngamePreviewWindow(wxWindow* parent) :
		wxPanel(parent, wxID_ANY),
		update_timer(this, ID_UPDATE_TIMER),
		follow_selection(true),
		server_light_color(static_cast<uint8_t>(g_gui.GetServerLightColor())) {

		// Load initial preferences
		g_preview_preferences.load();
		preview_outfit = g_preview_preferences.getOutfit();
		current_name = wxString::FromUTF8(g_preview_preferences.getName());
		current_speed = g_preview_preferences.getSpeed();

		// Bind Events
		Bind(wxEVT_TIMER, &IngamePreviewWindow::OnUpdateTimer, this, ID_UPDATE_TIMER);
		Bind(wxEVT_TOGGLEBUTTON, &IngamePreviewWindow::OnToggleFollow, this, ID_FOLLOW_SELECTION);
		Bind(wxEVT_TOGGLEBUTTON, &IngamePreviewWindow::OnToggleLighting, this, ID_ENABLE_LIGHTING);
		Bind(wxEVT_SLIDER, &IngamePreviewWindow::OnClientBrightnessSlider, this, ID_AMBIENT_SLIDER);
		Bind(wxEVT_SLIDER, &IngamePreviewWindow::OnIntensitySlider, this, ID_INTENSITY_SLIDER);
		Bind(wxEVT_BUTTON, &IngamePreviewWindow::OnChooseServerColor, this, ID_SERVER_COLOR_BUTTON);
		Bind(wxEVT_BUTTON, &IngamePreviewWindow::OnViewportWidthUp, this, ID_VIEWPORT_W_UP);
		Bind(wxEVT_BUTTON, &IngamePreviewWindow::OnViewportWidthDown, this, ID_VIEWPORT_W_DOWN);
		Bind(wxEVT_BUTTON, &IngamePreviewWindow::OnViewportHeightUp, this, ID_VIEWPORT_H_UP);
		Bind(wxEVT_BUTTON, &IngamePreviewWindow::OnViewportHeightDown, this, ID_VIEWPORT_H_DOWN);
		Bind(wxEVT_BUTTON, &IngamePreviewWindow::OnChooseOutfit, this, ID_CHOOSE_OUTFIT);
#ifdef RME_WITH_LUA
		Bind(wxEVT_TOGGLEBUTTON, &IngamePreviewWindow::OnToggleEmulate, this, ID_TOGGLE_EMULATE);
		Bind(wxEVT_BUTTON, &IngamePreviewWindow::OnReloadServerScripts, this, ID_SERVER_RELOAD);
		Bind(wxEVT_BUTTON, &IngamePreviewWindow::OnSpawnMonster, this, ID_SERVER_SPAWN);
		Bind(wxEVT_BUTTON, &IngamePreviewWindow::OnUseExample, this, ID_SERVER_USE);
		Bind(wxEVT_BUTTON, &IngamePreviewWindow::OnOpenServerScripts, this, ID_SERVER_SCRIPTS);
		Bind(wxEVT_BUTTON, &IngamePreviewWindow::OnRunServerInput, this, ID_SERVER_RUN);
		if (server_input) {
			server_input->Bind(wxEVT_TEXT_ENTER, &IngamePreviewWindow::OnRunServerInput, this);
		}
#endif

		wxBoxSizer* main_sizer = new wxBoxSizer(wxVERTICAL);

		// Single Toolbar
		wxBoxSizer* toolbar_sizer = new wxBoxSizer(wxHORIZONTAL);

		// Toggles
		follow_btn = new wxToggleButton(this, ID_FOLLOW_SELECTION, "", wxDefaultPosition, wxSize(28, 24));
		follow_btn->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_LOCATION, wxSize(16, 16), wxColour(76, 175, 80)));
		follow_btn->SetValue(true);
		follow_btn->SetToolTip("Follow Selection / Camera");
		toolbar_sizer->Add(follow_btn, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);

		lighting_btn = new wxToggleButton(this, ID_ENABLE_LIGHTING, "", wxDefaultPosition, wxSize(28, 24));
		lighting_btn->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_SUNNY, wxSize(16, 16), wxColour(255, 235, 59)));
		lighting_btn->SetValue(false);
		lighting_btn->SetToolTip("Toggle Lighting");
		toolbar_sizer->Add(lighting_btn, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);

		outfit_btn = new wxButton(this, ID_CHOOSE_OUTFIT, "", wxDefaultPosition, wxSize(28, 24));
		outfit_btn->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_ACCOUNT, wxSize(16, 16), wxColour(96, 125, 139)));
		outfit_btn->SetToolTip("Change Preview Creature Outfit");
		toolbar_sizer->Add(outfit_btn, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);

		// Sliders
		const int initial_brightness = static_cast<int>(std::lround(g_gui.GetAmbientLightLevel() * 100.0f));
		ambient_slider = new wxSlider(this, ID_AMBIENT_SLIDER, initial_brightness, 0, 100, wxDefaultPosition, wxSize(60, -1));
		ambient_slider->SetToolTip("Client Light: minimum ambient light percentage");
		toolbar_sizer->Add(ambient_slider, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);

		intensity_slider = new wxSlider(this, ID_INTENSITY_SLIDER, g_gui.GetLightIntensity(), 0, 255, wxDefaultPosition, wxSize(60, -1));
		intensity_slider->SetToolTip("Server Light: world light intensity received from the server");
		toolbar_sizer->Add(intensity_slider, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);

		server_color_button = new wxButton(this, ID_SERVER_COLOR_BUTTON, "", wxDefaultPosition, wxSize(40, 24));
		server_color_button->SetToolTip("Server Color: world light color from the Tibia 8-bit palette");
		UpdateServerColorButton();
		toolbar_sizer->Add(server_color_button, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);

		// Spacer
		toolbar_sizer->AddSpacer(4);
		toolbar_sizer->Add(new wxStaticText(this, wxID_ANY, "|"), 0, wxALL | wxALIGN_CENTER_VERTICAL, 2);
		toolbar_sizer->AddSpacer(4);

		// Viewport Controls
		// Width
		viewport_w_down = new wxButton(this, ID_VIEWPORT_W_DOWN, "", wxDefaultPosition, wxSize(24, 24));
		viewport_w_down->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_MINUS, wxSize(16, 16), wxColour(0, 150, 136)));
		toolbar_sizer->Add(viewport_w_down, 0, wxALL | wxALIGN_CENTER_VERTICAL, 0);

		viewport_x_text = new wxTextCtrl(this, wxID_ANY, "15", wxDefaultPosition, wxSize(30, -1), wxTE_READONLY | wxTE_CENTER);
		toolbar_sizer->Add(viewport_x_text, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);

		viewport_w_up = new wxButton(this, ID_VIEWPORT_W_UP, "", wxDefaultPosition, wxSize(24, 24));
		viewport_w_up->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_PLUS, wxSize(16, 16), wxColour(0, 150, 136)));
		toolbar_sizer->Add(viewport_w_up, 0, wxALL | wxALIGN_CENTER_VERTICAL, 0);

		toolbar_sizer->Add(new wxStaticText(this, wxID_ANY, "x"), 0, wxALL | wxALIGN_CENTER_VERTICAL, 2);

		// Height
		viewport_h_down = new wxButton(this, ID_VIEWPORT_H_DOWN, "", wxDefaultPosition, wxSize(24, 24));
		viewport_h_down->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_MINUS, wxSize(16, 16), wxColour(0, 150, 136)));
		toolbar_sizer->Add(viewport_h_down, 0, wxALL | wxALIGN_CENTER_VERTICAL, 0);

		viewport_y_text = new wxTextCtrl(this, wxID_ANY, "11", wxDefaultPosition, wxSize(30, -1), wxTE_READONLY | wxTE_CENTER);
		toolbar_sizer->Add(viewport_y_text, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);

		viewport_h_up = new wxButton(this, ID_VIEWPORT_H_UP, "", wxDefaultPosition, wxSize(24, 24));
		viewport_h_up->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_PLUS, wxSize(16, 16), wxColour(0, 150, 136)));
		toolbar_sizer->Add(viewport_h_up, 0, wxALL | wxALIGN_CENTER_VERTICAL, 0);

#ifdef RME_WITH_LUA
		toolbar_sizer->AddSpacer(4);
		toolbar_sizer->Add(new wxStaticText(this, wxID_ANY, "|"), 0, wxALL | wxALIGN_CENTER_VERTICAL, 2);

		emulate_btn = new wxToggleButton(this, ID_TOGGLE_EMULATE, "Emulate", wxDefaultPosition, wxSize(-1, 24));
		emulate_btn->SetToolTip("Emulate a game server: invincible lvl 100 player plus server scripts");
		toolbar_sizer->Add(emulate_btn, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);

		server_reload_btn = new wxButton(this, ID_SERVER_RELOAD, "Reload", wxDefaultPosition, wxSize(-1, 24));
		server_reload_btn->SetToolTip("Reload the server scripts");
		toolbar_sizer->Add(server_reload_btn, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);

		server_spawn_btn = new wxButton(this, ID_SERVER_SPAWN, "Spawn", wxDefaultPosition, wxSize(-1, 24));
		server_spawn_btn->SetToolTip("Spawn a monster next to the player");
		toolbar_sizer->Add(server_spawn_btn, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);

		server_use_btn = new wxButton(this, ID_SERVER_USE, "Use", wxDefaultPosition, wxSize(-1, 24));
		server_use_btn->SetToolTip("Trigger the example action: use item 2554");
		toolbar_sizer->Add(server_use_btn, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);

		server_scripts_btn = new wxButton(this, ID_SERVER_SCRIPTS, "Scripts", wxDefaultPosition, wxSize(-1, 24));
		server_scripts_btn->SetToolTip("Open the server-scripts folder");
		toolbar_sizer->Add(server_scripts_btn, 0, wxALL | wxALIGN_CENTER_VERTICAL, 1);
#endif

		main_sizer->Add(toolbar_sizer, 0, wxEXPAND | wxALL, 2);

		// Canvas
		canvas = new IngamePreviewCanvas(this);
		main_sizer->Add(canvas, 1, wxEXPAND);

#ifdef RME_WITH_LUA
		auto* input_sizer = new wxBoxSizer(wxHORIZONTAL);
		server_input = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
		server_input->SetHint("Run Lua, or  !cmd / /cmd  to talk");
		input_sizer->Add(server_input, 1, wxALIGN_CENTER_VERTICAL);
		server_run_btn = new wxButton(this, ID_SERVER_RUN, "Run");
		input_sizer->Add(server_run_btn, 0, wxLEFT, 2);
		main_sizer->Add(input_sizer, 0, wxEXPAND | wxALL, 2);

		server_console = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(-1, 90), wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2);
		server_console->SetFont(wxFontInfo(8).Family(wxFONTFAMILY_TELETYPE));
		main_sizer->Add(server_console, 0, wxEXPAND | wxALL, 2);
#endif

		// Sync UI State to Canvas
		canvas->SetLightingEnabled(lighting_btn->GetValue());
		canvas->SetClientBrightness(static_cast<uint8_t>(ambient_slider->GetValue()));
		canvas->SetLightIntensity(static_cast<uint8_t>(intensity_slider->GetValue()));
		canvas->SetServerLightColor(server_light_color);
		canvas->SetPreviewOutfit(preview_outfit);
		canvas->SetName(current_name.ToStdString());
		canvas->SetSpeed(current_speed);

		SetSizer(main_sizer);

		update_timer.Start(50);
	}

	IngamePreviewWindow::~IngamePreviewWindow() {
		spdlog::debug("IngamePreviewWindow destructor started");
		spdlog::default_logger()->flush();
#ifdef RME_WITH_LUA
		if (emulator) {
			emulator->stop();
		}
#endif

		spdlog::debug("IngamePreviewWindow destructor - stopping update_timer");
		spdlog::default_logger()->flush();
		update_timer.Stop();

		spdlog::debug("IngamePreviewWindow destructor finished");
		// spdlog::default_logger()->flush();
	}

	void IngamePreviewWindow::OnUpdateTimer(wxTimerEvent& event) {
		UpdateState();
	}

	void IngamePreviewWindow::UpdateState() {
		if (!IsShownOnScreen()) {
			return;
		}

#ifdef RME_WITH_LUA
		if (emulator && emulator->isRunning()) {
			// The world itself is advanced by the canvas timer (repaint-paced);
			// here we only keep the camera centred on the emulated player.
			if (const Position* position = emulator->playerPosition()) {
				canvas->SetCameraPosition(*position);
			}
			return;
		}
#endif

		MapTab* tab = g_gui.GetCurrentMapTab();
		if (!tab) {
			return;
		}

		Editor* active_editor = tab->GetEditor();
		if (!active_editor) {
			return;
		}

		if (follow_selection && !canvas->IsWalking()) {
			Position target;
			// Prioritize Active Selection
			if (!active_editor->selection.empty()) {
				Position min = active_editor->selection.minPosition();
				Position max = active_editor->selection.maxPosition();
				target = Position(min.x + (max.x - min.x) / 2, min.y + (max.y - min.y) / 2, min.z);
			} else {
				// Fallback to Screen Center (Camera)
				target = tab->GetScreenCenterPosition();
			}
			canvas->SetCameraPosition(target);
		}
	}

	void IngamePreviewWindow::OnToggleFollow(wxCommandEvent& event) {
		SetFollowSelection(follow_btn->GetValue());
	}

	void IngamePreviewWindow::SetFollowSelection(bool follow) {
		follow_selection = follow;
		if (follow_selection) {
			follow_btn->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_LOCATION, wxSize(16, 16), wxColour(76, 175, 80)));
		} else {
			follow_btn->SetBitmap(IMAGE_MANAGER.GetBitmap(ICON_LOCATION, wxSize(16, 16), wxColour(158, 158, 158)));
		}
		follow_btn->SetValue(follow_selection);
	}

	void IngamePreviewWindow::OnToggleLighting(wxCommandEvent& event) {
		canvas->SetLightingEnabled(lighting_btn->GetValue());
	}

	void IngamePreviewWindow::UpdateServerColorButton() {
		server_color_button->SetBitmap(CreateLightColorSwatchBitmap(this, server_light_color, wxSize(20, 16)));
		server_color_button->SetLabel(wxEmptyString);
	}

	void IngamePreviewWindow::OnClientBrightnessSlider(wxCommandEvent& event) {
		canvas->SetClientBrightness(static_cast<uint8_t>(ambient_slider->GetValue()));
	}

	void IngamePreviewWindow::OnIntensitySlider(wxCommandEvent& event) {
		canvas->SetLightIntensity(static_cast<uint8_t>(intensity_slider->GetValue()));
	}

	void IngamePreviewWindow::OnChooseServerColor(wxCommandEvent& event) {
		LightColorPickerDialog dialog(this, server_light_color);
		if (dialog.ShowModal() != wxID_OK) {
			return;
		}

		server_light_color = static_cast<uint8_t>(dialog.GetSelectedColor());
		UpdateServerColorButton();
		canvas->SetServerLightColor(server_light_color);
	}

	void IngamePreviewWindow::OnViewportWidthUp(wxCommandEvent& event) {
		int w, h;
		canvas->GetViewportSize(w, h);
		w++;
		canvas->SetViewportSize(w, h);
		viewport_x_text->SetValue(wxString::Format("%d", w));
	}

	void IngamePreviewWindow::OnViewportWidthDown(wxCommandEvent& event) {
		int w, h;
		canvas->GetViewportSize(w, h);
		if (w > 15) {
			w--;
			canvas->SetViewportSize(w, h);
			viewport_x_text->SetValue(wxString::Format("%d", w));
		}
	}

	void IngamePreviewWindow::OnViewportHeightUp(wxCommandEvent& event) {
		int w, h;
		canvas->GetViewportSize(w, h);
		h++;
		canvas->SetViewportSize(w, h);
		viewport_y_text->SetValue(wxString::Format("%d", h));
	}

	void IngamePreviewWindow::OnViewportHeightDown(wxCommandEvent& event) {
		int w, h;
		canvas->GetViewportSize(w, h);
		if (h > 11) {
			h--;
			canvas->SetViewportSize(w, h);
			viewport_y_text->SetValue(wxString::Format("%d", h));
		}
	}

	void IngamePreviewWindow::OnChooseOutfit(wxCommandEvent& event) {
		OutfitChooserDialog dialog(this, preview_outfit);
		if (dialog.ShowModal() == wxID_OK) {
			preview_outfit = dialog.GetOutfit();
			current_name = dialog.GetName();
			current_speed = dialog.GetSpeed();

			canvas->SetPreviewOutfit(preview_outfit);
			canvas->SetName(current_name.ToStdString());
			canvas->SetSpeed(current_speed);
		}
	}

#ifdef RME_WITH_LUA
	void IngamePreviewWindow::LogServer(const std::string& message, bool is_error) {
		if (!server_console) {
			return;
		}
		wxTextAttr attr;
		attr.SetTextColour(is_error ? wxColour(220, 90, 90) : wxColour(205, 205, 205));
		server_console->SetDefaultStyle(attr);
		const wxString text = wxString::FromUTF8(message);
		server_console->AppendText(text);
		if (!text.EndsWith("\n")) {
			server_console->AppendText("\n");
		}
		server_console->ShowPosition(server_console->GetLastPosition());
	}

	void IngamePreviewWindow::OnToggleEmulate(wxCommandEvent&) {
		if (!emulate_btn) {
			return;
		}

		if (!emulate_btn->GetValue()) {
			if (emulator) {
				emulator->stop();
			}
			if (canvas) {
				canvas->SetServerWorld(nullptr, Server::INVALID_ENTITY);
				canvas->SetInputHandler(nullptr);
				canvas->SetEmulatorTick(nullptr);
				canvas->Refresh();
			}
			LogServer("Server emulator stopped.", false);
			return;
		}

		MapTab* tab = g_gui.GetCurrentMapTab();
		Editor* editor = tab ? tab->GetEditor() : nullptr;
		if (!editor) {
			emulate_btn->SetValue(false);
			LogServer("No map is open.", true);
			return;
		}

		if (!emulator) {
			emulator = std::make_unique<Server::EmulatorSession>();
		}
		emulator->scripts().setOutputCallback([this](const std::string& message, bool is_error) {
			if (wxThread::IsMain()) {
				LogServer(message, is_error);
				return;
			}
			wxTheApp->CallAfter([this, message, is_error]() { LogServer(message, is_error); });
		});

		const Position spawn = canvas->GetCameraPosition();
		const std::filesystem::path server_scripts = std::filesystem::path(g_luaScripts.getScriptsDirectory()).parent_path() / "server-scripts";
		const std::string scripts_dir = server_scripts.string();
		if (!emulator->start(&editor->map, spawn, scripts_dir, current_name.ToStdString())) {
			emulate_btn->SetValue(false);
			LogServer("Failed to start the server emulator.", true);
			return;
		}

		server_scripts_dir = scripts_dir;
		canvas->SetServerWorld(&emulator->world(), emulator->player());
		canvas->SetInputHandler([this](Direction dir, bool ctrl) -> bool {
			if (!emulator || !emulator->isRunning()) {
				return false;
			}
			const Server::Direction server_dir = static_cast<Server::Direction>(static_cast<uint8_t>(dir));
			if (ctrl) {
				emulator->turn(server_dir);
			} else {
				emulator->walk(server_dir);
			}
			return true;
		});
		// Advance the world from the canvas repaint timer so movement is paced by
		// the preview itself.
		canvas->SetEmulatorTick([this](uint64_t delta_ms) {
			if (emulator && emulator->isRunning()) {
				emulator->update(delta_ms);
			}
		});
		LogServer("Server emulator started (scripts: " + scripts_dir + ").", false);
		canvas->Refresh();
	}

	void IngamePreviewWindow::OnReloadServerScripts(wxCommandEvent&) {
		if (!emulator || !emulator->isRunning()) {
			LogServer("Start the emulator first.", true);
			return;
		}
		if (emulator->reloadScripts()) {
			LogServer("Server scripts reloaded.", false);
		} else {
			LogServer("Reload failed: " + emulator->scripts().getLastError(), true);
		}
	}

	void IngamePreviewWindow::OnSpawnMonster(wxCommandEvent&) {
		if (!emulator || !emulator->isRunning()) {
			LogServer("Start the emulator first.", true);
			return;
		}
		const Position* player = emulator->playerPosition();
		if (!player) {
			return;
		}
		emulator->spawnMonster("Rat", Position(player->x + 2, player->y, player->z));
		LogServer("Spawned a monster next to the player.", false);
		canvas->Refresh();
	}

	void IngamePreviewWindow::OnUseExample(wxCommandEvent&) {
		if (!emulator || !emulator->isRunning()) {
			LogServer("Start the emulator first.", true);
			return;
		}
		const Position* player = emulator->playerPosition();
		if (!player) {
			return;
		}
		// Demo trigger until real "use" and chat surfaces exist: fire the
		// example action registered for item 2554.
		constexpr int kExampleItemId = 2554;
		const bool consumed = emulator->scripts().dispatchUse(emulator->player(), kExampleItemId, *player, 0, *player);
		LogServer(consumed ? "Triggered the action for item 2554." : "No action registered for item 2554.", !consumed);
		canvas->Refresh();
	}

	void IngamePreviewWindow::OnOpenServerScripts(wxCommandEvent&) {
		std::string directory = server_scripts_dir;
		if (directory.empty()) {
			directory = (std::filesystem::path(g_luaScripts.getScriptsDirectory()).parent_path() / "server-scripts").string();
		}
		wxFileName::Mkdir(wxString::FromUTF8(directory), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
		wxLaunchDefaultApplication(wxString::FromUTF8(directory));
		LogServer("Server scripts folder: " + directory, false);
	}

	void IngamePreviewWindow::OnRunServerInput(wxCommandEvent&) {
		if (!emulator || !emulator->isRunning()) {
			LogServer("Start the emulator first.", true);
			return;
		}
		if (!server_input) {
			return;
		}
		const wxString value = server_input->GetValue();
		if (value.IsEmpty()) {
			return;
		}
		const std::string line = value.ToStdString();

		if (line.front() == '!' || line.front() == '/') {
			// Chat line: dispatch to TalkAction handlers.
			const bool handled = emulator->scripts().dispatchSay(emulator->player(), line);
			if (!handled) {
				LogServer("No talk action matched: " + line, true);
			}
		} else {
			// Raw Lua line, evaluated in the server engine (REPL-style: the
			// result of an expression is printed).
			if (!emulator->scripts().executeConsoleLine(line)) {
				LogServer("Lua error: " + emulator->scripts().getLastError(), true);
			}
		}
		server_input->SelectAll();
	}
#endif

} // namespace IngamePreview
