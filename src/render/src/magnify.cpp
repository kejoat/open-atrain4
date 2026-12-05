// Magnified map view; see magnify.hpp.
#include "oa4/render/magnify.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace oa4::render {
namespace {

constexpr std::int32_t floor_div(std::int32_t a, std::int32_t b) noexcept {
    const std::int32_t q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

}  // namespace

Size Magnifier::source_size() const noexcept {
    const std::int32_t f = scale();
    return {(std::max(view.w, 0) + f - 1) / f, (std::max(view.h, 0) + f - 1) / f};
}

Point Magnifier::to_source(Point canvas) const noexcept {
    const std::int32_t f = scale();
    return {floor_div(canvas.x - view.x, f), floor_div(canvas.y - view.y, f)};
}

Point Magnifier::to_canvas(Point source) const noexcept {
    const std::int32_t f = scale();
    return {view.x + source.x * f, view.y + source.y * f};
}

Rect Magnifier::to_canvas(Rect source) const noexcept {
    const std::int32_t f = scale();
    const Point p = to_canvas(Point{source.x, source.y});
    return {p.x, p.y, source.w * f, source.h * f};
}

void blit_magnified(const Framebuffer8& src, Framebuffer8& dst, const Magnifier& m) noexcept {
    const std::int32_t f = m.scale();
    // Destination area: the view, the framebuffer and what the source covers.
    const std::int32_t x0 = std::max(m.view.x, 0);
    const std::int32_t y0 = std::max(m.view.y, 0);
    const std::int32_t x1 = std::min({m.view.x + m.view.w, dst.width(), m.view.x + src.width() * f});
    const std::int32_t y1 = std::min({m.view.y + m.view.h, dst.height(), m.view.y + src.height() * f});
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    const auto in = src.pixels();
    auto out = dst.pixels();
    const auto dst_w = static_cast<std::size_t>(dst.width());
    const auto src_w = static_cast<std::size_t>(src.width());
    const auto width = static_cast<std::size_t>(x1 - x0);
    std::int32_t done_row = -1;  // source row of the last expanded destination row
    std::size_t done_at = 0;
    for (std::int32_t y = y0; y < y1; ++y) {
        const std::int32_t sy = (y - m.view.y) / f;
        std::uint8_t* row = out.data() + static_cast<std::size_t>(y) * dst_w + static_cast<std::size_t>(x0);
        if (sy == done_row) {
            std::memcpy(row, out.data() + done_at, width);  // the same source row: copy the expanded one
            continue;
        }
        const std::uint8_t* s = in.data() + static_cast<std::size_t>(sy) * src_w;
        for (std::int32_t x = x0; x < x1; ++x) {
            *row++ = s[(x - m.view.x) / f];
        }
        done_row = sy;
        done_at = static_cast<std::size_t>(y) * dst_w + static_cast<std::size_t>(x0);
    }
}

}  // namespace oa4::render
