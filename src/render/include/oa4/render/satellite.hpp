#pragma once
// The satellite map (minimap) of the right panel, as the original draws it (docs/spec/formats/maps.md "Satellite
// map", docs/spec/ui.md 4.4): one pixel row per map row, two pixels per column in groups of four (odd rows shifted
// one pixel right), a colour per cell from the table DS:0x499E, the scroll bar with its thumb, and the view marker and
// hover rubber bands drawn by XOR (0x0F, 0xBF). Pure geometry functions plus a drawer; no SDL.
//
//   const SatelliteGeometry g = satellite_geometry(stage, layout.satellite_panel);
//   SatelliteMap sat(tables.satellite);
//   const int e = sat.draw_bar(fb, g, scroll);       // normalises the scroll offset
//   sat.draw_rows(fb, map, g, e);
//   SatelliteMap::xor_rect(fb, g, satellite_marker(g, e, {vx, vy}, view, zoom));
#include <cstdint>

#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/world/game_tables.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::render {

inline constexpr std::int32_t kSatelliteFirstRow = 6;  // map rows 6..126 are shown
inline constexpr std::int32_t kSatelliteRowEnd = 127;  // exclusive
inline constexpr std::uint8_t kSatelliteXor = 0x0F;    // the view marker XORs the screen with this
// The hover rubber band (2844:008c set up by 3df6:1e36, colour DS:0x3FBE): 0xBF over the map box, 0x0F over the
// scroll bar (verified in DOSBox: COMO, stage 3, both bands XOR-compared with the screen without them).
inline constexpr std::uint8_t kSatelliteHoverXor = 0xBF;
inline constexpr std::uint8_t kSatelliteBarHoverXor = 0x0F;
inline constexpr std::uint8_t kSatelliteNoColour = 0xC3;  // cell without a coloured sprite

// Positions of one stage's satellite panel (all inclusive). Classic window 0 at stage 3: panel (480, 16), map box
// x 498..618, y 23..143, bar y 145..152.
struct SatelliteGeometry {
    int stage = 3;
    std::int32_t x1 = 0, x2 = 0;          // map box X1 = x_sat + 18, X2 = x_sat + 35 / 75 / 138
    std::int32_t y1 = 0, y2 = 0;          // map box rows (map row r at y = r + 17 for the panel at y 16)
    std::int32_t bar_y1 = 0, bar_y2 = 0;  // scroll bar
    std::int32_t columns = 0;             // n: 12 / 28 / 60 map columns per row
    bool wide = false;                    // Modern stage 3: box and bar reach the picture's grey end (kWideBoxRight)
    friend bool operator==(const SatelliteGeometry&, const SatelliteGeometry&) = default;
};
// Modern (#358): at stage 3 the picture's grey box and bar run 6 pixels past the original's X2 = x_sat + 138, up to its
// frame (x_sat + 144): `wide` lets the map box and the bar use them (63 columns plus a half one cut at X2).
inline constexpr std::int32_t kWideBoxRight = 144;
// `stage` 1..3 (clamped), `panel` = top-left corner of the MENUSAT picture (x_sat, 16); `wide` only changes stage 3.
[[nodiscard]] SatelliteGeometry satellite_geometry(int stage, Point panel, bool wide = false) noexcept;

// An XOR rectangle (inclusive edges).
struct SatelliteRect {
    std::int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    friend bool operator==(const SatelliteRect&, const SatelliteRect&) = default;
};

// The view marker `3df6:1092` for the map window `view` (l = x, r = x + w, t = y, b = y + h) with top-left cell
// `camera` and zoom z: centre cx = X1 + 2 (vx - e) + z Wc + 2z (l/32 - 1), cy = vy + y1 + z Hh with Wc = (r - l)/32,
// Hh = ((b - t)/8)/2; rectangle cx +- z Wc, cy +- z Hh. Not shifted (xor_rect clips it to the box).
[[nodiscard]] SatelliteRect satellite_marker(const SatelliteGeometry& g, int scroll, Point camera, Rect view,
                                             int zoom) noexcept;
// The hover rectangle of the same size around the cursor (3df6:1a6a -> 2844:0102): x cx - z Wc .. cx + z Wc moved
// left by (x0 - X1) mod 2 (DS:0x3FBA = 2: an even distance from the box's left edge), then shifted into the box (a
// band wider than the box becomes the box itself); y cy - z Hh .. cy + z Hh shifted into rows y1..y2.
[[nodiscard]] SatelliteRect satellite_hover(const SatelliteGeometry& g, Point cursor, Rect view, int zoom) noexcept;
// The hover band over the scroll bar (3df6:1d02 -> 2844:0102): x cx - A .. cx + B (the thumb's A and B of the stage),
// y cy - 3 .. cy + 4, shifted into the bar (x X1..X2, y bar_y1..bar_y2; wider than the bar: the bar itself).
[[nodiscard]] SatelliteRect satellite_bar_hover(const SatelliteGeometry& g, const world::SatelliteTables& t,
                                                Point cursor) noexcept;
