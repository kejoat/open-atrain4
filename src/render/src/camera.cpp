// Camera math of the map view (maps.md "Camera limits", "180 degree view"; ui.md 4.4); see camera.hpp.
#include "oa4/render/camera.hpp"

#include <algorithm>

namespace oa4::render {
namespace {

constexpr std::int32_t floor_div(std::int32_t a, std::int32_t b) noexcept {
    const std::int32_t q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

constexpr std::int32_t kViewTop = 16;  // top of the Classic main view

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
    // ui.md 4.4: End 0xD3, Down 0xD4, PgDn 0xD5, Left 0xD6, Right 0xD8, Home 0xD9, Up 0xDA, PgUp 0xDB; the digit
    // keys and pad buttons 0x31..0x39 follow the same number-pad layout (1 = down-left .. 9 = up-right).
    if (code >= 0x31 && code <= 0x39) {
        code = static_cast<std::uint16_t>(code - 0x31 + 0xD3);
    }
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

CameraBounds camera_limits(Rect view, std::int32_t zoom, const CameraLimitOptions& options) {
    // C division throughout (truncation toward zero), as the original computes it.
    const std::int32_t z = zoom == 2 ? 2 : 1;
    const std::int32_t l = view.x;
    const std::int32_t r = view.x + view.w;
    const std::int32_t t = view.y;
    const std::int32_t b = view.y + view.h;
    CameraBounds out;
    out.min = {1, 0};
    out.max = {(l - r) / (kColumnPixels / z) + 125,
               ((t - b) / kRowPixels) * z - ((b - t) % kRowPixels != 0 ? 1 : 0) + 115};
    if (l == 128 && options.single_window) {  // both left sub-menus open
        out.min.x -= 3 * z;
        out.max.x -= 3 * z;
    }
    if (options.dual_shift) {
        const std::int32_t shift = z * (*options.dual_shift / kColumnPixels);
        out.min.x -= shift;
        out.max.x -= shift;
    }
    return out;
}

CameraBounds camera_bounds(Size view, std::int32_t zoom) noexcept {
    return camera_limits({kColumnPixels, kViewTop, view.w, view.h}, zoom);
}

Camera clamp_camera(Camera camera, const CameraBounds& bounds) noexcept {
    const Point p = camera.pixel();
    // A view larger than the map has max < min: the minimum wins.
    const std::int32_t max_x = std::max(bounds.min.x, bounds.max.x);
    const std::int32_t max_y = std::max(bounds.min.y, bounds.max.y);
    Camera c = Camera::from_pixel({std::clamp(p.x, bounds.min.x * kColumnPixels, max_x * kColumnPixels),
                                   std::clamp(p.y, bounds.min.y * kRowPixels, max_y * kRowPixels)});
    if (bounds.even_rows) {
        c.cell_y &= ~1;  // the top row is always even, so the stagger of the view never changes
    }
    return c;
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

Camera rotated_camera(const Camera& camera, Rect view, std::int32_t zoom, const CameraBounds& bounds) noexcept {
    const std::int32_t z = zoom == 2 ? 2 : 1;
    const std::int32_t l = view.x;
    const std::int32_t r = view.x + view.w;
    const std::int32_t h = z * (view.h / kRowPixels);
    Camera c{.cell_x = 2 * (64 - z * (l / kColumnPixels)) - camera.cell_x - z * ((r - l) / kColumnPixels),
             .cell_y = 118 - camera.cell_y - h};
    if (c.cell_y + h > 114) {
        c.cell_y = 114 - h;
    }
    return clamp_camera(c, bounds);
}

MapViewport make_viewport(const Camera& camera, Rect view, std::int32_t deepest_level, std::int32_t zoom,
                          bool rotated) noexcept {
    MapViewport v;
    v.cell_x = camera.cell_x;
    v.cell_y = camera.cell_y;
    v.origin = {view.x, view.y};
    v.redraw = view;
    v.deepest_level = deepest_level;
    v.zoom = zoom;
    v.rotated = rotated;
    v.scroll = camera.offset;
    return v;
}

}  // namespace oa4::render
