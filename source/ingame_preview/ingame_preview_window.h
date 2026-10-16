#ifndef RME_INGAME_PREVIEW_WINDOW_H_
#define RME_INGAME_PREVIEW_WINDOW_H_

#include "app/main.h"
#include "game/outfit.h"
#include "rendering/core/light_defaults.h"
#include <memory>
#include <string>
#include <vector>

class Editor;

#ifdef RME_WITH_LUA
namespace Server {
	class EmulatorSession;
}
#endif

namespace IngamePreview {

	class IngamePreviewCanvas;

	class IngamePreviewWindow : public wxPanel {
	public:
		IngamePreviewWindow(wxWindow* parent);
		~IngamePreviewWindow();

		void OnUpdateTimer(wxTimerEvent& event);
		void OnToggleFollow(wxCommandEvent& event);
		void SetFollowSelection(bool follow);
		void OnToggleLighting(wxCommandEvent& event);
		void OnClientBrightnessSlider(wxCommandEvent& event);
		void OnIntensitySlider(wxCommandEvent& event);
		void OnChooseServerColor(wxCommandEvent& event);
		void OnViewportWidthUp(wxCommandEvent& event);
		void OnViewportWidthDown(wxCommandEvent& event);
		void OnViewportHeightUp(wxCommandEvent& event);
		void OnViewportHeightDown(wxCommandEvent& event);

		void OnChooseOutfit(wxCommandEvent& event);

#ifdef RME_WITH_LUA
		void OnToggleEmulate(wxCommandEvent& event);
		void OnReloadServerScripts(wxCommandEvent& event);
		void OnRunServerScript(wxCommandEvent& event);
		void OnRunServerInput(wxCommandEvent& event);
#endif

		void UpdateState();

	private:
		void UpdateServerColorButton();

		IngamePreviewCanvas* canvas = nullptr;
		wxTimer update_timer;

		// UI Controls
		wxToggleButton* follow_btn;
		wxToggleButton* lighting_btn;
		wxButton* outfit_btn;
		wxSlider* ambient_slider;
		wxSlider* intensity_slider;
		wxButton* server_color_button;

		wxTextCtrl* viewport_x_text;
		wxTextCtrl* viewport_y_text;
		wxButton* viewport_w_up;
		wxButton* viewport_w_down;
		wxButton* viewport_h_up;
		wxButton* viewport_h_down;

		Outfit preview_outfit;
		wxString current_name;
		uint16_t current_speed;
		bool follow_selection;
		uint8_t server_light_color = rme::lighting::DEFAULT_SERVER_LIGHT_COLOR;

#ifdef RME_WITH_LUA
		void LogServer(const std::string& message, bool is_error);
		void LogChat(const std::string& speaker, const std::string& text, int kind);
		void RefreshServerScriptList();
		void HandleUseAt(const Position& position);

		wxToggleButton* emulate_btn = nullptr;
		wxButton* server_reload_btn = nullptr;
		wxChoice* server_script_choice = nullptr;
		wxButton* server_run_script_btn = nullptr;
		wxTextCtrl* server_console = nullptr;
		wxTextCtrl* server_chat = nullptr;
		wxTextCtrl* server_input = nullptr;
		wxButton* server_run_btn = nullptr;
		std::unique_ptr<Server::EmulatorSession> emulator;
		std::string server_scripts_dir;
		std::vector<std::string> server_script_paths;
#endif
	};

} // namespace IngamePreview

#endif // RME_INGAME_PREVIEW_WINDOW_H_
