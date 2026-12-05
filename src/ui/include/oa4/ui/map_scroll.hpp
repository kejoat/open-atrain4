#pragma once
// Scrolling the map view from input. Vanilla (ScrollOptions::classic(), the default) does only what the original
// does (ui.md 4.4): one step per scroll event - Right Shift + arrows (0xD3..0xDB), the digit keys and the pad
// buttons (0x31..0x39); auto-repeat of a held key repeats the step, no speed-up - with the movement index as step
// size and the original's clamp (render/camera.hpp). The remake extras (ADR 0007 "comfort extras are options", all off
// by default) add smooth pixel scrolling, dragging with the middle mouse button, edge scrolling and the mouse wheel. No
// SDL: the caller passes canvas coordinates and elapsed milliseconds.
#include <array>
#include <cstdint>

#include "oa4/render/camera.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/magnify.hpp"

namespace oa4::ui {

struct ScrollOptions {
    bool smooth = false;           // held keys, edge scrolling and the wheel move by pixels instead of whole steps
    bool drag = false;             // the middle mouse button drags the map
    bool edge = false;             // the map scrolls while the mouse touches the canvas edge
    bool wheel = false;            // wheel: up/down; horizontal wheel or Shift + wheel: left/right
    std::int32_t step = 1;         // movement index s (DS:0x1F0C + 2w, 1..99): s columns or 2 s rows per step
    std::int32_t speed = 480;      // smooth: pixels per second horizontally (vertically half: one cell is 32x16)
    std::int32_t repeat_ms = 125;  // step mode: interval of edge-scroll steps
    std::int32_t edge_margin = 2;  // canvas pixels from the edge that start edge scrolling

    // The original's behaviour: no extras.
    [[nodiscard]] static ScrollOptions classic() noexcept { return {}; }
    // Every extra on.
    [[nodiscard]] static ScrollOptions extras() noexcept {
        return {.smooth = true, .drag = true, .edge = true, .wheel = true};
    }
    [[nodiscard]] bool any_extra() const noexcept { return smooth || drag || edge || wheel; }
    friend bool operator==(const ScrollOptions&, const ScrollOptions&) = default;
};

class MapScroller {
public:
    explicit MapScroller(ScrollOptions options = ScrollOptions::classic()) : options_(options) {}

    [[nodiscard]] const ScrollOptions& options() const noexcept { return options_; }
    // Magnification of the map view (1..3): smooth scrolling and dragging move by canvas pixels, so their distances in
    // map pixels shrink by this factor (the picture keeps its speed on the screen).
    void set_magnify(std::int32_t factor) noexcept;
    // Switching smooth off snaps the camera back to whole cells on the next update().
    void set_options(const ScrollOptions& options) noexcept;

    // Scroll event code: 0xD3..0xDB (Right Shift + arrows, from InputRouter) or 0x31..0x39 (digit keys, pad).
    // Step mode: one step; the centre codes 0x35 / 0xD7 only clamp (returns true: the original redraws). Smooth
    // mode: the Right Shift codes are ignored (the held keys of set_key_held() scroll instead), the digit codes still
    // step. Returns true if the view must be redrawn.
    bool scroll_code(render::Camera& camera, std::uint16_t code, const render::CameraBounds& bounds) const;

    // Movement index buttons (ui.md 4.4): 0xE6 (+) / 0xE7 (-) for window 0, 0xE8 / 0xE9 for window 1 change the
    // step by one within 1..99. Returns true if the code was one of them for `window`.
    bool movement_index_code(std::uint16_t code, int window = 0) noexcept;

    // Smooth mode: a Right Shift + arrow key was pressed or released (auto-repeat events are not needed).
    void set_key_held(render::ScrollDir dir, bool held) noexcept;
    void release_keys() noexcept;
    [[nodiscard]] render::Point held_direction() const noexcept;

    // Wheel (extra): dy > 0 = away from the user = up. Notches add up (touchpads send fractions).
    bool wheel(render::Camera& camera, float dx, float dy, bool shift, const render::CameraBounds& bounds);

