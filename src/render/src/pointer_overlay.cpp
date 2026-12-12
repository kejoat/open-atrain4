#include "oa4/render/pointer_overlay.hpp"

#include <cstddef>

namespace oa4::render {

bool pointer_leaves_canvas(const Presentation& where, Point raw) noexcept {
    const std::int32_t x = raw.x - kPointerHotspot;
    const std::int32_t y = raw.y - kPointerHotspot;
    return x < 0 || y < 0 || x + kPointerSize > where.logical.w || y + kPointerSize > where.logical.h;
}

Point pointer_window_pos(const Presentation& where, Point raw) noexcept {
    if (where.scale < 1 || where.smooth) {
        return {};
    }
    if (where.curvature > 0.0F) {
        // The sprite itself is not warped, only its corner follows the curve.
        return logical_to_window(where, {raw.x - kPointerHotspot, raw.y - kPointerHotspot});
    }
    return {where.dest.x + (raw.x - kPointerHotspot) * where.scale,
            where.dest.y + (raw.y - kPointerHotspot) * where.scale};
}

Rgba32Image pointer_sprite(std::span<const std::uint8_t> mask, std::span<const std::uint8_t> colour,
                           const formats::Palette& palette, std::int32_t scale) {
    constexpr std::size_t kPixels = static_cast<std::size_t>(kPointerSize) * kPointerSize;
    Rgba32Image out;
    if (scale < 1 || mask.size() != kPixels || colour.size() != kPixels) {
        return out;
    }
    out.size = {kPointerSize * scale, kPointerSize * scale};
    out.bytes.assign(out.pitch() * static_cast<std::size_t>(out.size.h), 0);  // transparent
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            const auto i = static_cast<std::size_t>(y / scale * kPointerSize + x / scale);
            if (mask[i] != 0) {
                continue;
            }
            const formats::Rgb c = palette.colors[colour[i]];
            std::uint8_t* px =
                out.bytes.data() + static_cast<std::size_t>(y) * out.pitch() + static_cast<std::size_t>(x) * 4;
            px[0] = c.r;
            px[1] = c.g;
            px[2] = c.b;
            px[3] = 0xFF;
        }
    }
    return out;
}

}  // namespace oa4::render
