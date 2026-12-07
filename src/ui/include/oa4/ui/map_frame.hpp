#pragma once
// The map screen's frame pictures and their order (docs/spec/ui.md section 1), for the Classic screen and for wider
// canvases (map_layout.hpp).
#include <functional>
#include <string_view>

#include "oa4/ui/clock.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/hit.hpp"
#include "oa4/ui/map_layout.hpp"

namespace oa4::ui {

struct MapFrameState {
    int satellite_stage = 3;     // 1..3: panel width 48 / 96 / 160
    bool upper_submenu = false;  // MENUC1B instead of MENUC1A
    bool lower_alt = false;      // MENUC4* instead of MENUC3*
    bool lower_submenu = false;  // B variant
    bool quick_panel = false;    // MENUQK instead of both left panels (SYMBOLLEISTE EIN, DS:0x0EE4)
    bool demolish_tool = false;  // Modern: the remake's demolish cell in MENUQK (#81)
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

// The left panels as `ui_draw_left_panels` (1177:1276) draws them: MENUQK when `state.quick_panel` (with the demolish
// cell when `state.demolish_tool`), else MENUC1A/B and MENUC3*/C4* (placed and lengthened as `layout` says). The
// caller pauses the cursor.
void draw_left_panels(Desktop& desktop, const MapScreenLayout& layout, const MapFrameState& state);

// The map screen's left-panel hit table: DS:0x3102 (BUSSE & ZÜGE, BAUEN, PROJEKT -> 0x80, 0x82, 0x83; PROJEKT runs
// down the lengthened lower panel) or, with `quick`, DS:0x3140 (the MENUQK icon cells -> tool events 0x100..0x11A:
// columns of 15 / 14 x 17 px cells with 1-pixel gaps at x 1 / 16; ui.md 9). Inverted hover (flags 11). `full_edge`
// (comfort option) lets the boxes reach x 0; `demolish` (Modern) adds the quick panel's demolish cell (event 0x11B).
[[nodiscard]] HitTable left_panel_hits(const MapScreenLayout& layout, bool quick, bool full_edge = false,
                                       bool demolish = false);

// --- the remake's demolish tool (issue #81, Modern only; ui.md 16.7) ---
// Tool 27, event 0x11B: no window of the original. Its entries are drawn by the remake over the original's pictures
// in their own palette indices; the icon is the remake's own pixel art.
inline constexpr std::uint16_t kDemolishToolEvent = 0x11B;
// The quick panel cell (#140): the eighth cell of the right column, directly below the Schwebebahn cell (the column's
// grid at x 16, y 183 + 18 i, 14 x 17, framed like the others). The column's PROJEKT label that began there (MENUQK
// rows 293..389 of the picture, canvas 309..405) moves down by one cell pitch (kQuickLabelShift) into the empty rows
// under it, so it stays whole on every canvas (the picture is drawn at y 16 and only lengthened below row 430).
inline constexpr render::Rect kQuickDemolishCell{16, 309, 14, 17};
inline constexpr std::int32_t kQuickLabelShift = 18;
// The row of the lower BAUEN sub-menu (MENUC3B): an eleventh row of the grid DS:0x30C2 (101 x 18 at x 21, one pixel
// below the tenth row). It needs a lengthened panel: see demolish_row_fits.
inline constexpr std::int32_t kDemolishRowY = 439;
// The lower panel is long enough for the row and the box edge under it (the canvas is taller than 480 or the bottom
// bar leaves the panel's corner free, map_layout.hpp).
[[nodiscard]] bool demolish_row_fits(const MapScreenLayout& layout) noexcept;
// The icon (12 x 12: a demolition excavator, its bucket raised over the arm) in `ink`, top-left at (x, y); only its
// set pixels are written. The remake's own pixel art in the 1-pixel line style of the column's icons.
void draw_demolish_icon(Canvas& canvas, std::int32_t x, std::int32_t y, std::uint8_t ink) noexcept;
// The quick panel cell: the PROJEKT label moved down, then frame, fill and icon; drawn after MENUQK.
void draw_quick_demolish(Canvas& canvas) noexcept;
// A label of the BAUEN rows: no game font has lower case (the original's row labels are painted into MENUC3B), so the
// remake draws its own bold mixed-case letters with the labels' metrics (7 rows, x height 5, 2-pixel stems, one pixel
// apart). Covers the letters of "Abreißen" and "Demolish" (UTF-8); other characters advance like a space. Width in
// pixels / drawn with its top-left at (x, y).
[[nodiscard]] std::int32_t menu_label_width(std::string_view utf8) noexcept;
void draw_menu_label(Canvas& canvas, std::string_view utf8, std::int32_t x, std::int32_t y, std::uint8_t ink) noexcept;
// The BAUEN row, drawn after MENUC3B (`menu`, the picture at (0, kLowerPanelY)): its last row and the box edge under it
// copied one row down, the copy's label replaced by `label` (UTF-8, draw_menu_label, centred like the original rows'
// labels, its top 6 rows below the row's top) and its icon by the demolish icon.
void draw_demolish_row(Canvas& canvas, const formats::IndexedImage& menu, std::string_view label) noexcept;

// MENURPT and its gap fill as `layout` says. Drawn again after the map view was redrawn when the view reaches under
// the bar (widescreen, map_layout.hpp).
void draw_bottom_bar(Desktop& desktop, const MapScreenLayout& layout);

// draw_map_screen() with the Classic 640x480 layout.
void draw_map_frame(Desktop& desktop, const MapFrameState& state, const ClockNames& names,
                    const std::function<void(Canvas&)>& draw_map_view = {});

}  // namespace oa4::ui