    // Middle-button drag (extra): the map follows the mouse; step mode moves in whole steps.
    void drag_begin(render::Point canvas) noexcept;
    bool drag_move(render::Camera& camera, render::Point canvas, const render::CameraBounds& bounds);
    void drag_end() noexcept { dragging_ = false; }
    [[nodiscard]] bool dragging() const noexcept { return dragging_; }

    // Once per frame: held keys (smooth) and edge scrolling. `mouse` in canvas pixels; `mouse_inside` = the mouse is
    // over the window. Returns true if the camera moved.
    bool update(render::Camera& camera, std::int64_t elapsed_ms, render::Point mouse, bool mouse_inside,
                render::Size canvas, const render::CameraBounds& bounds);

    // Direction of edge scrolling for a mouse position (pure; (0, 0) = none).
    [[nodiscard]] static render::Point edge_direction(render::Point mouse, render::Size canvas,
                                                      std::int32_t margin) noexcept;

private:
    // Moves by `dir` at `speed` for `elapsed_ms` (smooth), keeping the sub-pixel remainder.
    bool move_smooth(render::Camera& camera, render::Point dir, std::int64_t elapsed_ms,
                     const render::CameraBounds& bounds);

    ScrollOptions options_;
    std::array<bool, 8> held_{};
    render::Point remainder_{};  // smooth: sub-pixel rest in 1/1000 pixel
    float wheel_x_ = 0;
    float wheel_y_ = 0;
    bool dragging_ = false;
    render::Point drag_last_{};
    render::Point drag_rest_{};  // step mode: pixels not yet turned into steps
    render::Point drag_fine_{};  // magnified: canvas pixels not yet turned into map pixels
    std::int32_t magnify_ = 1;
    std::int64_t edge_timer_ms_ = -1;  // step mode: time until the next edge step; -1 = not at the edge
    bool snap_ = false;
};

}  // namespace oa4::ui

namespace oa4::ui {

// Map zoom by the mouse wheel (remake extra). The levels are the renderer's own: full size (1) and the original's half
// size (2); beyond full size the view is magnified by a whole factor (2x, 3x).
inline constexpr std::int32_t kMapZoomFull = 1;
inline constexpr std::int32_t kMapZoomHalf = 2;

// One level of the zoom: half size, full size, 2x, 3x. Magnified levels use the renderer at full size and scale its
// picture up by a whole factor (render/magnify.hpp).
struct MapZoom {
    std::int32_t zoom = kMapZoomFull;  // renderer zoom: 1 full size, 2 half size
    std::int32_t magnify = 1;          // 1..render::kMaxMagnify, only at full size
    friend bool operator==(const MapZoom&, const MapZoom&) = default;
};

// Level after `notches` wheel notches (> 0 = zoom in: half -> full -> 2x -> 3x, < 0 = zoom out), clamped to half size
// and `max_magnify` (1 = no magnified levels; clamped to 1..render::kMaxMagnify). An unknown zoom counts as full size,
// a magnification above `max_magnify` as `max_magnify`.
[[nodiscard]] MapZoom step_map_zoom(MapZoom level, std::int32_t notches, std::int32_t max_magnify = 1) noexcept;

// Adds `dy` to `rest` (touchpads send fractions) and returns the whole notches reached, keeping the fraction in `rest`.
[[nodiscard]] std::int32_t take_wheel_notches(float& rest, float dy) noexcept;

// The camera for a zoom change that keeps the map point under `anchor` (canvas pixel relative to the view's top-left)
// fixed: a canvas pixel covers zoom / magnify map pixels. Whole cells unless `smooth`; clamped with `bounds` (of the
// new level).
[[nodiscard]] render::Camera zoom_camera(const render::Camera& camera, render::Point anchor, MapZoom old_level,
                                         MapZoom new_level, const render::CameraBounds& bounds, bool smooth);

}  // namespace oa4::ui
