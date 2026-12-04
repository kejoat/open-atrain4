#pragma once
// Camera of a map window: the top-left cell (vx, vy) of docs/spec/formats/maps.md ("The isometric view") plus a
// sub-cell pixel offset for the remake's smooth scrolling (always 0 in vanilla). Pure integer functions, no SDL.
//
// Map pixel space: the camera's position is (vx * 32 + offset.x, vy * 8 + offset.y). One column moves the picture
// 32 pixels, one row 8 pixels; the row stagger ((y & 1) * 16) is absolute, so any row works as the top row.
//
// Not in the spec yet (marked as hypotheses, open question for the M3 RE of `1e19:0104`): the size of one scroll step
// of Right Shift + arrows and the clamp at the map edges. Vanilla here: one step = `step` columns horizontally and
// 2 * `step` rows vertically (one cell height, 16 pixels; `step` = the satellite panel's movement index, default 1);
// the top-left cell stays within 0 .. 127 - visible columns and 0 .. 121 - visible rows, so the view stays filled
// at the far edges: row and column 127 are never drawn (maps.md redraw range) and the normal ground (level 3) is
// drawn 48 pixels = 6 rows above the cell's row position.
#include <cstdint>
#include <optional>

#include "oa4/render/geometry.hpp"
#include "oa4/render/map_view.hpp"

namespace oa4::render {

inline constexpr std::int32_t kColumnPixels = 32;   // horizontal pixels per column
inline constexpr std::int32_t kRowPixels = 8;       // vertical pixels per row
inline constexpr std::int32_t kMaxScrollStep = 99;  // largest movement index of the satellite panel (manual)

// The eight scroll directions of Right Shift + arrows (ui.md 4.2; Home/PgUp/End/PgDn are the diagonals).
enum class ScrollDir : std::uint8_t { up, down, left, right, up_left, up_right, down_left, down_right };

// Unit vector of a direction (x right, y down).
[[nodiscard]] Point direction_vector(ScrollDir dir) noexcept;
// Event code of Right Shift + arrow (0xD3..0xDB without 0xD7) -> direction; nullopt for other codes.
[[nodiscard]] std::optional<ScrollDir> scroll_dir_from_code(std::uint16_t code) noexcept;
// Direction of a unit vector (each component -1, 0 or 1); nullopt for (0, 0).
[[nodiscard]] std::optional<ScrollDir> scroll_dir_from_vector(Point v) noexcept;

struct Camera {
    std::int32_t cell_x = 0;  // top-left cell (vx, vy)
    std::int32_t cell_y = 0;
    Point offset{};  // remake extra: 0 <= x < 32, 0 <= y < 8; (0, 0) in vanilla

    // Position in map pixels.
    [[nodiscard]] Point pixel() const noexcept {
        return {cell_x * kColumnPixels + offset.x, cell_y * kRowPixels + offset.y};
    }
    // Camera at a map pixel position (floor division, so the offset is never negative).
    [[nodiscard]] static Camera from_pixel(Point p) noexcept;
    friend bool operator==(const Camera&, const Camera&) = default;
};

// Allowed range of the top-left cell, inclusive.
struct CameraBounds {
    Point min{};
    Point max{};
    friend bool operator==(const CameraBounds&, const CameraBounds&) = default;
};

// Whole cells that fit into a map view of `view` pixels: (w / 32, h / 8).
[[nodiscard]] Size visible_cells(Size view) noexcept;
// Hypothesis (see top): top-left cell 0 .. max(0, 127 - visible columns), 0 .. max(0, 121 - visible rows).
[[nodiscard]] CameraBounds camera_bounds(Size view) noexcept;

// Clamped in pixel space: the farthest position has offset 0.
[[nodiscard]] Camera clamp_camera(Camera camera, const CameraBounds& bounds) noexcept;
// Moves by `delta` map pixels, then clamps.
[[nodiscard]] Camera scroll_pixels(Camera camera, Point delta, const CameraBounds& bounds) noexcept;
// One scroll step: `step` columns and 2 * `step` rows in `dir` (step clamped to 1..99), then clamps. The pixel offset
// is kept, so in vanilla (offset 0) the camera stays on whole cells.
[[nodiscard]] Camera scroll_cells(Camera camera, ScrollDir dir, std::int32_t step, const CameraBounds& bounds) noexcept;
// Drops the pixel offset (back to whole cells, e.g. when smooth scrolling is switched off).
[[nodiscard]] Camera snap_to_cells(Camera camera) noexcept;
// Puts `cell` into the middle of a view of `view` pixels (whole cells, offset 0), then clamps.
[[nodiscard]] Camera centre_on(Point cell, Size view, const CameraBounds& bounds) noexcept;

// The renderer's viewport for a map view occupying `view` on the canvas: origin and redraw/clip rectangle = view,
// top-left cell and pixel offset from the camera. Classic main view: view = (32, 16, 448, 432).
[[nodiscard]] MapViewport make_viewport(const Camera& camera, Rect view, std::int32_t deepest_level = 15) noexcept;

}  // namespace oa4::render
