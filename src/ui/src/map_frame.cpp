#include "oa4/ui/map_frame.hpp"

#include <algorithm>
#include <string>

#include "oa4/core/log.hpp"

namespace oa4::ui {
namespace {

const formats::IndexedImage* find_picture(Desktop& desktop, const std::string& name) {
    const formats::IndexedImage* image =
        desktop.resources().pictures != nullptr ? desktop.resources().pictures->picture(name) : nullptr;
    if (image == nullptr) {
        OA4_LOG_ERROR("ui", "picture {} is not available (map screen frame)", name);
    }
    return image;
}

void draw_extended(Desktop& desktop, const std::string& name, const Extension& ext) {
    if (const formats::IndexedImage* image = find_picture(desktop, name)) {
        draw_picture_extended(desktop.canvas(), *image, ext);
    }
}

}  // namespace

void draw_map_screen(Desktop& desktop, const MapScreenLayout& l, const MapFrameState& s, const ClockNames& names,
                     const std::function<void(Canvas&)>& draw_map_view,
                     const std::function<void(Canvas&)>& draw_satellite) {
    const CursorPause pause(desktop);
    desktop.hover().clear(desktop.canvas());
    draw_extended(desktop, "MENUTTL1.256", l.title);
    desktop.draw_picture("MENUSYS1.256", l.system.x, l.system.y);
    draw_extended(desktop, "MENUDAY.256", l.date);
    if (l.date_gap.w > 0) {
        if (const formats::IndexedImage* day = find_picture(desktop, "MENUDAY.256")) {
            // The bar's left highlight (column 0) opens the gap; the picture's own column 0 becomes plain column 1.
            const render::Rect& g = l.date_gap;
            fill_from_column(desktop.canvas(), *day, 0, {g.x, g.y, 1, g.h});
            fill_from_column(desktop.canvas(), *day, 1, {g.x + 1, g.y, g.w, g.h});
        }
    }
    draw_left_panels(desktop, l, s);
    if (draw_map_view) {
        draw_map_view(desktop.canvas());
    }
    const int stage = std::clamp(s.satellite_stage, 1, 3);
    desktop.draw_picture("MENUSAT" + std::to_string(stage) + ".256", l.satellite_panel.x, l.satellite_panel.y);
    draw_extended(desktop, std::string{"MENUSAT"} + static_cast<char>('A' + stage - 1) + ".256", l.train_panel);
    if (draw_satellite) {
        draw_satellite(desktop.canvas());
    }
    draw_bottom_bar(desktop, l);
    if (desktop.resources().fonts.asc16s != nullptr) {
        draw_status_clock(desktop.canvas(), *desktop.resources().fonts.asc16s, names, s.time, s.hour12, true, 0,
                          l.clock_dx);
    }
}

void draw_left_panels(Desktop& desktop, const MapScreenLayout& l, const MapFrameState& s) {
    if (s.quick_panel) {
        draw_extended(desktop, "MENUQK.256", l.quick_panel);
        return;
    }
    desktop.draw_picture(s.upper_submenu ? "MENUC1B.256" : "MENUC1A.256", l.upper_panel.x, l.upper_panel.y);
    draw_extended(desktop, std::string{"MENUC"} + (s.lower_alt ? "4" : "3") + (s.lower_submenu ? "B" : "A") + ".256",
                  l.lower_panel);
}

HitTable left_panel_hits(const MapScreenLayout& l, bool quick, bool full_edge) {
    constexpr std::uint16_t kInvert = 11;  // index inversion (ui.md 2.6 style 0)
    // Comfort option: the leftmost columns count as part of the cell (original: buttons from x 2, icons from x 1).
    const std::int32_t edge = full_edge ? 0 : 2;
    HitTable t;
    if (quick) {
        // kind = first tool event - 246; one column of `rows` cells each.
        const auto column = [&](std::int32_t kind, std::int32_t x, std::int32_t w, std::int32_t y, std::int32_t rows) {
            HitEntry e;
            e.kind = kind;
            e.columns = 1;
            e.cell_w = w;
            e.rows = rows;
            e.cell_h = 17;
            e.gap_y = 1;
            e.x0 = x;
            e.y0 = y;
            e.flags = kInvert;
            t.push_back(e);
        };
        // x0 1 already reaches the first pixel column (verified by the tests), so full_edge changes nothing here.
        column(10, 1, 15, 73, 5);    // tools 0..4 (trains)
        column(15, 16, 14, 77, 5);   // tools 5..9 (buses)
        column(20, 1, 15, 178, 10);  // tools 10..19 (BAUEN)
        column(30, 16, 14, 183, 7);  // tools 20..26 (PROJEKT)
    } else {
        const std::int32_t bottom = kLowerPanelY + kPanelHeight + l.lower_panel.extra.h - 1;
        t.push_back(make_box(kHitAbsolute, 0x80, edge, 16, 15, 230, kInvert));
        t.push_back(make_box(kHitAbsolute, 0x82, edge, 232, 15, 335, kInvert));
        t.push_back(make_box(kHitAbsolute, 0x83, edge, 337, 15, bottom, kInvert));
    }
    t.push_back(HitEntry{});
    return t;
}

void draw_bottom_bar(Desktop& desktop, const MapScreenLayout& l) {
    if (const formats::IndexedImage* bar = find_picture(desktop, "MENURPT.256")) {
        const CursorPause pause(desktop);
        fill_from_column(desktop.canvas(), *bar, 0, l.bottom_left_gap);
        draw_picture_extended(desktop.canvas(), *bar, l.bottom_bar);
        // Widescreen with the map left of the bar: the right frame mirrored, so the strip is closed on both sides.
        const render::Rect& f = l.bottom_left_frame;
        const auto last = static_cast<std::int32_t>(bar->width) - 1;
        for (std::int32_t i = 0; i < f.w; ++i) {
            fill_from_column(desktop.canvas(), *bar, last - i, {f.x + i, f.y, 1, f.h});
        }
    }
}

void draw_map_frame(Desktop& desktop, const MapFrameState& state, const ClockNames& names,
                    const std::function<void(Canvas&)>& draw_map_view) {
    draw_map_screen(desktop, compute_map_screen_layout(kClassicScreen, state.satellite_stage), state, names,
                    draw_map_view);
}

}  // namespace oa4::ui
