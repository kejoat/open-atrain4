#include "oa4/render/framebuffer.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <stdexcept>

#include "oa4/core/log.hpp"

namespace oa4::render {
namespace {

std::size_t checked_area(Size size) {
    if (size.w < 0 || size.h < 0 || size.w > kMaxFramebufferSide || size.h > kMaxFramebufferSide) {
        OA4_LOG_ERROR("render", "invalid framebuffer size {}x{} (allowed 0..{} per side)", size.w, size.h,
                      kMaxFramebufferSide);
        throw std::invalid_argument(std::format("invalid framebuffer size {}x{} (allowed 0..{} per side)", size.w,
                                                size.h, kMaxFramebufferSide));
    }
    return static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h);
}

}  // namespace

Framebuffer8::Framebuffer8(Size size, std::uint8_t fill_index) {
    resize(size, fill_index);
}

void Framebuffer8::resize(Size size, std::uint8_t fill_index) {
    const std::size_t area = checked_area(size);
    size_ = size;
    pixels_.assign(area, fill_index);
}

std::span<std::uint8_t> Framebuffer8::row(std::int32_t y) {
    if (y < 0 || y >= size_.h) {
        throw std::out_of_range(std::format("framebuffer row {} outside 0..{}", y, size_.h - 1));
    }
    const auto w = static_cast<std::size_t>(size_.w);
    return std::span{pixels_}.subspan(static_cast<std::size_t>(y) * w, w);
}

std::span<const std::uint8_t> Framebuffer8::row(std::int32_t y) const {
    if (y < 0 || y >= size_.h) {
        throw std::out_of_range(std::format("framebuffer row {} outside 0..{}", y, size_.h - 1));
    }
    const auto w = static_cast<std::size_t>(size_.w);
    return std::span{pixels_}.subspan(static_cast<std::size_t>(y) * w, w);
}

void Framebuffer8::fill(std::uint8_t index) noexcept {
    std::ranges::fill(pixels_, index);
}

void Framebuffer8::put(Point p, std::uint8_t index) noexcept {
    if (p.x >= 0 && p.y >= 0 && p.x < size_.w && p.y < size_.h) {
        pixels_[static_cast<std::size_t>(p.y) * static_cast<std::size_t>(size_.w) + static_cast<std::size_t>(p.x)] =
            index;
    }
}

void Framebuffer8::fill_rect(Rect rect, std::uint8_t index) noexcept {
    // Clip in 64 bits so huge rectangles cannot overflow.
    const auto x0 = std::max<std::int64_t>(rect.x, 0);
    const auto y0 = std::max<std::int64_t>(rect.y, 0);
    const auto x1 = std::min<std::int64_t>(std::int64_t{rect.x} + rect.w, size_.w);
    const auto y1 = std::min<std::int64_t>(std::int64_t{rect.y} + rect.h, size_.h);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    const auto w = static_cast<std::size_t>(size_.w);
    for (auto y = y0; y < y1; ++y) {
        auto* first = pixels_.data() + static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x0);
        std::memset(first, index, static_cast<std::size_t>(x1 - x0));
    }
}

std::uint8_t Framebuffer8::at(Point p) const {
    if (p.x < 0 || p.y < 0 || p.x >= size_.w || p.y >= size_.h) {
        throw std::out_of_range(std::format("framebuffer pixel ({}, {}) outside {}x{}", p.x, p.y, size_.w, size_.h));
    }
    return pixels_[static_cast<std::size_t>(p.y) * static_cast<std::size_t>(size_.w) + static_cast<std::size_t>(p.x)];
}

namespace {

// One 4-byte entry per index, copied with memcpy: endian-independent and fast enough for 8K canvases.
using Lut = std::array<std::array<std::uint8_t, 4>, formats::Palette::kColors>;

Lut make_lut(const formats::Palette& palette) noexcept {
    Lut lut{};
    for (std::size_t i = 0; i < lut.size(); ++i) {
        const formats::Rgb c = palette.colors[i];
        lut[i] = {c.r, c.g, c.b, 0xFF};
    }
    return lut;
}

}  // namespace

void to_rgba32(const Framebuffer8& src, const formats::Palette& base, std::span<const PaletteRegion> regions,
               Rgba32Image& dst) {
    to_rgba32(src, base, dst);
    const auto w = static_cast<std::size_t>(src.width());
    for (const PaletteRegion& r : regions) {
        const auto x0 = std::max<std::int64_t>(r.rect.x, 0);
        const auto y0 = std::max<std::int64_t>(r.rect.y, 0);
        const auto x1 = std::min<std::int64_t>(std::int64_t{r.rect.x} + r.rect.w, src.width());
        const auto y1 = std::min<std::int64_t>(std::int64_t{r.rect.y} + r.rect.h, src.height());
        if (r.palette == nullptr || x0 >= x1 || y0 >= y1) {
            continue;
        }
        const Lut lut = make_lut(*r.palette);
        const auto in = src.pixels();
        for (auto y = y0; y < y1; ++y) {
            const std::size_t first = static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x0);
            std::uint8_t* out = dst.bytes.data() + first * 4;
            for (std::size_t i = first; i < first + static_cast<std::size_t>(x1 - x0); ++i) {
                std::memcpy(out, lut[in[i]].data(), 4);
                out += 4;
            }
        }
    }
}

formats::Palette dimmed_palette(const formats::Palette& palette, int percent) noexcept {
    const auto p = static_cast<unsigned>(std::clamp(percent, 0, 100));
    formats::Palette out;
    for (std::size_t i = 0; i < out.colors.size(); ++i) {
        const formats::Rgb c = palette.colors[i];
        out.colors[i] = {static_cast<std::uint8_t>(c.r * p / 100U), static_cast<std::uint8_t>(c.g * p / 100U),
                         static_cast<std::uint8_t>(c.b * p / 100U)};
    }
    return out;
}

void to_rgba32(const Framebuffer8& src, const formats::Palette& palette, Rgba32Image& dst) {
    const Lut lut = make_lut(palette);
    dst.size = src.size();
    const auto in = src.pixels();
    dst.bytes.resize(in.size() * 4);
    std::uint8_t* out = dst.bytes.data();
    for (const std::uint8_t index : in) {
        std::memcpy(out, lut[index].data(), 4);
        out += 4;
    }
}

}  // namespace oa4::render
