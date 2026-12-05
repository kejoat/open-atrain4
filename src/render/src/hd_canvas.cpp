#include "oa4/render/hd_canvas.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>

#include "oa4/core/log.hpp"

namespace oa4::render {
namespace {

using formats::Rgb;

std::int64_t luma(Rgb c) noexcept {
    return 299 * std::int64_t{c.r} + 587 * std::int64_t{c.g} + 114 * std::int64_t{c.b};
}

std::uint8_t channel(int now, int colour, int reference, std::int64_t num, std::int64_t den) noexcept {
    const std::int64_t v = now + (std::int64_t{colour} - reference) * num / den;
    return static_cast<std::uint8_t>(std::clamp<std::int64_t>(v, 0, 255));
}

// A true colour moved from anchor colour `from` to `to` (a livery swap): the detail is kept relative to the new anchor.
std::uint32_t shift_true_colour(std::uint32_t packed, Rgb from, Rgb to) noexcept {
    const Rgb c = formats::unpack_true_colour(packed);
    const auto ch = [](int v, int f, int t) { return static_cast<std::uint8_t>(std::clamp(v - f + t, 0, 255)); };
    return formats::pack_true_colour(
        {.r = ch(c.r, from.r, to.r), .g = ch(c.g, from.g, to.g), .b = ch(c.b, from.b, to.b)});
}

// Converts HD rectangle [x0, x1) x [y0, y1) of `canvas` with `palette`.
void convert(const HdCanvas& canvas, const formats::Palette& palette, const formats::Palette& reference,
             std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1, Rgba32Image& dst) {
    const auto w = static_cast<std::size_t>(canvas.size().w);
    const auto in = canvas.indices();
    const auto colours = canvas.colours();
    for (std::int32_t y = y0; y < y1; ++y) {
        for (std::int32_t x = x0; x < x1; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x);
            const std::uint8_t index = in[i];
            Rgb c = palette.colors[index];
            if (!colours.empty() && colours[i] != 0) {
                c = hd_pixel_colour(formats::unpack_true_colour(colours[i]), reference.colors[index], c);
            }
            std::uint8_t* out = dst.bytes.data() + i * 4;
            out[0] = c.r;
            out[1] = c.g;
            out[2] = c.b;
            out[3] = 0xFF;
        }
    }
}

}  // namespace

std::int32_t choose_art_scale(std::int32_t density, std::span<const std::int32_t> available) noexcept {
    std::int32_t best = 1;
    for (const std::int32_t k : available) {
        if (k >= formats::kMinArtScale && k <= formats::kMaxArtScale && density >= k && density % k == 0 && k > best) {
            best = k;
        }
    }
    return best;
}

Rgb hd_pixel_colour(Rgb colour, Rgb reference, Rgb now) noexcept {
    if (now == reference) {
        return colour;
    }
    // The detail (colour - reference) fades with a darker anchor, so a fade to black ends black; a brighter or
    // differently tinted anchor gets it unscaled (design docs/design/hd-art.md section 4).
    const std::int64_t yr = luma(reference);
    const std::int64_t yn = luma(now);
    const bool darker = yn < yr;
    const std::int64_t num = darker ? yn : 1;
    const std::int64_t den = darker ? yr : 1;
    return {.r = channel(now.r, colour.r, reference.r, num, den),
            .g = channel(now.g, colour.g, reference.g, num, den),
            .b = channel(now.b, colour.b, reference.b, num, den)};
}