// Click on the map box (event 0x9D): the top-left cell vx = (cx - X1 - z Wc)/2 + e - column_adjust,
// vy = cy - y1 - z Hh from the hover rectangle's centre (C division). `column_adjust`: 3z with both left sub-menus
// open in single-window mode, z (DS:0x9B72 / 32) for window 0 in dual mode, else 0. The caller clamps the camera.
[[nodiscard]] Point satellite_click_camera(const SatelliteGeometry& g, int scroll, Point cursor, Rect view, int zoom,
                                           int column_adjust = 0) noexcept;
// True if `p` lies in the map box / the scroll bar (the hit boxes 0x9D / 0x9E).
[[nodiscard]] bool satellite_in_box(const SatelliteGeometry& g, Point p) noexcept;
[[nodiscard]] bool satellite_in_bar(const SatelliteGeometry& g, Point p) noexcept;

// Thumb of the scroll bar for scroll offset e: centre c = 2e/k + A + X1, box c - A .. c + B shifted into X1..X2, and
// the offset recomputed from it, ((c - A - X1) k) / 2 (so e is always a multiple of k/2 and in range).
struct SatelliteThumb {
    std::int32_t x0 = 0, x1 = 0;
    int scroll = 0;
    friend bool operator==(const SatelliteThumb&, const SatelliteThumb&) = default;
};
[[nodiscard]] SatelliteThumb satellite_thumb(const SatelliteGeometry& g, const world::SatelliteTables& t,
                                             int scroll) noexcept;
// Scroll offset for a click on the bar at x (the thumb centred there, shifted into the bar).
[[nodiscard]] int satellite_scroll_at(const SatelliteGeometry& g, const world::SatelliteTables& t,
                                      std::int32_t x) noexcept;

class SatelliteMap {
public:
    // Throws formats::FormatError for a zero thumb step (the scroll formula divides by it).
    explicit SatelliteMap(world::SatelliteTables tables);

    // Colour of a cell (`3df6:0fa0`): the first track level from 11 down to 0 whose DR sprite has a colour, else the
    // DB sprite at max(3, lowest corner level) if the cell type is not 0 and it has a colour, else 0xC3.
    [[nodiscard]] std::uint8_t cell_colour(const world::MapData& map, int x, int y) const;
    // Colour of a cell in the network map (`3df6:0d06`, ui.md 16.4): the track colour like cell_colour (with
    // `remap`: 0xFF -> 0xE2, 0xD4 -> 0xD5, 0xD5 -> 0xEB); otherwise water (0xD3) stays, any other cell with a type is
    // 0 (black) and a cell of type 0 is 0xB2.
    [[nodiscard]] std::uint8_t route_colour(const world::MapData& map, int x, int y, bool remap = false) const;
    // The network map at normal size (`3df6:0b4c`): map rows 6..126 at at.y + r - 6, all 128 columns two pixels each
    // from at.x, in groups of four like the satellite rows; the colour carried into an odd row's first pixel is the
    // last colour of the previous odd row (never reset, starts at 0). No clipping beyond the framebuffer.
    void draw_route_map(Framebuffer8& fb, const world::MapData& map, Point at) const;
    // Map rows [row_begin, row_end) (clamped to 6..126) at scroll offset e (`3df6:05a6`).
    void draw_rows(Framebuffer8& fb, const world::MapData& map, const SatelliteGeometry& g, int scroll,
                   int row_begin = kSatelliteFirstRow, int row_end = kSatelliteRowEnd) const;
    // The scroll bar with its thumb; returns the normalised scroll offset (satellite_thumb).
    int draw_bar(Framebuffer8& fb, const SatelliteGeometry& g, int scroll) const;
    // XOR-s the four edges of `r` with 0x0F, clipped (not shifted) to the map box; the corners are hit twice and keep
    // their colour. Drawing the same rectangle again erases it.
    static void xor_rect(Framebuffer8& fb, const SatelliteGeometry& g, const SatelliteRect& r) noexcept;
    // The same with colour `colour`, clipped to `clip` (inclusive).
    static void xor_rect(Framebuffer8& fb, const SatelliteRect& clip, const SatelliteRect& r,
                         std::uint8_t colour) noexcept;

    [[nodiscard]] const world::SatelliteTables& tables() const noexcept { return tables_; }

private:
    world::SatelliteTables tables_;
};

}  // namespace oa4::render
