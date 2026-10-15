#ifndef RME_INGAME_PREVIEW_CANVAS_H_
#define RME_INGAME_PREVIEW_CANVAS_H_

#include "app/main.h"
#include "map/position.h"
#include "game/creature.h"
#include "game/outfit.h"
#include <memory>

class Editor;

#include <deque>
#include <functional>
#include <string>
#include "server/world/world.h"
#include "rendering/core/graphics.h"

struct NVGcontext;

namespace IngamePreview {

	class IngamePreviewRenderer;

	class IngamePreviewCanvas : public wxGLCanvas {
	public:
		IngamePreviewCanvas(wxWindow* parent);
		~IngamePreviewCanvas();

		void OnPaint(wxPaintEvent& event);
		void OnSize(wxSizeEvent& event);
		void OnMouseMove(wxMouseEvent& event);
		void OnMouseLeftDown(wxMouseEvent& event);
		void OnKeyDown(wxKeyEvent& event);
		void OnTimer(wxTimerEvent& event);
		void OnEraseBackground(wxEraseEvent& event) { }

		void SetCameraPosition(const Position& pos);
		Position GetCameraPosition() const {
			return camera_pos;
		}
		void SetZoom(float z);
		void SetLightingEnabled(bool enabled);
		void SetClientBrightness(uint8_t brightness_percent);
		void SetLightIntensity(uint8_t intensity);
		void SetServerLightColor(uint8_t color);
		void SetPreviewOutfit(const Outfit& outfit) {
			preview_outfit = outfit;
			Refresh();
		}
		void SetViewportSize(int w, int h);
		void GetViewportSize(int& w, int& h) const;

		void SetName(const std::string& name) {
			preview_name_str = name;
			Refresh();
		}
		void SetSpeed(uint16_t s) {
			speed = s;
			Refresh();
		}

		// Emulator hookup. When a world is set, the preview renders its entities;
		// when an input handler is set, directional keys are routed to it instead
		// of the local preview walk simulation. Both keep the canvas free of the
		// scripting/emulator layer, so the build stays valid with Lua disabled.
		void SetServerWorld(const Server::World* world, Server::EntityId player) {
			server_world = world;
			server_player = player;
		}
		void SetInputHandler(std::function<bool(Direction dir, bool ctrl)> handler) {
			emulator_input = std::move(handler);
		}
		// Receives the map tile under a left click in the preview.
		void SetTileClickHandler(std::function<void(const Position&)> handler) {
			tile_click = std::move(handler);
		}
		// Called from the 60 Hz canvas timer with the elapsed milliseconds, so
		// the emulated world advances exactly when the preview repaints.
		void SetEmulatorTick(std::function<void(uint64_t)> tick) {
			emulator_tick = std::move(tick);
			last_emulator_tick_ms = 0;
		}

		void Render(Editor* current_editor);
		bool IsWalking() const {
			return is_walking;
		}

	private:
		std::unique_ptr<IngamePreviewRenderer> renderer;
		std::unique_ptr<wxGLContext> m_glContext;
		std::unique_ptr<NVGcontext, NVGDeleter> m_nvg;
		const void* last_tile_renderer;
		const Server::World* server_world = nullptr;
		Server::EntityId server_player = Server::INVALID_ENTITY;
		std::function<bool(Direction, bool)> emulator_input;
		std::function<void(const Position&)> tile_click;
		std::function<void(uint64_t)> emulator_tick;
		long long last_emulator_tick_ms = 0;

		Position camera_pos;
		float zoom;
		bool lighting_enabled;
		uint8_t client_brightness_percent;
		uint8_t light_intensity;
		uint8_t server_light_color;

		int viewport_width_tiles;
		int viewport_height_tiles;

		Outfit preview_outfit;
		Direction preview_direction;
		std::string preview_name_str;

		// Movement state
		bool is_walking;
		long long walk_start_time; // Using wxGetLocalTimeMillis()
		int walk_duration;
		Direction walk_direction;
		Direction next_walk_direction;
		Position walk_source_pos;
		int walk_offset_x;
		int walk_offset_y;
		int animation_phase;

		// New Movement Support
		struct MoveRequest {
			Direction dir;
			bool ignore_collision;
		};
		std::deque<MoveRequest> walk_queue;
		uint16_t speed;
		long long last_step_time;
		long long walk_lock_timer;

		wxTimer animation_timer;

		void UpdateWalk();
		void StartWalk(Direction dir, bool ignore_collision = false);
		// New helpers
		void BufferWalk(Direction dir, bool ignore_collision = false);
		bool CanWalk(const Position& target_pos, bool ignore_collision);
		int GetStepDuration(uint16_t ground_speed = 100);
		void Turn(Direction dir);
	};

} // namespace IngamePreview

#endif // RME_INGAME_PREVIEW_CANVAS_H_
