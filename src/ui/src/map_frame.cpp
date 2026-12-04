#include "oa4/ui/map_frame.hpp"

#include <string>

namespace oa4::ui {

void draw_map_frame(Desktop& desktop, const MapFrameState& s, const ClockNames& names,
                    const std::function<void(Canvas&)>& draw_map_view) {
    const CursorPause pause(desktop);
    desktop.draw_picture("MENUTTL1.256", 0, 0);
    desktop.draw_picture("MENUSYS1.256", 248, 0);
    desktop.draw_picture("MENUDAY.256", 392, 0);
    if (s.quick_panel) {
        desktop.draw_picture("MENUQK.256", 0, 16);
    } else {
        desktop.draw_picture(s.upper_submenu ? "MENUC1B.256" : "MENUC1A.256", 0, 16);
        const std::string lower =
            std::string{"MENUC"} + (s.lower_alt ? "4" : "3") + (s.lower_submenu ? "B" : "A") + ".256";
        desktop.draw_picture(lower, 0, 232);
    }
    if (draw_map_view) {
        draw_map_view(desktop.canvas());
    }
    const int stage = s.satellite_stage < 1 ? 1 : (s.satellite_stage > 3 ? 3 : s.satellite_stage);
    const std::int32_t sx = satellite_x(stage);
    desktop.draw_picture("MENUSAT" + std::to_string(stage) + ".256", sx, 16);
    desktop.draw_picture(std::string{"MENUSAT"} + static_cast<char>('A' + stage - 1) + ".256", sx, 232);
    desktop.draw_picture("MENURPT.256", 0, 448);
    if (desktop.resources().fonts.asc16s != nullptr) {
        draw_status_clock(desktop.canvas(), *desktop.resources().fonts.asc16s, names, s.time, s.hour12, true);
    }
}

}  // namespace oa4::ui