void HdCanvas::reset(Rect area, std::int32_t scale, std::uint8_t fill) {
    if (scale < 1 || scale > formats::kMaxArtScale || area.w < 0 || area.h < 0 ||
        std::int64_t{area.w} * scale > kMaxFramebufferSide || std::int64_t{area.h} * scale > kMaxFramebufferSide) {
        OA4_LOG_ERROR("render", "HD canvas: scale {} for {}x{} (allowed scale 1..{}, at most {} pixels per side)",
                      scale, area.w, area.h, formats::kMaxArtScale, kMaxFramebufferSide);
        throw std::invalid_argument(
            std::format("HD canvas: scale {} for {}x{} (allowed scale 1..{}, at most {} "
                        "pixels per side)",
                        scale, area.w, area.h, formats::kMaxArtScale, kMaxFramebufferSide));
    }
    area_ = area;
    scale_ = scale;
    size_ = {area.w * scale, area.h * scale};
    indices_.assign(static_cast<std::size_t>(size_.w) * static_cast<std::size_t>(size_.h), fill);
    colours_.clear();
}

void HdCanvas::put(Point p, std::uint8_t index) noexcept {
    if (!area_.contains(p)) {
        return;
    }
    const std::int32_t hx = (p.x - area_.x) * scale_;
    const std::int32_t hy = (p.y - area_.y) * scale_;
    for (std::int32_t y = hy; y < hy + scale_; ++y) {
        const std::size_t row = offset(hx, y);
        std::fill_n(indices_.begin() + static_cast<std::ptrdiff_t>(row), scale_, index);
        if (!colours_.empty()) {
            std::fill_n(colours_.begin() + static_cast<std::ptrdiff_t>(row), scale_, 0U);
        }
    }
}

void HdCanvas::fill(Rect rect, std::uint8_t index) noexcept {
    const std::int32_t x0 = (std::max(rect.x, area_.x) - area_.x) * scale_;
    const std::int32_t y0 = (std::max(rect.y, area_.y) - area_.y) * scale_;
    const std::int32_t x1 = (std::min(rect.x + rect.w, area_.x + area_.w) - area_.x) * scale_;
    const std::int32_t y1 = (std::min(rect.y + rect.h, area_.y + area_.h) - area_.y) * scale_;
    for (std::int32_t y = y0; y < y1; ++y) {
        const std::size_t row = offset(x0, y);
        std::fill_n(indices_.begin() + static_cast<std::ptrdiff_t>(row), x1 - x0, index);
        if (!colours_.empty()) {
            std::fill_n(colours_.begin() + static_cast<std::ptrdiff_t>(row), x1 - x0, 0U);
        }
    }
}

void HdCanvas::upscale(const Framebuffer8& fb, Rect rect) noexcept {
    const std::int32_t x0 = std::max({rect.x, area_.x, 0});
    const std::int32_t y0 = std::max({rect.y, area_.y, 0});
    const std::int32_t x1 = std::min({rect.x + rect.w, area_.x + area_.w, fb.width()});
    const std::int32_t y1 = std::min({rect.y + rect.h, area_.y + area_.h, fb.height()});
    const auto px = fb.pixels();
    for (std::int32_t y = y0; y < y1; ++y) {
        for (std::int32_t x = x0; x < x1; ++x) {
            put({x, y},
                px[static_cast<std::size_t>(y) * static_cast<std::size_t>(fb.width()) + static_cast<std::size_t>(x)]);
        }
    }
}

