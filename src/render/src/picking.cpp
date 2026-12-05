#include "oa4/render/picking.hpp"

#include <algorithm>

#include "oa4/world/map_data.hpp"

namespace oa4::render {

namespace {

constexpr std::int32_t kLast = world::kMapSize - 1;
constexpr std::int32_t kDrawnLast = world::kMapSize - 2;  // row/column 127 is never drawn (maps.md)

int view_height(std::span<const std::uint8_t> mh, std::int32_t x, std::int32_t y, bool rotated) noexcept {
    x = std::clamp(x, 0, kLast);
    y = std::clamp(y, 0, kLast);
    if (!rotated) {
        const auto i = static_cast<std::size_t>(y) * world::kMapSize + static_cast<std::size_t>(x);
        return i < mh.size() ? (mh[i] & 0x3F) : 0;
    }
    const auto i = static_cast<std::size_t>(kLast - y) * world::kMapSize + static_cast<std::size_t>(kLast - x) + 1;
    return i < mh.size() ? (mh[i] & 0x3F) : 0;
}

// Virtual full-size position -> canvas pixel (half size: scaled about the view origin).
Point to_screen(const MapViewport& view, Point v) noexcept {
    if (view.zoom != 2) {
        return v;
    }
    return {(v.x - view.origin.x) / 2 + view.origin.x, (v.y - view.origin.y) / 2 + view.origin.y};
}

Diamond view_diamond(const MapViewport& view, Point view_cell, const std::array<int, 4>& c) noexcept {
    const Point at = cell_screen_position(view, view_cell.x, view_cell.y);
    const auto y_of = [&](int base, int h) { return at.y + base - kQuarterPixels * h; };
    Diamond d;
    d.corner[0] = to_screen(view, {at.x + 16, y_of(0, c[0])});
    d.corner[1] = to_screen(view, {at.x, y_of(kCornerBaseY, c[1])});
    d.corner[2] = to_screen(view, {at.x + 32, y_of(kCornerBaseY, c[2])});
    d.corner[3] = to_screen(view, {at.x + 16, y_of(2 * kCornerBaseY, c[3])});
    return d;
}

std::array<int, 4> pick_corners(const MapViewport& view, std::span<const std::uint8_t> mh, Point view_cell,
                                std::optional<std::int32_t> working_level) noexcept {
    if (working_level) {
        const int h = 4 * std::clamp(*working_level, 0, kMaxPickLevel);
        return {h, h, h, h};
    }
    std::array<int, 4> c = view_corner_heights(mh, view_cell.x, view_cell.y, view.rotated);
    const int cap = 4 * std::clamp(view.deepest_level, 0, 15);
    for (int& v : c) {
        v = std::min(v, cap);
    }
    return c;
}

Point mirror(Point cell, bool rotated) noexcept {
    return rotated ? Point{kLast - cell.x, kLast - cell.y} : cell;
}

}  // namespace

std::array<int, 4> view_corner_heights(std::span<const std::uint8_t> mh, std::int32_t x, std::int32_t y,
                                       bool rotated) noexcept {
    const std::int32_t xs = x + (y & 1);
    return {view_height(mh, xs, y - 1, rotated), view_height(mh, x, y, rotated), view_height(mh, x + 1, y, rotated),
            view_height(mh, xs, y + 1, rotated)};
}

Diamond cell_diamond(const MapViewport& view, std::span<const std::uint8_t> mh, Point cell,
                     std::optional<std::int32_t> working_level) noexcept {
    const Point vc = mirror(cell, view.rotated);
    return view_diamond(view, vc, pick_corners(view, mh, vc, working_level));
}

bool diamond_contains(const Diamond& d, Point p) noexcept {
    // Pixel centres in doubled coordinates, so no centre lies exactly on an edge of a flat diamond.
    const auto& [top, left, right, bottom] = d.corner;
    const std::int64_t px = 2 * static_cast<std::int64_t>(p.x) + 1;
    const std::int64_t py = 2 * static_cast<std::int64_t>(p.y) + 1;
    if (px <= 2 * static_cast<std::int64_t>(left.x) || px >= 2 * static_cast<std::int64_t>(right.x)) {
        return false;
    }
    // Edge from a to b evaluated at px: y(px) * 2 * (b.x - a.x), compared with py * (b.x - a.x) (b.x > a.x).
    const auto above = [&](Point a, Point b) {  // the centre lies below (or on) the line a-b
        const std::int64_t dx = b.x - a.x;
        const std::int64_t line2 = 2 * static_cast<std::int64_t>(a.y) * dx + (px - 2 * a.x) * (b.y - a.y);
        return py * dx >= line2;
    };
    const auto below = [&](Point a, Point b) {  // the centre lies above the line a-b
        const std::int64_t dx = b.x - a.x;
        const std::int64_t line2 = 2 * static_cast<std::int64_t>(a.y) * dx + (px - 2 * a.x) * (b.y - a.y);
        return py * dx < line2;
    };
    if (px < 2 * static_cast<std::int64_t>(top.x)) {
        return top.x > left.x && above(left, top) && below(left, bottom);
    }
    return right.x > top.x && above(top, right) && below(bottom, right);
}

std::optional<Pick> pick_cell(const MapViewport& view, std::span<const std::uint8_t> mh, Point p,
                              std::optional<std::int32_t> working_level) noexcept {
    if (!view.redraw.contains(p) || mh.size() < static_cast<std::size_t>(world::kMapCells)) {
        return std::nullopt;
    }
    const CellRange range = redraw_cells(view);
    const std::int32_t y0 = std::max(range.y0, 0);
    const std::int32_t y1 = std::min(range.y1, kDrawnLast + 1);
    const std::int32_t x0 = std::max(range.x0, 0);
    const std::int32_t x1 = std::min(range.x1, kDrawnLast + 1);
    // Front to back: the renderer draws rows top to bottom (and levels upwards), so the last row drawn is in front.
    for (std::int32_t y = y1 - 1; y >= y0; --y) {
        for (std::int32_t x = x0; x < x1; ++x) {
            const Point vc{x, y};
            const std::array<int, 4> c = pick_corners(view, mh, vc, working_level);
            if (diamond_contains(view_diamond(view, vc, c), p)) {
                return Pick{.cell = mirror(vc, view.rotated), .corners = c};
            }
        }
    }
    return std::nullopt;
}

}  // namespace oa4::render
