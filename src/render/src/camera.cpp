// Camera math of the map view; see camera.hpp for the rules and which of them are hypotheses.
#include "oa4/render/camera.hpp"

#include <algorithm>

#include "oa4/world/map_data.hpp"

namespace oa4::render {
namespace {

constexpr std::int32_t kLastDrawn = world::kMapSize - 1;  // row/column 127 is never drawn
constexpr std::int32_t kGroundRows = 6;                   // level 3 ground: 3 x 16 pixels = 6 rows higher

constexpr std::int32_t floor_div(std::int32_t a, std::int32_t b) noexcept {
    const std::int32_t q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

}  // namespace

Point direction_vector(ScrollDir dir) noexcept {
    switch (dir) {
        case ScrollDir::up:
            return {0, -1};
        case ScrollDir::down:
            return {0, 1};
        case ScrollDir::left:
            return {-1, 0};
        case ScrollDir::right:
            return {1, 0};
        case ScrollDir::up_left:
            return {-1, -1};
        case ScrollDir::up_right:
            return {1, -1};
        case ScrollDir::down_left:
            return {-1, 1};
        case ScrollDir::down_right:
            return {1, 1};
    }
    return {};
}

std::optional<ScrollDir> scroll_dir_from_code(std::uint16_t code) noexcept {
    // ui.md 4.2: End 0xD3, Down 0xD4, PgDn 0xD5, Left 0xD6, Right 0xD8, Home 0xD9, Up 0xDA, PgUp 0xDB.
    switch (code) {
        case 0xD3:
            return ScrollDir::down_left;
        case 0xD4:
            return ScrollDir::down;
        case 0xD5:
            return ScrollDir::down_right;
        case 0xD6:
            return ScrollDir::left;
        case 0xD8:
            return ScrollDir::right;
        case 0xD9:
            return ScrollDir::up_left;
        case 0xDA:
            return ScrollDir::up;
        case 0xDB:
            return ScrollDir::up_right;
        default:
            return std::nullopt;
    }
}

std::optional<ScrollDir> scroll_dir_from_vector(Point v) noexcept {
    const std::int32_t x = std::clamp(v.x, -1, 1);
    const std::int32_t y = std::clamp(v.y, -1, 1);
    if (y < 0) {
        return x < 0 ? ScrollDir::up_left : (x > 0 ? ScrollDir::up_right : ScrollDir::up);
    }
    if (y > 0) {
        return x < 0 ? ScrollDir::down_left : (x > 0 ? ScrollDir::down_right : ScrollDir::down);
    }
    if (x != 0) {
        return x < 0 ? ScrollDir::left : ScrollDir::right;
    }
    return std::nullopt;
}

Camera Camera::from_pixel(Point p) noexcept {
    const std::int32_t cx = floor_div(p.x, kColumnPixels);
    const std::int32_t cy = floor_div(p.y, kRowPixels);
    return {.cell_x = cx, .cell_y = cy, .offset = {p.x - cx * kColumnPixels, p.y - cy * kRowPixels}};
}

Size visible_cells(Size view) noexcept {
    return {std::max(view.w, 0) / kColumnPixels, std::max(view.h, 0) / kRowPixels};
}

CameraBounds camera_bounds(Size view) noexcept {
    const Size cells = visible_cells(view);
    return {.min = {0, 0}, .max = {std::max(0, kLastDrawn - cells.w), std::max(0, kLastDrawn - kGroundRows - cells.h)}};
}

Camera clamp_camera(Camera camera, const CameraBounds& bounds) noexcept {
    const Point p = camera.pixel();
    const std::int32_t max_x = std::max(bounds.min.x, bounds.max.x);
    const std::int32_t max_y = std::max(bounds.min.y, bounds.max.y);
    return Camera::from_pixel({std::clamp(p.x, bounds.min.x * kColumnPixels, max_x * kColumnPixels),
                               std::clamp(p.y, bounds.min.y * kRowPixels, max_y * kRowPixels)});
}

Camera scroll_pixels(Camera camera, Point delta, const CameraBounds& bounds) noexcept {
    const Point p = camera.pixel();
    return clamp_camera(Camera::from_pixel({p.x + delta.x, p.y + delta.y}), bounds);
}

Camera scroll_cells(Camera camera, ScrollDir dir, std::int32_t step, const CameraBounds& bounds) noexcept {
    const std::int32_t s = std::clamp(step, 1, kMaxScrollStep);
    const Point d = direction_vector(dir);
    return scroll_pixels(camera, {d.x * s * kColumnPixels, d.y * s * 2 * kRowPixels}, bounds);
}

Camera snap_to_cells(Camera camera) noexcept {
    camera.offset = {};
    return camera;
}

Camera centre_on(Point cell, Size view, const CameraBounds& bounds) noexcept {
    const Size cells = visible_cells(view);
    return clamp_camera({.cell_x = cell.x - cells.w / 2, .cell_y = cell.y - cells.h / 2}, bounds);
}

MapViewport make_viewport(const Camera& camera, Rect view, std::int32_t deepest_level) noexcept {
    MapViewport v;
    v.cell_x = camera.cell_x;
    v.cell_y = camera.cell_y;
    v.origin = {view.x, view.y};
    v.redraw = view;
    v.deepest_level = deepest_level;
    v.scroll = camera.offset;
    return v;
}

}  // namespace oa4::render
