// Remake extra P2: the before / after pictures of the ghost preview (oa4/app/windows/map_preview.hpp).
#include "oa4/app/windows/map_preview.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "oa4/core/log.hpp"
#include "oa4/render/picking.hpp"

namespace oa4::app {
namespace {

constexpr std::size_t kDbRow = world::kDbLevels;  // DB.DAT: 16 sprite ids per cell type
constexpr std::size_t kDrRow = world::kDrLevels;  // DR.DAT: 12 sprite ids per track entry
constexpr std::int32_t kSideMargin = 32;          // sprites reach at most about one cell beside their diamond

// Rows (`row` bytes each) of `a` and `b` that differ; empty when the layers have other sizes than expected.
std::vector<bool> changed_rows(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b,
                               std::size_t row) {
    if (a.size() != b.size() || a.size() % row != 0) {
        return {};
    }
    std::vector<bool> out(a.size() / row, false);
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i] != b[i]) {
            out[i / row] = true;
        }
    }
    return out;
}

std::uint16_t mr_word(const std::vector<std::uint8_t>& mr, std::size_t i) {
    return static_cast<std::uint16_t>(static_cast<unsigned>(mr[2 * i]) | (static_cast<unsigned>(mr[2 * i + 1]) << 8U));
}

render::Rect intersect(render::Rect a, render::Rect b) {
    const std::int32_t x1 = std::max(a.x, b.x);
    const std::int32_t y1 = std::max(a.y, b.y);
    const std::int32_t x2 = std::min(a.x + a.w, b.x + b.w);
    const std::int32_t y2 = std::min(a.y + a.h, b.y + b.h);
    return x2 > x1 && y2 > y1 ? render::Rect{x1, y1, x2 - x1, y2 - y1} : render::Rect{};
}

}  // namespace

std::vector<render::Point> changed_cells(const world::MapData& before, const world::MapData& after) {
    const world::MapFiles& a = before.files();
    const world::MapFiles& b = after.files();
    const std::vector<bool> types = changed_rows(a.db, b.db, kDbRow);
    const std::vector<bool> tracks = changed_rows(a.dr, b.dr, kDrRow);
    std::vector<render::Point> cells;
    if (a.mb.size() != world::kMapCells || b.mb.size() != world::kMapCells || a.mr.size() != 2 * world::kMapCells ||
        b.mr.size() != 2 * world::kMapCells) {
        OA4_LOG_ERROR("app", "ghost preview: map layers of {} / {} bytes, expected {}", a.mb.size(), b.mb.size(),
                      world::kMapCells);
        return cells;
    }
    const auto differs = [](const std::vector<std::uint8_t>& x, const std::vector<std::uint8_t>& y, std::size_t i) {
        return i < x.size() && i < y.size() && x[i] != y[i];
    };
    for (std::size_t i = 0; i < world::kMapCells; ++i) {
        const std::uint16_t mr = mr_word(b.mr, i);
        bool changed = a.mb[i] != b.mb[i] || mr_word(a.mr, i) != mr || differs(a.mh, b.mh, i) || differs(a.ma, b.ma, i);
        if (!changed) {
            const std::size_t type =
                static_cast<std::size_t>(b.mb[i]) + ((static_cast<std::size_t>(mr) >> 12U & 3U) << 8U);
            const std::size_t track = static_cast<std::size_t>(mr) & 0x3FFU;
            changed = (type < types.size() && types[type]) || (track < tracks.size() && tracks[track]);
        }
        if (changed) {
            cells.push_back(
                {static_cast<std::int32_t>(i % world::kMapSize), static_cast<std::int32_t>(i / world::kMapSize)});
        }
    }
    return cells;
}

void render_preview(MapPreview& out, const world::MapData& before, const world::MapData& after,
                    const render::MapViewport& view, const render::Magnifier& m, render::Rect clip,
                    const MapPaint& paint) {
    out.area = {};
    const std::vector<render::Point> cells = changed_cells(before, after);
    if (cells.empty() || !paint) {
        return;
    }
    // The horizontal extent of the changed cells in the picture the renderer draws (source pixels when magnified).
    std::int32_t left = std::numeric_limits<std::int32_t>::max();
    std::int32_t right = std::numeric_limits<std::int32_t>::min();
    const std::span<const std::uint8_t> mh = after.files().mh;
    for (const render::Point c : cells) {
        const render::Diamond d = render::cell_diamond(view, mh, c, 0);
        left = std::min(left, d.corner[1].x);
        right = std::max(right, d.corner[2].x);
    }
    const render::Rect band = intersect(
        render::Rect{left - kSideMargin, view.redraw.y, right - left + 2 * kSideMargin, view.redraw.h}, view.redraw);
    if (band.empty()) {
        return;
    }
    // Both pictures at their real place (the renderer's cell range follows the redraw rectangle), only the band.
    const render::Size full{band.x + band.w, band.y + band.h};
    render::Framebuffer8 b(full, 0);
    render::Framebuffer8 a(full, 0);
    render::MapViewport v = view;
    v.redraw = band;
    paint(b, before, v);
    paint(a, after, v);
    const std::int32_t f = m.scale();
    const render::Rect on_canvas = intersect(f > 1 ? intersect(m.to_canvas(band), m.view) : band, clip);
    if (on_canvas.empty()) {
        return;
    }
    out.area = on_canvas;
    out.before.resize({on_canvas.w, on_canvas.h}, 0);
    out.after.resize({on_canvas.w, on_canvas.h}, 0);
    for (std::int32_t y = 0; y < on_canvas.h; ++y) {
        for (std::int32_t x = 0; x < on_canvas.w; ++x) {
            const render::Point c{on_canvas.x + x, on_canvas.y + y};
            const render::Point s = f > 1 ? m.to_source(c) : c;
            if (s.x < 0 || s.y < 0 || s.x >= full.w || s.y >= full.h) {
                continue;
            }
            out.before.put({x, y}, b.at(s));
            out.after.put({x, y}, a.at(s));
        }
    }
}

}  // namespace oa4::app
