#pragma once
// Screen -> cell picking for the map editor (docs/design/map-editor.md 3 "Picking"): the inverse of the isometric
// projection of docs/spec/formats/maps.md ("The isometric view", "Corner heights", "Half-size view", "180 degree
// view"). Pure functions on the MH layer, no renderer state, so they are unit-tested on synthetic heights.
//
// A cell is a diamond whose four corners are corner points of the height field. Corner point (cx, cy) at height h
// (quarter levels, MH & 0x3F) lies on the screen at (X, Y + 8 - 4h), with (X, Y) = cell_screen_position(cx, cy): the
// flat terrain mask (shape 4) has y offset 0, so its top row is at Y - 4 c_top (maps.md "Terrain" step 4) and one
// level is 16 pixels. The terrain of a cell never reaches below its own lowest corner (the wall only fills the lower
// half of its diamond), so testing the surface diamonds front to back gives the cell the player sees.
//
//   const auto hit = pick_cell(viewport, map.mh, mouse, std::nullopt);
//   if (hit) inspect(hit->cell);
#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "oa4/render/geometry.hpp"
#include "oa4/render/map_view.hpp"

namespace oa4::render {

inline constexpr std::int32_t kQuarterPixels = 4;  // one quarter level = 4 pixels, one level = 16
inline constexpr std::int32_t kCornerBaseY = 8;    // corner point of height 0 sits 8 pixels below the cell's Y
inline constexpr std::int32_t kMaxPickLevel = 15;  // working levels 0..15 (DB levels)

// Corner heights (top, left, right, bottom) in quarter levels of the *view* cell (x, y) as the renderer reads them:
// in the 180 degree view the height accessor 1f6e:1c2e takes bits 0-5 from the linear index after the mirrored cell
// (0 after the end of the layer). `mh` must hold 128 x 128 bytes; coordinates are clamped to 0..127.
[[nodiscard]] std::array<int, 4> view_corner_heights(std::span<const std::uint8_t> mh, std::int32_t x, std::int32_t y,
                                                     bool rotated) noexcept;

// Diamond of a cell on the screen (canvas pixels): top, left, right, bottom corner.
struct Diamond {
    std::array<Point, 4> corner{};
    friend bool operator==(const Diamond&, const Diamond&) = default;
};

// The surface diamond of *map* cell (x, y) in `view`: at its corner heights (capped to 4 D like the renderer), or
// flat at `working_level` (0..15) when one is set. At half size the virtual full-size positions are scaled about the
// view origin. In the 180 degree view the cell is drawn at view cell (127 - x, 127 - y).
[[nodiscard]] Diamond cell_diamond(const MapViewport& view, std::span<const std::uint8_t> mh, Point cell,
                                   std::optional<std::int32_t> working_level = std::nullopt) noexcept;

// True when the centre of pixel `p` lies inside the diamond (the left half spans x .. x + 15 from the left corner,
// the right half the next 16 columns, edges as straight lines between the corners).
[[nodiscard]] bool diamond_contains(const Diamond& d, Point p) noexcept;

struct Pick {
    Point cell{};                  // map cell (already mirrored back in the 180 degree view)
    std::array<int, 4> corners{};  // the corner heights used (quarter levels; the working level when set)
    friend bool operator==(const Pick&, const Pick&) = default;
};

// The map cell under canvas pixel `p`: the candidates of the view (redraw_cells, rows and columns 0..126) are tested
// front to back (last drawn first: rows from the bottom, the higher cell wins) against their surface diamonds, or
// against the diamond at `working_level` when one is set (underground or elevated work). nullopt when no cell is
// there (outside the map, outside the view rectangle).
[[nodiscard]] std::optional<Pick> pick_cell(const MapViewport& view, std::span<const std::uint8_t> mh, Point p,
                                            std::optional<std::int32_t> working_level = std::nullopt) noexcept;

}  // namespace oa4::render
