// Info overlays on the map view (oa4/render/overlay.hpp, issue #261).
#include "oa4/render/overlay.hpp"

#include <algorithm>
#include <atomic>
#include <climits>

#include "oa4/render/picking.hpp"

namespace oa4::render {
namespace {

constexpr std::int32_t kDrawnCells = 127;  // row and column 127 are never drawn (maps.md)

// Six colours per kind (levels 1..6). Cool to hot for the land value, one hue per quantity otherwise; level 6 is the
// marker of a source (the station's own block, a factory).
using Ramp = std::array<formats::Rgb, 6>;
constexpr Ramp kLandValue{
    {{60, 120, 220}, {60, 190, 200}, {120, 200, 80}, {240, 200, 40}, {230, 60, 40}, {230, 60, 40}}};
constexpr Ramp kPopulation{
    {{250, 240, 150}, {245, 210, 90}, {235, 160, 50}, {200, 100, 30}, {140, 50, 20}, {140, 50, 20}}};
constexpr Ramp kDemand{{{190, 240, 190}, {130, 220, 130}, {60, 190, 90}, {20, 150, 70}, {0, 100, 60}, {0, 100, 60}}};
constexpr Ramp kCatchment{
    {{150, 200, 255}, {100, 160, 250}, {60, 110, 240}, {30, 60, 200}, {10, 20, 140}, {255, 230, 60}}};
constexpr Ramp kMaterial{
    {{230, 200, 150}, {210, 160, 90}, {190, 120, 50}, {150, 80, 30}, {100, 50, 20}, {220, 40, 200}}};

// The colour-blind set (#267): ramps that differ in lightness as well as in hue, with no red / green pair (land value:
// light yellow to dark violet, demand: light blue-violet to dark purple; the others already keep apart). Level 6 of the
// catchment and material kinds is a marker; both stay a saturated yellow and a magenta that do not look like the ramp.
constexpr Ramp kLandValueSafe{
    {{253, 231, 37}, {122, 209, 81}, {34, 168, 132}, {42, 120, 142}, {68, 1, 84}, {68, 1, 84}}};
constexpr Ramp kDemandSafe{
    {{237, 248, 251}, {179, 205, 227}, {140, 150, 198}, {136, 86, 167}, {129, 15, 124}, {129, 15, 124}}};

std::atomic<bool> g_colour_blind{false};

const Ramp* ramp_of(OverlayKind kind) noexcept {
    const bool safe = g_colour_blind.load(std::memory_order_relaxed);
    switch (kind) {
        case OverlayKind::land_value:
            return safe ? &kLandValueSafe : &kLandValue;
        case OverlayKind::population:
            return &kPopulation;
        case OverlayKind::demand:
            return safe ? &kDemandSafe : &kDemand;
        case OverlayKind::catchment:
            return &kCatchment;
        case OverlayKind::material:
            return &kMaterial;
        case OverlayKind::none:
            break;
    }
    return nullptr;
}

std::uint8_t nearest_entry(const formats::Palette& palette, formats::Rgb c) noexcept {
    std::uint8_t best = 0;
    std::int32_t best_d = INT32_MAX;
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const formats::Rgb p = palette.colors[i];
        const std::int32_t dr = p.r - c.r;
        const std::int32_t dg = p.g - c.g;
        const std::int32_t db = p.b - c.b;
        const std::int32_t d = dr * dr + dg * dg + db * db;
        if (d < best_d) {
            best_d = d;
            best = static_cast<std::uint8_t>(i);
        }
    }
    return best;
}

}  // namespace

bool OverlayGrid::any() const noexcept {
    return kind != OverlayKind::none && std::ranges::any_of(level, [](std::uint8_t l) { return l != 0; });
}

std::uint8_t overlay_band(std::uint32_t value, std::uint32_t max_value) noexcept {
    if (value == 0 || max_value == 0) {
        return 0;
    }
    const std::uint32_t v = std::min(value, max_value);
    return static_cast<std::uint8_t>(std::min<std::uint32_t>(1 + (v - 1) * kOverlayBands / max_value, kOverlayBands));
}

void set_overlay_colour_blind(bool on) noexcept {
    g_colour_blind.store(on, std::memory_order_relaxed);
}

bool overlay_colour_blind() noexcept {
    return g_colour_blind.load(std::memory_order_relaxed);
}

