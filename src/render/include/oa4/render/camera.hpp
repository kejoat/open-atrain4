#pragma once
// Camera of a map window: the top-left cell (vx, vy) of docs/spec/formats/maps.md ("The isometric view") plus a
// sub-cell pixel offset for the remake's smooth scrolling (always 0 in vanilla). Pure integer functions, no SDL.
//
// Map pixel space: the camera's position is (vx * 32 + offset.x, vy * 8 + offset.y). One column moves the picture
// 32 pixels, one row 8 pixels; the row stagger ((y & 1) * 16) is absolute, so any row works as the top row.
//
// Vanilla rules (maps.md "Camera limits", ui.md 4.4): one step moves the top-left cell by (+-s, 0) columns or
// (0, +-2s) rows (diagonals both), s = the window's movement index 1..99; after every change the camera is clamped
// with the original's formula (`1e19:0248`) and the top row is made even.
#include <cstdint>
#include <optional>

#include "oa4/render/geometry.hpp"
#include "oa4/render/map_view.hpp"

namespace oa4::render {

inline constexpr std::int32_t kColumnPixels = 32;   // horizontal pixels per column
inline constexpr std::int32_t kRowPixels = 8;       // vertical pixels per row
inline constexpr std::int32_t kMaxScrollStep = 99;  // largest movement index of the satellite panel

// The eight scroll directions (ui.md 4.4; Home/PgUp/End/PgDn and the digit keys 7/9/1/3 are the diagonals).
enum class ScrollDir : std::uint8_t { up, down, left, right, up_left, up_right, down_left, down_right };

// Unit vector of a direction (x right, y down).
[[nodiscard]] Point direction_vector(ScrollDir dir) noexcept;
// Scroll event code -> direction (ui.md 4.4): Right Shift + arrows 0xD3..0xDB and the digit keys / pad buttons
// 0x31..0x39. The centre codes 0xD7 and 0x35 (only clamp and redraw) and all other codes give nullopt.
[[nodiscard]] std::optional<ScrollDir> scroll_dir_from_code(std::uint16_t code) noexcept;
// True for the centre codes 0x35 and 0xD7: no move, only clamp and redraw.
[[nodiscard]] constexpr bool is_scroll_centre_code(std::uint16_t code) noexcept {
    return code == 0x35 || code == 0xD7;
}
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
    bool even_rows = true;  // vanilla: bit 0 of the top row is cleared after clamping (smooth scrolling: false)
    friend bool operator==(const CameraBounds&, const CameraBounds&) = default;
};

// Situations of `1e19:0248` beyond the plain main view.
struct CameraLimitOptions {
    bool single_window = true;  // false: window 0 or 1 of the dual mode
    // Window 0 in dual mode: DS:0x2E46 + 6a1a:4B28 (both limits move by -z * (value / 32)); nullopt otherwise.
    std::optional<std::int32_t> dual_shift{};
};

// Whole cells that fit into a map view of `view` pixels: (w / 32, h / 8).
[[nodiscard]] Size visible_cells(Size view) noexcept;
// The original's clamp range (maps.md "Camera limits") for a view rectangle l = view.x, r = view.x + view.w (the
// satellite panel's x), t = view.y, b = view.y + view.h and zoom z (1 or 2), with C division:
// x 1 .. (l - r) / (32 / z) + 125, y 0 .. ((t - b) / 8) z - ((b - t) mod 8 != 0) + 115; l = 128 in a single window
// moves the x range by -3z. Classic main view: x 1..111, y 0..61 (60 after clearing bit 0) at full size.
[[nodiscard]] CameraBounds camera_limits(Rect view, std::int32_t zoom = 1, const CameraLimitOptions& options = {});
// camera_limits() of a view of `view` pixels at the Classic origin (32, 16); zoom 1 = full size, 2 = half size.
[[nodiscard]] CameraBounds camera_bounds(Size view, std::int32_t zoom = 1) noexcept;

// Clamped in pixel space (the farthest position has offset 0); with bounds.even_rows bit 0 of the row is cleared.
[[nodiscard]] Camera clamp_camera(Camera camera, const CameraBounds& bounds) noexcept;
// Moves by `delta` map pixels, then clamps.
[[nodiscard]] Camera scroll_pixels(Camera camera, Point delta, const CameraBounds& bounds) noexcept;
// One scroll step: `step` columns and 2 * `step` rows in `dir` (step clamped to 1..99), then clamps. The pixel offset
// is kept, so in vanilla (offset 0) the camera stays on whole cells.
[[nodiscard]] Camera scroll_cells(Camera camera, ScrollDir dir, std::int32_t step, const CameraBounds& bounds) noexcept;
// Drops the pixel offset (back to whole cells, e.g. when smooth scrolling is switched off).
[[nodiscard]] Camera snap_to_cells(Camera camera) noexcept;
// Puts `cell` into the middle of a view of `view` pixels (whole cells, offset 0), then clamps (remake helper).
[[nodiscard]] Camera centre_on(Point cell, Size view, const CameraBounds& bounds) noexcept;

// The camera of the 180 degree picture (maps.md "180 degree view"): vx' = 2 (64 - z l/32) - vx - z (r - l)/32,
// vy' = 118 - vy - H with H = z (b - t)/8 (vy' = 114 - H if vy' + H > 114), then clamped with `bounds`.
[[nodiscard]] Camera rotated_camera(const Camera& camera, Rect view, std::int32_t zoom,
                                    const CameraBounds& bounds) noexcept;

// The renderer's viewport for a map view occupying `view` on the canvas: origin and redraw/clip rectangle = view,
// top-left cell and pixel offset from the camera. Classic main view: view = (32, 16, 448, 432).
[[nodiscard]] MapViewport make_viewport(const Camera& camera, Rect view, std::int32_t deepest_level = 15,
                                        std::int32_t zoom = 1, bool rotated = false) noexcept;

}  // namespace oa4::render
