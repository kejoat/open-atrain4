#pragma once
// Layout of the map screen for any canvas size (ADR 0007 "UI is never stretched"). At the Classic 640x480 canvas
// every position equals the original's (docs/spec/ui.md section 1); on larger canvases the map view grows and the
// frame pictures keep their native size:
//  - top bar (owner decision 2026-12-05): the title stays at the left and is lengthened before its right frame up to
//    the System button, which is centred; the date bar sits so that the clock text ends as far from the right edge
//    as the title lettering starts from the left edge (65 px), lengthened before its right frame to the edge; the
//    gap between the System button and the date bar repeats the date bar's plain column 1;
//  - left panels stay at the left; the lower panel (or the quick panel) is lengthened down by repeating its
//    third-last row (its last two rows are the bottom edge and stay at the end);
//  - satellite and train panel are right-anchored; the train panel is lengthened down by repeating its last row;
//  - the bottom bar picture is centred (owner decision 2026-12-05): where it leaves room beside it (bar x >= 32 on
//    the left, bar right edge <= satellite x on the right), the panel on that side runs down to the screen bottom and
//    the map view reaches the screen bottom too, so the map shows left and right of the bar (the bar is drawn over
//    it). A side without room keeps the old fill: the left gap repeats the bar's column 0, the right gap its column
//    637 with the frame columns 638-639 at the right edge. 640 wide: no gap, everything as in the original. The
//    picture has a frame only on its right (columns 638-639; at 640 the screen edge closes the left side), so a bar
//    with the map left of it gets the mirrored frame columns 639, 638 right before its column 0;
//  - the Umsatz bar (windows 70-72) keeps the original's x 32 relative to the bottom bar picture;
//  - windows and dialogs get a centred 640x480 area; the message box keeps the original's rule x = screen width - 416
//    and sits right above the bottom bar.
// Pure functions: everything here is unit-tested without pictures.
#include <cstdint>
#include <vector>

#include "oa4/formats/indexed_image.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/ui/canvas.hpp"

namespace oa4::ui {

inline constexpr render::Size kClassicScreen{640, 480};
inline constexpr std::int32_t kTopBarHeight = 16;
inline constexpr std::int32_t kBottomBarHeight = 32;
inline constexpr std::int32_t kBottomBarWidth = 640;
inline constexpr std::int32_t kLeftPanelWidth = 32;
inline constexpr std::int32_t kPanelHeight = 216;  // each half of the left and right panels
inline constexpr std::int32_t kLowerPanelY = 232;
inline constexpr std::int32_t kSystemButtonWidth = 144;  // MENUSYS1

// Width of the satellite/train panel by stage 1..3 (48 / 96 / 160; stage clamped).
[[nodiscard]] constexpr std::int32_t satellite_panel_width(int stage) noexcept {
    return stage <= 1 ? 48 : (stage == 2 ? 96 : 160);
}

// A picture drawn at `at` and lengthened by `extra` pixels: the gap is inserted before column `split.x` / row
// `split.y` and filled with column `source.x` / row `source.y` of the picture. extra = (0, 0) draws it as it is.
struct Extension {
    render::Point at{};
    render::Size extra{};
    render::Point split{};
    render::Point source{};
    friend bool operator==(const Extension&, const Extension&) = default;
};

struct MapScreenLayout {
    render::Size screen{};             // canvas (at least 640x480; smaller canvases are laid out as 640x480)
    Extension title{};                 // MENUTTL1, lengthened up to the System button
    render::Point system{248, 0};      // MENUSYS1 (centred)
    Extension date{};                  // MENUDAY, lengthened to the right edge
    render::Rect date_gap{};           // between System and MENUDAY: MENUDAY column 0 once, then column 1
    std::int32_t clock_dx = 0;         // x offset of the date and time text against the original's (date x - 392)
    render::Point upper_panel{0, 16};  // MENUC1A/B (not lengthened)
    Extension lower_panel{};           // MENUC3*/C4*, lengthened down
    Extension quick_panel{};           // MENUQK instead of both left panels, lengthened down
    std::int32_t satellite_x = 480;    // x_sat: left edge of the satellite and train panels
    render::Point satellite_panel{};   // MENUSAT1/2/3
    Extension train_panel{};           // MENUSATA/B/C, lengthened down
    render::Rect bottom_row{};         // the whole bottom bar row (gaps included)
    Extension bottom_bar{};            // MENURPT (centred), with the right-hand gap fill where the map is not there
    render::Rect bottom_left_gap{};    // filled with MENURPT column 0 (empty where the map shows instead)
    render::Rect bottom_left_frame{};  // MENURPT columns 639, 638 mirrored left of the bar (empty: no map there)
    std::int32_t sales_bar_x = 32;     // left edge of the Umsatz windows 70-72 (bar x + 32)
    render::Rect map_view{};           // origin and clip of map window 0 (may reach under the bottom bar)
    render::Rect dialog_area{};        // centred 640x480 area for windows and dialogs
    render::Point message_box{};       // top-left corner of the message box (window 24)
    friend bool operator==(const MapScreenLayout&, const MapScreenLayout&) = default;
};

// `satellite_stage` 1..3 (clamped).
[[nodiscard]] MapScreenLayout compute_map_screen_layout(render::Size canvas, int satellite_stage) noexcept;

// The exact rectangles drawn over the map view (Modern; #375, #393): top bar, left panel strip, right panels, the
// bottom bar and its frame/gap pieces, plus the open windows' own rectangles (`windows`: sub-menus, dialogs, Umsatz
// bar). Never a bounding box: the map beside and above an open menu stays free.
[[nodiscard]] std::vector<render::Rect> map_ui_rects(const MapScreenLayout& layout, std::int32_t left_panel_right,
                                                     const std::vector<render::Rect>& windows);

// Offset of the original's 640x480 screen for the windows that sit right above the bottom bar (Bericht 73-77,
// Wachstum 80, Bank 83/84): (bar x, bar y - 448). They keep the original's place relative to the centred bottom bar,
// so they are centred horizontally like the bar; (0, 0) at 640x480.
[[nodiscard]] constexpr render::Point bottom_bar_origin(const MapScreenLayout& layout) noexcept {
    return {layout.bottom_bar.at.x, layout.bottom_bar.at.y - (kClassicScreen.h - kBottomBarHeight)};
}

// Picture column (or row) shown at destination offset `d` (0-based from Extension::at) for a picture of `length`
// pixels lengthened by `extra` at `split`, filled from `source`; -1 when `d` lies outside the lengthened picture.
[[nodiscard]] std::int32_t extension_source(std::int32_t d, std::int32_t length, std::int32_t extra, std::int32_t split,
                                            std::int32_t source) noexcept;

// Draws `image` opaquely, lengthened as `ext` says (clipped like Canvas::picture). With extra = (0, 0) this is the
// same as Canvas::picture.
void draw_picture_extended(Canvas& canvas, const formats::IndexedImage& image, const Extension& ext) noexcept;
// Fills `area` by repeating column `column` of `image` (rows from 0; rows past the picture are left alone).
void fill_from_column(Canvas& canvas, const formats::IndexedImage& image, std::int32_t column,
                      render::Rect area) noexcept;

}  // namespace oa4::ui
