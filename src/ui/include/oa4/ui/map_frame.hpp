#pragma once
// The map screen's frame pictures and their order (docs/spec/ui.md section 1).
#include <functional>

#include "oa4/ui/clock.hpp"
#include "oa4/ui/desktop.hpp"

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

[[nodiscard]] constexpr std::int32_t satellite_x(int stage) noexcept {
    return 640 - (stage <= 1 ? 48 : stage == 2 ? 96 : 160);
}

// Draws the whole frame like `ui_draw_frame`: cursor off, MENUTTL1, MENUSYS1, MENUDAY, left panels, the map view
// (`draw_map_view`, may be empty) with the satellite/train panel pictures, MENURPT, the clock, cursor on. Missing
// pictures are logged and skipped. The number grid and panel widgets (stubbed) are not drawn.
void draw_map_frame(Desktop& desktop, const MapFrameState& state, const ClockNames& names,
                    const std::function<void(Canvas&)>& draw_map_view = {});

}  // namespace oa4::ui
