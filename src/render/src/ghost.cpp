// Ghost preview pixels shared by the game and the map editor (oa4/render/ghost.hpp).
#include "oa4/render/ghost.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>

#include "oa4/core/log.hpp"
#include "oa4/render/picking.hpp"

namespace oa4::render {
namespace {

constexpr formats::Rgb kRed{0xF0, 0x20, 0x20};
constexpr formats::Rgb kAmber{0xFF, 0xC0, 0x30};
constexpr formats::Rgb kGreen{0x30, 0xD0, 0x40};
constexpr int kTintPercent = 45;
constexpr std::size_t kDbRow = world::kDbLevels;  // DB.DAT: 16 sprite ids per cell type
constexpr std::size_t kDrRow = world::kDrLevels;  // DR.DAT: 12 sprite ids per track entry
constexpr std::int32_t kSideMargin = 32;          // sprites reach at most about one cell beside their diamond

bool odd_pixel(Point p) noexcept {
    return ((p.x + p.y) & 1) != 0;
}

bool inside(const Framebuffer8& fb, Point p) noexcept {
    return p.x >= 0 && p.y >= 0 && p.x < fb.width() && p.y < fb.height();
}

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

}  // namespace

// --- PaletteMixer ---------------------------------------------------------------------------------------------------

PaletteMixer::PaletteMixer(const formats::Palette& palette)
    : palette_(palette), half_(formats::Palette::kColors * formats::Palette::kColors, -1) {
    red_.fill(-1);
    amber_.fill(-1);
    green_.fill(-1);
}

std::uint8_t PaletteMixer::nearest(int r, int g, int b) const noexcept {
    int best = 0;
    int best_d = std::numeric_limits<int>::max();
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const formats::Rgb c = palette_.colors[i];
        const int dr = c.r - r;
        const int dg = c.g - g;
        const int db = c.b - b;
        const int d = dr * dr + dg * dg + db * db;
        if (d < best_d) {
            best_d = d;
            best = static_cast<int>(i);
        }
    }
    return static_cast<std::uint8_t>(best);
}

std::uint8_t PaletteMixer::half(std::uint8_t a, std::uint8_t b) {
    const auto lo = std::min(a, b);
    const auto hi = std::max(a, b);
    std::int16_t& slot = half_[static_cast<std::size_t>(lo) * formats::Palette::kColors + static_cast<std::size_t>(hi)];
    if (slot < 0) {
        const formats::Rgb x = palette_.colors[lo];
        const formats::Rgb y = palette_.colors[hi];
        slot = nearest((x.r + y.r + 1) / 2, (x.g + y.g + 1) / 2, (x.b + y.b + 1) / 2);
    }
    return static_cast<std::uint8_t>(slot);
}

std::uint8_t PaletteMixer::towards(std::array<std::int16_t, 256>& cache, std::uint8_t a, formats::Rgb to) {
    std::int16_t& slot = cache[a];
    if (slot < 0) {
        const formats::Rgb x = palette_.colors[a];
        const auto mix = [](int from, int target) {
            return (from * (100 - kTintPercent) + target * kTintPercent + 50) / 100;
        };
        slot = nearest(mix(x.r, to.r), mix(x.g, to.g), mix(x.b, to.b));
    }
    return static_cast<std::uint8_t>(slot);
}

std::uint8_t PaletteMixer::red(std::uint8_t a) {
    return towards(red_, a, kRed);
}

std::uint8_t PaletteMixer::amber(std::uint8_t a) {
    return towards(amber_, a, kAmber);
}

std::uint8_t PaletteMixer::green(std::uint8_t a) {
    return towards(green_, a, kGreen);
}

// --- drawing --------------------------------------------------------------------------------------------------------

void SavedPixels::put(Framebuffer8& fb, Point p, std::uint8_t value) {
    if (!inside(fb, p)) {
        return;
    }
    pixels_.emplace_back(p, fb.at(p));
    fb.put(p, value);
}

void SavedPixels::restore(Framebuffer8& fb) {
    for (auto it = pixels_.rbegin(); it != pixels_.rend(); ++it) {
        fb.put(it->first, it->second);
    }
    pixels_.clear();
}

namespace {
bool in_any(std::span<const Rect> rects, Point p) {
    return std::ranges::any_of(rects, [p](const Rect& r) { return r.contains(p); });
}
}  // namespace

// A UI part drawn over the pixels since they were saved owns them now: putting the old map pixel back would be the
// remnant of #375.
void SavedPixels::restore_outside(Framebuffer8& fb, std::span<const Rect> rects) {
    for (auto it = pixels_.rbegin(); it != pixels_.rend(); ++it) {
        if (!in_any(rects, it->first)) {
            fb.put(it->first, it->second);
        }
    }
    pixels_.clear();
}

