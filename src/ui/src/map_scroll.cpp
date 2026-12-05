// Map scrolling from input; vanilla rules and extras as described in map_scroll.hpp.
#include "oa4/ui/map_scroll.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "oa4/core/log.hpp"

namespace oa4::ui {
namespace {

using render::Camera;
using render::CameraBounds;
using render::Point;

constexpr std::int32_t kMilli = 1000;

// Smooth scrolling keeps any row as the top row; vanilla clamps to even rows.
CameraBounds effective(const CameraBounds& bounds, bool smooth) noexcept {
    CameraBounds b = bounds;
    b.even_rows = bounds.even_rows && !smooth;
    return b;
}

bool apply(Camera& camera, const Camera& moved) {
    if (moved == camera) {
        return false;
    }
    camera = moved;
    return true;
}

}  // namespace

void MapScroller::set_magnify(std::int32_t factor) noexcept {
    magnify_ = std::clamp(factor, 1, render::kMaxMagnify);
    drag_fine_ = {};
    remainder_ = {};
}

void MapScroller::set_options(const ScrollOptions& options) noexcept {
    if (options_.smooth && !options.smooth) {
        snap_ = true;
    }
    options_ = options;
    options_.step = std::clamp(options_.step, 1, render::kMaxScrollStep);
    if (!options_.smooth) {
        release_keys();
    }
    if (!options_.drag) {
        dragging_ = false;
    }
}

bool MapScroller::scroll_code(Camera& camera, std::uint16_t code, const CameraBounds& bounds) const {
    const bool digit = code >= 0x31 && code <= 0x39;
    if (render::is_scroll_centre_code(code)) {
        apply(camera, render::clamp_camera(camera, effective(bounds, options_.smooth)));
        return true;
    }
    const auto dir = render::scroll_dir_from_code(code);
    if (!dir || (options_.smooth && !digit)) {
        return false;
    }
    const bool moved =
        apply(camera, render::scroll_cells(camera, *dir, options_.step, effective(bounds, options_.smooth)));
    OA4_LOG_DEBUG("ui", "map scroll code {:#x}: top-left cell ({}, {}){}", code, camera.cell_x, camera.cell_y,
                  moved ? "" : " (at the edge)");
    return moved;
}

bool MapScroller::movement_index_code(std::uint16_t code, int window) noexcept {
    const std::uint16_t plus = window == 0 ? 0xE6 : 0xE8;
    if (code != plus && code != plus + 1) {
        return false;
    }
    options_.step = std::clamp(options_.step + (code == plus ? 1 : -1), 1, render::kMaxScrollStep);
    OA4_LOG_DEBUG("ui", "movement index of window {}: {}", window, options_.step);
    return true;
}

void MapScroller::set_key_held(render::ScrollDir dir, bool held) noexcept {
    held_[static_cast<std::size_t>(dir)] = held && options_.smooth;
}

void MapScroller::release_keys() noexcept {
    held_.fill(false);
    remainder_ = {};
}

Point MapScroller::held_direction() const noexcept {
    Point sum{};
    for (std::size_t i = 0; i < held_.size(); ++i) {
        if (held_[i]) {
            const Point d = render::direction_vector(static_cast<render::ScrollDir>(i));
            sum.x += d.x;
            sum.y += d.y;
        }
    }
    return {std::clamp(sum.x, -1, 1), std::clamp(sum.y, -1, 1)};
}

bool MapScroller::move_smooth(Camera& camera, Point dir, std::int64_t elapsed_ms, const CameraBounds& bounds) {
    if (dir == Point{}) {
        remainder_ = {};
        return false;
    }
    const std::int64_t ms = std::clamp<std::int64_t>(elapsed_ms, 0, 250);  // a stalled frame must not jump far
    const std::int64_t speed = std::max(options_.speed / magnify_, 1);     // magnified: the same speed on the screen
    // Thousandths of a pixel; vertical speed is half (a cell is 32 x 16 pixels).
    const std::int64_t mx = remainder_.x + dir.x * speed * ms;
    const std::int64_t my = remainder_.y + dir.y * speed * ms / 2;
    const auto px = static_cast<std::int32_t>(mx / kMilli);
    const auto py = static_cast<std::int32_t>(my / kMilli);
    remainder_ = {static_cast<std::int32_t>(mx % kMilli), static_cast<std::int32_t>(my % kMilli)};
    return apply(camera, render::scroll_pixels(camera, {px, py}, effective(bounds, true)));
}

bool MapScroller::wheel(Camera& camera, float dx, float dy, bool shift, const CameraBounds& bounds) {
    if (!options_.wheel) {
        return false;
    }
    // Wheel away (dy > 0) scrolls up; Shift turns the vertical wheel into horizontal scrolling.
    wheel_x_ += shift ? -dy : dx;
    wheel_y_ += shift ? 0.0F : -dy;
    const float notch_x = std::trunc(wheel_x_);
    const float notch_y = std::trunc(wheel_y_);
    if (options_.smooth) {
        // One notch = one step's distance, fractions move proportionally.
        const auto px = static_cast<std::int32_t>(std::lround(wheel_x_ * static_cast<float>(32 * options_.step)));
        const auto py = static_cast<std::int32_t>(std::lround(wheel_y_ * static_cast<float>(16 * options_.step)));
        wheel_x_ = wheel_y_ = 0;
        return apply(camera, render::scroll_pixels(camera, {px, py}, effective(bounds, true)));
    }
    wheel_x_ -= notch_x;
    wheel_y_ -= notch_y;
    bool moved = false;
    const auto steps_x = static_cast<std::int32_t>(notch_x);
    const auto steps_y = static_cast<std::int32_t>(notch_y);
    for (std::int32_t i = 0; i < std::abs(steps_x); ++i) {
        moved |=
            apply(camera, render::scroll_cells(camera, steps_x < 0 ? render::ScrollDir::left : render::ScrollDir::right,
                                               options_.step, effective(bounds, false)));
    }
    for (std::int32_t i = 0; i < std::abs(steps_y); ++i) {
        moved |=
            apply(camera, render::scroll_cells(camera, steps_y < 0 ? render::ScrollDir::up : render::ScrollDir::down,
                                               options_.step, effective(bounds, false)));
    }
    return moved;
}

void MapScroller::drag_begin(Point canvas) noexcept {
    if (!options_.drag) {
        return;
    }
    dragging_ = true;
    drag_last_ = canvas;
    drag_rest_ = {};
    drag_fine_ = {};
}

bool MapScroller::drag_move(Camera& camera, Point canvas, const CameraBounds& bounds) {
    if (!dragging_) {
        return false;
    }
    // The map follows the mouse: moving the mouse right shows cells further left.
    Point delta{drag_last_.x - canvas.x, drag_last_.y - canvas.y};
    drag_last_ = canvas;
    if (magnify_ > 1) {  // canvas pixels -> map pixels, keeping the rest for the next move
        drag_fine_ = {drag_fine_.x + delta.x, drag_fine_.y + delta.y};
        delta = {drag_fine_.x / magnify_, drag_fine_.y / magnify_};
        drag_fine_ = {drag_fine_.x - delta.x * magnify_, drag_fine_.y - delta.y * magnify_};
    }
    if (options_.smooth) {
        return apply(camera, render::scroll_pixels(camera, delta, effective(bounds, true)));
    }
    drag_rest_.x += delta.x;
    drag_rest_.y += delta.y;
    const std::int32_t step_x = render::kColumnPixels * options_.step;
    const std::int32_t step_y = 2 * render::kRowPixels * options_.step;
    const std::int32_t sx = drag_rest_.x / step_x;
    const std::int32_t sy = drag_rest_.y / step_y;
    drag_rest_.x -= sx * step_x;
    drag_rest_.y -= sy * step_y;
    return apply(camera, render::scroll_pixels(camera, {sx * step_x, sy * step_y}, effective(bounds, false)));
}

Point MapScroller::edge_direction(Point mouse, render::Size canvas, std::int32_t margin) noexcept {
    const std::int32_t m = std::max(margin, 0);
    Point d{};
    if (mouse.x <= m) {
        d.x = -1;
    } else if (mouse.x >= canvas.w - 1 - m) {
        d.x = 1;
    }
    if (mouse.y <= m) {
        d.y = -1;
    } else if (mouse.y >= canvas.h - 1 - m) {
        d.y = 1;
    }
    return d;
}

bool MapScroller::update(Camera& camera, std::int64_t elapsed_ms, Point mouse, bool mouse_inside, render::Size canvas,
                         const CameraBounds& bounds) {
    bool moved = false;
    if (snap_) {
        snap_ = false;
        moved |= apply(camera, render::clamp_camera(render::snap_to_cells(camera), effective(bounds, false)));
    }
    const Point edge =
        (options_.edge && mouse_inside && !dragging_) ? edge_direction(mouse, canvas, options_.edge_margin) : Point{};
    if (options_.smooth) {
        Point dir = held_direction();
        dir = {std::clamp(dir.x + edge.x, -1, 1), std::clamp(dir.y + edge.y, -1, 1)};
        return move_smooth(camera, dir, elapsed_ms, bounds) || moved;
    }
    if (edge == Point{}) {
        edge_timer_ms_ = -1;
        return moved;
    }
    // Step mode: a step right away when the mouse reaches the edge, then one every repeat_ms.
    edge_timer_ms_ = edge_timer_ms_ < 0 ? 0 : edge_timer_ms_ - std::clamp<std::int64_t>(elapsed_ms, 0, 250);
    while (edge_timer_ms_ <= 0) {
        if (const auto dir = render::scroll_dir_from_vector(edge)) {
            moved |= apply(camera, render::scroll_cells(camera, *dir, options_.step, effective(bounds, false)));
        }
        edge_timer_ms_ += std::max(options_.repeat_ms, 1);
    }
    return moved;
}

}  // namespace oa4::ui

