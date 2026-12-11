#include "oa4/render/focus_view.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

namespace oa4::render {

FocusPresentation focus_presentation(Size output, const FocusView& view, float curvature) noexcept {
    FocusPresentation p;
    const Rect a = view.area;
    const Size d = view.display;
    if (output.w <= 0 || output.h <= 0 || a.w <= 0 || a.h <= 0 || d.w <= 0 || d.h <= 0) {
        p.image.logical = {std::max(a.w, 0), std::max(a.h, 0)};
        p.mouse.logical = p.image.logical;
        return p;
    }
    // The display shape as large as the window allows (compare output.w / d.w with output.h / d.h without division).
    Size size{};
    if (std::int64_t{output.w} * d.h <= std::int64_t{output.h} * d.w) {
        size = {output.w, static_cast<std::int32_t>(std::int64_t{output.w} * d.h / d.w)};
    } else {
        size = {static_cast<std::int32_t>(std::int64_t{output.h} * d.w / d.h), output.h};
    }
    size = {std::max(size.w, 1), std::max(size.h, 1)};
    const Rect dest{(output.w - size.w) / 2, (output.h - size.h) / 2, size.w, size.h};
    p.prescale = std::max(1, std::min(size.w / a.w, size.h / a.h));
    const Size image{a.w * p.prescale, a.h * p.prescale};
    const bool smooth = image != size;
    p.image = {.logical = image, .dest = dest, .scale = smooth ? 0 : 1, .smooth = smooth, .curvature = curvature};
    p.mouse = {.logical = {a.w, a.h}, .dest = dest, .scale = 0, .smooth = smooth, .curvature = curvature};
    return p;
}

Point focus_to_canvas(const FocusPresentation& presentation, const FocusView& view, Point window_pixel) noexcept {
    const Point p = clamp_to_logical(presentation.mouse, window_to_logical(presentation.mouse, window_pixel));
    return {view.area.x + p.x, view.area.y + p.y};
}

void crop_scaled(const Rgba32Image& src, std::int32_t src_scale, Rect area, std::int32_t k, Rgba32Image& out) {
    src_scale = std::max(src_scale, 1);
    k = std::max(k, 1);
    out.size = {std::max(area.w, 0) * k, std::max(area.h, 0) * k};
    out.bytes.assign(out.pitch() * static_cast<std::size_t>(out.size.h), 0);
    for (std::size_t i = 3; i < out.bytes.size(); i += 4) {
        out.bytes[i] = 0xFF;
    }
    if (out.size.w <= 0 || out.size.h <= 0 ||
        src.bytes.size() != src.pitch() * static_cast<std::size_t>(std::max(src.size.h, 0))) {
        return;
    }
    // Source column of every output column (nearest: canvas pixel area.x + x / k, sub-pixel (x % k) * s / k).
    std::vector<std::int32_t> cols(static_cast<std::size_t>(out.size.w));
    for (std::int32_t x = 0; x < out.size.w; ++x) {
        cols[static_cast<std::size_t>(x)] = static_cast<std::int32_t>((std::int64_t{area.x} * k + x) * src_scale / k);
    }
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        const auto sy = static_cast<std::int32_t>((std::int64_t{area.y} * k + y) * src_scale / k);
        if (sy < 0 || sy >= src.size.h) {
            continue;
        }
        std::uint8_t* row = out.bytes.data() + static_cast<std::size_t>(y) * out.pitch();
        // Rows of one source row are equal: copy the one above.
        if (y > 0) {
            const auto prev = static_cast<std::int32_t>((std::int64_t{area.y} * k + y - 1) * src_scale / k);
            if (prev == sy) {
                std::memcpy(row, row - out.pitch(), out.pitch());
                continue;
            }
        }
        const std::uint8_t* line = src.bytes.data() + static_cast<std::size_t>(sy) * src.pitch();
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            const std::int32_t sx = cols[static_cast<std::size_t>(x)];
            if (sx >= 0 && sx < src.size.w) {
                std::memcpy(row + static_cast<std::size_t>(x) * 4, line + static_cast<std::size_t>(sx) * 4, 4);
            }
        }
    }
}

}  // namespace oa4::render