formats::Rgb overlay_colour(OverlayKind kind, int level) noexcept {
    const Ramp* ramp = ramp_of(kind);
    if (ramp == nullptr || level < 1 || level > kOverlayMarker) {
        return {};
    }
    return (*ramp)[static_cast<std::size_t>(level - 1)];
}

formats::Rgb overlay_blend(formats::Rgb fg, formats::Rgb bg, double opacity) noexcept {
    const auto mix = [opacity](std::uint8_t f, std::uint8_t b) {
        return static_cast<std::uint8_t>(f * opacity + b * (1.0 - opacity) + 0.5);
    };
    return {mix(fg.r, bg.r), mix(fg.g, bg.g), mix(fg.b, bg.b)};
}

void OverlayTinter::set_palette(const formats::Palette& palette) {
    if (have_palette_ && palette_ == palette) {
        return;
    }
    palette_ = palette;
    have_palette_ = true;
    table_kind_ = OverlayKind::none;  // the tables are rebuilt at the next apply
}

std::uint8_t OverlayTinter::mapped(OverlayKind kind, int level, std::uint8_t pixel) {
    std::int16_t& to = lut_[static_cast<std::size_t>(level)][pixel];
    if (to < 0) {
        to = nearest_entry(palette_,
                           overlay_blend(overlay_colour(kind, level), palette_.colors[pixel], kOverlayOpacity));
    }
    return static_cast<std::uint8_t>(to);
}

std::size_t OverlayTinter::apply(Framebuffer8& fb, const MapViewport& view, std::span<const std::uint8_t> mh,
                                 const OverlayGrid& grid) {
    if (!have_palette_ || !grid.any() || mh.size() < kOverlayCells) {
        return 0;
    }
    if (table_kind_ != grid.kind || table_safe_ != overlay_colour_blind()) {
        for (auto& l : lut_) {
            l.fill(-1);
        }
        table_kind_ = grid.kind;
        table_safe_ = overlay_colour_blind();
    }
    const Rect clip = intersect(view.redraw, {0, 0, fb.width(), fb.height()});
    if (clip.empty()) {
        return 0;
    }
    done_.assign(static_cast<std::size_t>(clip.w) * static_cast<std::size_t>(clip.h), 0);
    std::size_t changed = 0;
    // Front to back in view order: the cell drawn last wins a pixel (picking.hpp), so it is visited first.
    for (std::int32_t vy = kDrawnCells - 1; vy >= 0; --vy) {
        for (std::int32_t vx = kDrawnCells - 1; vx >= 0; --vx) {
            const Point cell = view.rotated ? Point{127 - vx, 127 - vy} : Point{vx, vy};
            const Diamond d = cell_diamond(view, mh, cell);
            // The corners of a sloped cell are not in top-to-bottom order.
            std::int32_t top = d.corner[0].y;
            std::int32_t bottom = top;
            for (const Point& c : d.corner) {
                top = std::min(top, c.y);
                bottom = std::max(bottom, c.y);
            }
            const std::int32_t x0 = std::max(d.corner[1].x, clip.x);
            const std::int32_t x1 = std::min(d.corner[2].x + 1, clip.x + clip.w);
            const std::int32_t y0 = std::max(top, clip.y);
            const std::int32_t y1 = std::min(bottom + 1, clip.y + clip.h);
            if (x0 >= x1 || y0 >= y1) {
                continue;
            }
            const int level = grid.level[static_cast<std::size_t>(cell.y) * 128U + static_cast<std::size_t>(cell.x)];
            for (std::int32_t y = y0; y < y1; ++y) {
                for (std::int32_t x = x0; x < x1; ++x) {
                    std::uint8_t& seen = done_[static_cast<std::size_t>(y - clip.y) * static_cast<std::size_t>(clip.w) +
                                               static_cast<std::size_t>(x - clip.x)];
                    if (seen != 0 || !diamond_contains(d, {x, y})) {
                        continue;
                    }
                    seen = 1;  // a cell without a level hides the cells behind it too
                    if (level != 0) {
                        const std::uint8_t p = fb.at({x, y});
                        const std::uint8_t q = mapped(grid.kind, level, p);
                        if (q != p) {
                            fb.put({x, y}, q);
                            ++changed;
                        }
                    }
                }
            }
        }
    }
    return changed;
}

}  // namespace oa4::render