namespace oa4::ui {

MapZoom step_map_zoom(MapZoom level, std::int32_t notches, std::int32_t max_magnify) noexcept {
    // Steps 0 = half size, 1 = full size, 2.. = magnified; zoom in = one step up.
    const std::int32_t top = std::clamp(max_magnify, 1, render::kMaxMagnify);
    const std::int32_t current = level.zoom == kMapZoomHalf ? 0 : std::clamp(level.magnify, 1, top);
    const std::int32_t next = std::clamp(current + notches, 0, top);
    return next == 0 ? MapZoom{.zoom = kMapZoomHalf, .magnify = 1} : MapZoom{.zoom = kMapZoomFull, .magnify = next};
}

std::int32_t take_wheel_notches(float& rest, float dy) noexcept {
    rest += dy;
    const float whole = std::trunc(rest);
    rest -= whole;
    return static_cast<std::int32_t>(whole);
}

render::Camera zoom_camera(const render::Camera& camera, render::Point anchor, MapZoom old_level, MapZoom new_level,
                           const render::CameraBounds& bounds, bool smooth) {
    // Map pixels from the view's top-left corner to the anchor at a level: anchor * zoom / magnify.
    const auto reach = [anchor](MapZoom l) {
        const std::int32_t m = std::max(l.magnify, 1);
        return Point{anchor.x * l.zoom / m, anchor.y * l.zoom / m};
    };
    const Point cam = camera.pixel();
    const Point from = reach(old_level);
    const Point to = reach(new_level);
    Camera moved = Camera::from_pixel({cam.x + from.x - to.x, cam.y + from.y - to.y});
    if (!smooth) {
        moved = render::snap_to_cells(moved);
    }
    return render::clamp_camera(moved, effective(bounds, smooth));
}

}  // namespace oa4::ui
