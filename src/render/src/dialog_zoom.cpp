#include "oa4/render/dialog_zoom.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

namespace oa4::render {
namespace {

constexpr std::int32_t floor_div2(std::int32_t n) noexcept {
    return n >= 0 ? n / 2 : -((-n + 1) / 2);
}

}  // namespace

std::optional<DialogZoom> plan_dialog_zoom(Size canvas, Rect source, std::int32_t k) noexcept {
    if (k < 2 || canvas.w <= 0 || canvas.h <= 0) {
        return std::nullopt;
    }
    const std::int32_t x0 = std::max(source.x, 0);
    const std::int32_t y0 = std::max(source.y, 0);
    const std::int32_t x1 = std::min(source.x + source.w, canvas.w);
    const std::int32_t y1 = std::min(source.y + source.h, canvas.h);
    if (x1 <= x0 || y1 <= y0) {
        return std::nullopt;
    }
    const Rect src{x0, y0, x1 - x0, y1 - y0};
    const std::int64_t dw = std::int64_t{src.w} * k;
    const std::int64_t dh = std::int64_t{src.h} * k;
    if (dw > canvas.w || dh > canvas.h) {
        return std::nullopt;
    }
    const auto w = static_cast<std::int32_t>(dw);
    const auto h = static_cast<std::int32_t>(dh);
    const std::int32_t x = std::clamp(src.x + floor_div2(src.w - w), 0, canvas.w - w);
    const std::int32_t y = std::clamp(src.y + floor_div2(src.h - h), 0, canvas.h - h);
    return DialogZoom{.source = src, .dest = {x, y, w, h}, .k = k};
}

Point dialog_zoom_to_source(const DialogZoom& zoom, Point p) noexcept {
    if (!zoom.dest.contains(p)) {
        return p;
    }
    return {zoom.source.x + (p.x - zoom.dest.x) / zoom.k, zoom.source.y + (p.y - zoom.dest.y) / zoom.k};
}

void apply_dialog_zoom(Rgba32Image& image, const DialogZoom& zoom) {
    const Rect& s = zoom.source;
    const Rect& d = zoom.dest;
    if (zoom.k < 2 || d.x < 0 || d.y < 0 || d.x + d.w > image.size.w || d.y + d.h > image.size.h ||
        s.x + s.w > image.size.w || s.y + s.h > image.size.h) {
        return;
    }
    // Copy the source out first: the destination overlaps it.
    const std::size_t row_bytes = static_cast<std::size_t>(s.w) * 4;
    std::vector<std::uint8_t> copy(row_bytes * static_cast<std::size_t>(s.h));
    for (std::int32_t row = 0; row < s.h; ++row) {
        std::memcpy(copy.data() + static_cast<std::size_t>(row) * row_bytes,
                    image.bytes.data() + static_cast<std::size_t>(s.y + row) * image.pitch() +
                        static_cast<std::size_t>(s.x) * 4,
                    row_bytes);
    }
    for (std::int32_t y = 0; y < d.h; ++y) {
        const std::uint8_t* from = copy.data() + static_cast<std::size_t>(y / zoom.k) * row_bytes;
        std::uint8_t* to =
            image.bytes.data() + static_cast<std::size_t>(d.y + y) * image.pitch() + static_cast<std::size_t>(d.x) * 4;
        for (std::int32_t x = 0; x < d.w; ++x) {
            std::memcpy(to + static_cast<std::size_t>(x) * 4, from + static_cast<std::size_t>(x / zoom.k) * 4, 4);
        }
    }
}

void apply_dialog_zoom(Framebuffer8& fb, const DialogZoom& zoom) {
    const Rect& s = zoom.source;
    const Rect& d = zoom.dest;
    const Size size = fb.size();
    if (zoom.k < 2 || d.x < 0 || d.y < 0 || d.x + d.w > size.w || d.y + d.h > size.h || s.x + s.w > size.w ||
        s.y + s.h > size.h) {
        return;
    }
    const auto w = static_cast<std::size_t>(size.w);
    const std::span<std::uint8_t> px = fb.pixels();
    std::vector<std::uint8_t> copy(static_cast<std::size_t>(s.w) * static_cast<std::size_t>(s.h));
    for (std::int32_t row = 0; row < s.h; ++row) {
        std::memcpy(copy.data() + static_cast<std::size_t>(row) * static_cast<std::size_t>(s.w),
                    px.data() + static_cast<std::size_t>(s.y + row) * w + static_cast<std::size_t>(s.x),
                    static_cast<std::size_t>(s.w));
    }
    for (std::int32_t y = 0; y < d.h; ++y) {
        const std::uint8_t* from = copy.data() + static_cast<std::size_t>(y / zoom.k) * static_cast<std::size_t>(s.w);
        std::uint8_t* to = px.data() + static_cast<std::size_t>(d.y + y) * w + static_cast<std::size_t>(d.x);
        for (std::int32_t x = 0; x < d.w; ++x) {
            to[x] = from[x / zoom.k];
        }
    }
}

std::vector<PaletteRegion> zoomed_regions(Size canvas, const formats::Palette* base,
                                          std::span<const PaletteRegion> regions, const DialogZoom& zoom) {
    std::vector<PaletteRegion> out(regions.begin(), regions.end());
    const Rect& s = zoom.source;
    const Rect& d = zoom.dest;
    if (zoom.k < 2 || d.x < 0 || d.y < 0 || d.x + d.w > canvas.w || d.y + d.h > canvas.h || s.x + s.w > canvas.w ||
        s.y + s.h > canvas.h) {
        return out;  // apply_dialog_zoom does nothing either
    }
    out.push_back({.rect = d, .palette = base});
    for (const PaletteRegion& r : regions) {
        const Rect part = intersect(r.rect, s);
        if (r.palette == nullptr || part.empty()) {
            continue;
        }
        out.push_back(
            {.rect = {d.x + (part.x - s.x) * zoom.k, d.y + (part.y - s.y) * zoom.k, part.w * zoom.k, part.h * zoom.k},
             .palette = r.palette});
    }
    return out;
}

}  // namespace oa4::render