void draw_ghost(Framebuffer8& fb, const GhostPicture& p, GhostStyle style, PaletteMixer* mixer,
                const PaintRegion& region, SavedPixels& saved) {
    if (!p.has_picture()) {
        return;
    }
    // Row by row over the region's runs: a row partly under a window keeps every pixel beside it (#396).
    const Rect area = intersect(p.area, {0, 0, fb.width(), fb.height()});
    for (std::int32_t cy = area.y; cy < area.y + area.h; ++cy) {
        for (const auto& [x0, x1] : region.spans(cy)) {
            for (std::int32_t cx = std::max(x0, area.x); cx < std::min(x1, area.x + area.w); ++cx) {
                const Point c{cx, cy};
                const std::int32_t x = cx - p.area.x;
                const std::int32_t y = cy - p.area.y;
                const std::uint8_t b = p.before.at({x, y});
                const std::uint8_t a = p.after.at({x, y});
                if (a == b) {
                    continue;
                }
                const std::uint8_t now = fb.at(c);
                const bool odd = odd_pixel(c);
                std::uint8_t v = now;
                switch (style) {
                    case GhostStyle::place:
                        v = mixer != nullptr ? mixer->half(a, now) : (odd ? now : a);
                        break;
                    case GhostStyle::place_faint:
                        v = mixer != nullptr ? mixer->half(mixer->half(a, now), now)
                                             : ((c.x & 1) == 0 && !odd ? a : now);
                        break;
                    case GhostStyle::place_refused:
                        v = mixer != nullptr ? mixer->half(mixer->red(a), now) : (odd ? kGhostRefusedInk : a);
                        break;
                    case GhostStyle::remove:
                        v = mixer != nullptr ? mixer->half(mixer->amber(now), a) : (odd ? kGhostHighlightInk : now);
                        break;
                    case GhostStyle::remove_refused:
                        v = mixer != nullptr ? mixer->red(now) : (odd ? kGhostRefusedInk : now);
                        break;
                    case GhostStyle::remove_ok:
                        v = mixer != nullptr ? mixer->green(now) : (odd ? kGhostOkInk : now);
                        break;
                }
                if (v != now) {
                    saved.put(fb, c, v);
                }
            }
        }
    }
}

void tint_points(Framebuffer8& fb, std::span<const Point> points, PaletteMixer* mixer, const PaintRegion& region,
                 SavedPixels& saved, bool amber) {
    for (const Point p : points) {
        if (!inside(fb, p) || !region.contains(p)) {
            continue;
        }
        const std::uint8_t now = fb.at(p);
        std::uint8_t v = now;
        if (mixer != nullptr) {
            v = amber ? mixer->amber(now) : mixer->red(now);
        } else if (odd_pixel(p)) {
            v = amber ? kGhostHighlightInk : kGhostRefusedInk;
        }
        if (v != now) {
            saved.put(fb, p, v);
        }
    }
}

std::vector<Point> changed_cells(const world::MapData& before, const world::MapData& after) {
    const world::MapFiles& a = before.files();
    const world::MapFiles& b = after.files();
    const std::vector<bool> types = changed_rows(a.db, b.db, kDbRow);
    const std::vector<bool> tracks = changed_rows(a.dr, b.dr, kDrRow);
    std::vector<Point> cells;
    if (a.mb.size() != world::kMapCells || b.mb.size() != world::kMapCells || a.mr.size() != 2 * world::kMapCells ||
        b.mr.size() != 2 * world::kMapCells) {
        OA4_LOG_ERROR("render", "ghost preview: map layers of {} / {} bytes, expected {}", a.mb.size(), b.mb.size(),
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

void render_ghost_picture(GhostPicture& out, const world::MapData& before, const world::MapData& after,
                          const MapViewport& view, const Magnifier& m, Rect clip, const MapPaint& paint) {
    out.area = {};
    const std::vector<Point> cells = changed_cells(before, after);
    if (cells.empty() || !paint) {
        return;
    }
    // The horizontal extent of the changed cells in the picture the renderer draws (source pixels when magnified).
    std::int32_t left = std::numeric_limits<std::int32_t>::max();
    std::int32_t right = std::numeric_limits<std::int32_t>::min();
    const std::span<const std::uint8_t> mh = after.files().mh;
    for (const Point c : cells) {
        const Diamond d = cell_diamond(view, mh, c, 0);
        left = std::min(left, d.corner[1].x);
        right = std::max(right, d.corner[2].x);
    }
    const Rect band =
        intersect(Rect{left - kSideMargin, view.redraw.y, right - left + 2 * kSideMargin, view.redraw.h}, view.redraw);
    if (band.empty()) {
        return;
    }
    // Both pictures at their real place (the renderer's cell range follows the redraw rectangle), only the band.
    const Size full{band.x + band.w, band.y + band.h};
    Framebuffer8 b(full, 0);
    Framebuffer8 a(full, 0);
    MapViewport v = view;
    v.redraw = band;
    paint(b, before, v);
    paint(a, after, v);
    const std::int32_t f = m.scale();
    const Rect on_canvas = intersect(f > 1 ? intersect(m.to_canvas(band), m.view) : band, clip);
    if (on_canvas.empty()) {
        return;
    }
    out.area = on_canvas;
    out.before.resize({on_canvas.w, on_canvas.h}, 0);
    out.after.resize({on_canvas.w, on_canvas.h}, 0);
    for (std::int32_t y = 0; y < on_canvas.h; ++y) {
        for (std::int32_t x = 0; x < on_canvas.w; ++x) {
            const Point c{on_canvas.x + x, on_canvas.y + y};
            const Point s = f > 1 ? m.to_source(c) : c;
            if (s.x < 0 || s.y < 0 || s.x >= full.w || s.y >= full.h) {
                continue;
            }
            out.before.put({x, y}, b.at(s));
            out.after.put({x, y}, a.at(s));
        }
    }
}

}  // namespace oa4::render
