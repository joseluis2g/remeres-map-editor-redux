#ifndef RME_RENDERING_DRAWERS_OVERLAYS_MARKER_LABEL_DRAWER_H_
#define RME_RENDERING_DRAWERS_OVERLAYS_MARKER_LABEL_DRAWER_H_

#include <nanovg.h>

#include <cstdint>
#include <string>
#include <vector>

class Map;
struct RenderView;
struct DrawingOptions;

namespace rme::rendering {

/**
 * @brief NanoVG overlay drawer for Waypoint, Town Temple, and House Name labels.
 *
 * Renders concise typographic badges floating above WAYPT and TOWN tiles, and centered
 * in House rooms with their House Name, when their view options are active and in-game mode is off.
 *
 * The expensive label collection (a double sweep over every house's tiles plus
 * waypoint/town iteration) is cached: it only reruns when the map content, the
 * marker names, the view, or the display options change. The cheap NanoVG pill
 * and text passes still run every frame.
 */
class MarkerLabelDrawer {
public:
	MarkerLabelDrawer();
	~MarkerLabelDrawer();

	void draw(NVGcontext* vg, const Map& map, const RenderView& view, const DrawingOptions& options);

	void invalidateCache() noexcept {
		has_cache_ = false;
	}

private:
	enum class MarkerLabelType {
		Waypoint,
		Town,
		HouseActive,
		HouseInactive
	};

	struct VisibleMarkerLabel {
		float x;
		float y;
		float width;
		float height;
		std::string text;
		MarkerLabelType type;
	};

	// Everything that can move a label on screen or change its text.
	struct CacheKey {
		uint64_t tracker_gen = 0;
		uint64_t map_gen = 0;
		uint64_t names_hash = 0;
		uint32_t houses_n = 0;
		uint32_t towns_n = 0;
		uint32_t current_house_id = 0;
		size_t waypoints_n = 0;
		int floor = 0;
		int scroll_x = 0;
		int scroll_y = 0;
		int screensize_x = 0;
		int screensize_y = 0;
		int camera_x = 0;
		int camera_y = 0;
		int camera_z = 0;
		float zoom = 0.0f;
		bool show_wp = false;
		bool show_towns = false;
		bool show_houses = false;
		bool ingame = false;

		constexpr bool operator==(const CacheKey& other) const noexcept = default;
	};

	static CacheKey makeKey(const Map& map, const RenderView& view, const DrawingOptions& options);
	static void collect(NVGcontext* vg, const Map& map, const RenderView& view, const DrawingOptions& options, std::vector<VisibleMarkerLabel>& out);

	CacheKey last_key_{};
	bool has_cache_ = false;
	std::vector<VisibleMarkerLabel> cached_labels_;
};

} // namespace rme::rendering

#endif // RME_RENDERING_DRAWERS_OVERLAYS_MARKER_LABEL_DRAWER_H_
