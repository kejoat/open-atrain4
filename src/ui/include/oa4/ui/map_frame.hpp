#pragma once
// The map screen's frame pictures and their order (docs/spec/ui.md section 1), for the Classic screen and for wider
// canvases (map_layout.hpp).
#include <functional>

#include "oa4/ui/clock.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/map_layout.hpp"

namespace oa4::ui {

struct MapFrameState {
    int satellite_stage = 3;     // 1..3: panel width 48 / 96 / 160
    bool upper_submenu = false;  // MENUC1B instead of MENUC1A
    bool lower_alt = false;      // MENUC4* instead of MENUC3*
    bool lower_submenu = false;  // B variant
    bool quick_panel = false;    // MENUQK instead of both left panels
    ClockTime time{};
    bool hour12 = false;
};

// x_sat of the Classic screen (640 - panel width).
[[nodiscard]] constexpr std::int32_t satellite_x(int stage) noexcept {
    return kClassicScreen.w - satellite_panel_width(stage);
}

// Draws the whole frame like `ui_draw_frame`: cursor off, MENUTTL1, MENUSYS1, MENUDAY, left panels, the map view
// (`draw_map_view`, may be empty) with the satellite/train panel pictures, then `draw_satellite` (the small map, may
// be empty), MENURPT, the clock, cursor on. Pictures are placed and lengthened as `layout` says. Missing pictures are
// logged and skipped. The number grid and panel widgets (stubbed) are not drawn.
void draw_map_screen(Desktop& desktop, const MapScreenLayout& layout, const MapFrameState& state,
                     const ClockNames& names, const std::function<void(Canvas&)>& draw_map_view = {},
                     const std::function<void(Canvas&)>& draw_satellite = {});

// MENURPT and its gap fill as `layout` says. Drawn again after the map view was redrawn when the view reaches under
// the bar (widescreen, map_layout.hpp).
void draw_bottom_bar(Desktop& desktop, const MapScreenLayout& layout);

// draw_map_screen() with the Classic 640x480 layout.
void draw_map_frame(Desktop& desktop, const MapFrameState& state, const ClockNames& names,
                    const std::function<void(Canvas&)>& draw_map_view = {});

}  // namespace oa4::ui