void HdCanvas::blit(const formats::HdImage& image, Point at, Rect clip, const BlitOptions& options) noexcept {
    if (image.empty()) {
        return;
    }
    if (image.scale != scale_ || image.indices.size() != std::size_t{image.width} * image.height ||
        (image.true_colour() && image.colours.size() != image.indices.size())) {
        OA4_LOG_WARN("render", "HD blit: image {}x{} at scale {} does not fit the canvas scale {}; skipped",
                     image.width, image.height, image.scale, scale_);
        return;
    }
    // Clip rectangle in HD pixels, inside the canvas.
    const std::int32_t cx0 = (std::max(clip.x, area_.x) - area_.x) * scale_;
    const std::int32_t cy0 = (std::max(clip.y, area_.y) - area_.y) * scale_;
    const std::int32_t cx1 = (std::min(clip.x + clip.w, area_.x + area_.w) - area_.x) * scale_;
    const std::int32_t cy1 = (std::min(clip.y + clip.h, area_.y + area_.h) - area_.y) * scale_;
    if (cx0 >= cx1 || cy0 >= cy1) {
        return;
    }
    const std::int32_t hx0 = (at.x - area_.x) * scale_;
    const std::int32_t hy0 = (at.y - area_.y) * scale_;
    const auto w = static_cast<std::int32_t>(image.width);
    std::int32_t rows = static_cast<std::int32_t>(image.height);
    if (options.max_rows >= 0) {
        rows = std::min(rows, options.max_rows * scale_);
    }
    const std::int32_t r0 = std::max(0, cy0 - hy0);
    const std::int32_t r1 = std::min(rows, cy1 - hy0);
    const std::int32_t c0 = std::max(0, cx0 - hx0);
    const std::int32_t c1 = std::min(w, cx1 - hx0);
    for (std::int32_t r = r0; r < r1; ++r) {
        const std::size_t src_row = static_cast<std::size_t>(r) * image.width;
        for (std::int32_t c = c0; c < c1; ++c) {
            const std::size_t s = src_row + static_cast<std::size_t>(options.mirrored ? w - 1 - c : c);
            std::uint8_t index = image.indices[s];
            std::uint32_t colour = image.true_colour() ? image.colours[s] : 0U;
            if (options.transparent_zero && index == 0 && colour == 0) {
                continue;
            }
            if (options.remap != nullptr && (*options.remap)[index] != index) {
                const std::uint8_t to = (*options.remap)[index];
                if (colour != 0) {
                    colour = options.reference != nullptr
                                 ? shift_true_colour(colour, options.reference->colors[index],
                                                     options.reference->colors[to])
                                 : 0U;  // no reference: the pixel takes the remapped palette colour
                }
                index = to;
            }
            const std::size_t d = offset(hx0 + c, hy0 + r);
            indices_[d] = index;
            if (colour != 0 && colours_.empty()) {
                colours_.assign(indices_.size(), 0U);
            }
            if (!colours_.empty()) {
                colours_[d] = colour;
            }
        }
    }
}

std::uint8_t HdCanvas::index_at(Point hd) const {
    if (hd.x < 0 || hd.y < 0 || hd.x >= size_.w || hd.y >= size_.h) {
        throw std::out_of_range(std::format("HD canvas pixel ({}, {}) outside {}x{}", hd.x, hd.y, size_.w, size_.h));
    }
    return indices_[offset(hd.x, hd.y)];
}

std::uint32_t HdCanvas::colour_at(Point hd) const {
    static_cast<void>(index_at(hd));  // range check
    return colours_.empty() ? 0U : colours_[offset(hd.x, hd.y)];
}

void to_rgba32(const HdCanvas& canvas, const formats::Palette& palette, const formats::Palette& reference,
               std::span<const PaletteRegion> regions, Rgba32Image& dst) {
    const Size size = canvas.size();
    dst.size = size;
    dst.bytes.resize(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h) * 4);
    convert(canvas, palette, reference, 0, 0, size.w, size.h, dst);
    const Rect area = canvas.area();
    const std::int32_t k = canvas.scale();
    for (const PaletteRegion& r : regions) {
        const std::int32_t x0 = (std::max(r.rect.x, area.x) - area.x) * k;
        const std::int32_t y0 = (std::max(r.rect.y, area.y) - area.y) * k;
        const std::int32_t x1 = (std::min(r.rect.x + r.rect.w, area.x + area.w) - area.x) * k;
        const std::int32_t y1 = (std::min(r.rect.y + r.rect.h, area.y + area.h) - area.y) * k;
        if (r.palette != nullptr && x0 < x1 && y0 < y1) {
            convert(canvas, *r.palette, reference, x0, y0, x1, y1, dst);
        }
    }
}

}  // namespace oa4::render
