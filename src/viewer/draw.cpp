#include "draw.hpp"

#include <algorithm>

namespace oa4::viewer {

void blit(render::Framebuffer8& canvas, const formats::IndexedImage& image, render::Point at,
          std::optional<std::uint8_t> transparent) {
    const auto iw = static_cast<std::int32_t>(image.width);
    const auto ih = static_cast<std::int32_t>(image.height);
    if (image.pixels.size() != static_cast<std::size_t>(image.width) * image.height) {
        return;  // inconsistent image: nothing to draw
    }
    const std::int32_t x0 = std::max(0, -at.x);
    const std::int32_t x1 = std::min(iw, canvas.width() - at.x);
    if (x0 >= x1) {
        return;
    }
    for (std::int32_t y = std::max(0, -at.y); y < ih && at.y + y < canvas.height(); ++y) {
        const std::uint8_t* src = image.pixels.data() + static_cast<std::size_t>(y) * image.width;
        std::uint8_t* dst = canvas.row(at.y + y).data();
        for (std::int32_t x = x0; x < x1; ++x) {
            const std::uint8_t v = src[x];
            if (!transparent || v != *transparent) {
                dst[at.x + x] = v;
            }
        }
    }
}

void outline(render::Framebuffer8& canvas, render::Rect rect, std::uint8_t index) {
    if (rect.empty()) {
        return;
    }
    canvas.fill_rect({rect.x, rect.y, rect.w, 1}, index);
    canvas.fill_rect({rect.x, rect.y + rect.h - 1, rect.w, 1}, index);
    canvas.fill_rect({rect.x, rect.y, 1, rect.h}, index);
    canvas.fill_rect({rect.x + rect.w - 1, rect.y, 1, rect.h}, index);
}

formats::IndexedImage to_image(const render::Framebuffer8& canvas) {
    formats::IndexedImage image;
    image.width = static_cast<std::uint32_t>(canvas.width());
    image.height = static_cast<std::uint32_t>(canvas.height());
    image.pixels.assign(canvas.pixels().begin(), canvas.pixels().end());
    return image;
}

}  // namespace oa4::viewer
