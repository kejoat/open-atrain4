#pragma once
// Modern look of a disabled (locked, greyed-out) element (#209): the normal look at kDisabledOpacity over the
// background it sits on. The framebuffer is 8-bit, so each pixel is blended in RGB with the screen's palette and
// stored as the nearest palette entry; no dither, no special grey colours. Any future disabled element calls
// dim_disabled() on its rectangle after drawing itself.
#include <algorithm>
#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>

#include "oa4/formats/palette.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/ui/canvas.hpp"

namespace oa4::ui {

// Share of the element that stays visible over the background (owner decision #209: 30 %).
inline constexpr double kDisabledOpacity = 0.30;

// `fg` over `bg` at `opacity` (0 = only bg, 1 = only fg), rounded per channel.
[[nodiscard]] constexpr formats::Rgb blend_rgb(formats::Rgb fg, formats::Rgb bg, double opacity) noexcept {
    const auto mix = [opacity](std::uint8_t f, std::uint8_t b) {
        return static_cast<std::uint8_t>(f * opacity + b * (1.0 - opacity) + 0.5);
    };
    return {mix(fg.r, bg.r), mix(fg.g, bg.g), mix(fg.b, bg.b)};
}

// Index of the palette entry closest to `c` (squared RGB distance; the lowest index wins a tie).
[[nodiscard]] constexpr std::uint8_t nearest_index(const formats::Palette& palette, formats::Rgb c) noexcept {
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

// Replaces every pixel of `area` (clipped to the framebuffer) by its look at `opacity` over the palette entry
// `background`: the pixel's colour blended with the background's, then the nearest palette entry.
inline void dim_disabled(Canvas& canvas, render::Rect area, std::uint8_t background, const formats::Palette& palette,
                         double opacity = kDisabledOpacity) {
    std::array<std::int16_t, 256> lut;
    lut.fill(-1);
    const formats::Rgb bg = palette.colors[background];
    render::Framebuffer8& fb = canvas.framebuffer();
    for (std::int32_t y = std::max(area.y, 0); y < std::min(area.y + area.h, fb.height()); ++y) {
        for (std::int32_t x = std::max(area.x, 0); x < std::min(area.x + area.w, fb.width()); ++x) {
            const std::uint8_t p = fb.at({x, y});
            std::int16_t& to = lut[p];
            if (to < 0) {
                to = p == background ? p : nearest_index(palette, blend_rgb(palette.colors[p], bg, opacity));
            }
            if (to != p) {
                canvas.pixel(x, y, static_cast<std::uint8_t>(to));
            }
        }
    }
}

}  // namespace oa4::ui
