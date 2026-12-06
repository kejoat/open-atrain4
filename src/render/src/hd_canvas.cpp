#include "oa4/render/hd_canvas.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <format>
#include <stdexcept>
#include <vector>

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

// Converts HD rectangles [x0, x1) x [y0, y1) of `canvas` with `palette` (the tables are made once for all of them).
void convert(const HdCanvas& canvas, const formats::Palette& palette, const formats::Palette& reference,
             std::span<const Rect> rects, Rgba32Image& dst) {
    std::array<std::uint32_t, 256> lut{};
    for (std::size_t i = 0; i < lut.size(); ++i) {
        const Rgb c = palette.colors[i];
        const std::array<std::uint8_t, 4> b{c.r, c.g, c.b, 0xFF};
        std::memcpy(&lut[i], b.data(), 4);
    }
    TrueColourLookup true_colour(palette, reference);
    const auto w = static_cast<std::size_t>(canvas.size().w);
    const auto in = canvas.indices();
    const auto colours = canvas.colours();
    for (const Rect& r : rects) {
        const std::int32_t x0 = r.x;
        const std::int32_t x1 = r.x + r.w;
        for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
            const std::size_t row = static_cast<std::size_t>(y) * w;
            std::uint8_t* out = dst.bytes.data() + (row + static_cast<std::size_t>(x0)) * 4;
            for (std::size_t i = row + static_cast<std::size_t>(x0); i < row + static_cast<std::size_t>(x1);
                 ++i, out += 4) {
                const std::uint8_t index = in[i];
                if (!colours.empty() && colours[i] != 0) {
                    const Rgb c = true_colour.colour(index, formats::unpack_true_colour(colours[i]));
                    out[0] = c.r;
                    out[1] = c.g;
                    out[2] = c.b;
                    out[3] = 0xFF;
                } else {
                    std::memcpy(out, &lut[index], 4);
                }
            }
        }
    }
}

void convert(const HdCanvas& canvas, const formats::Palette& palette, const formats::Palette& reference,
             std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1, Rgba32Image& dst) {
    const Rect r{x0, y0, x1 - x0, y1 - y0};
    convert(canvas, palette, reference, std::span<const Rect>(&r, 1), dst);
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

Rgb TrueColourLookup::make(std::uint8_t index, Rgb c) {
    const Rgb n = now_->colors[index];
    const Rgb r = ref_->colors[index];
    const std::int64_t yr = luma(r);
    const std::int64_t yn = luma(n);
    state_[index] = yn < yr ? 2 : 1;
    if (state_[index] == 2) {
        if (scaled_.empty()) {
            scaled_.resize(256U * kSpan);
        }
        std::int16_t* t = scaled_.data() + static_cast<std::size_t>(index) * kSpan;
        for (int d = -255; d <= 255; ++d) {
            t[d + 255] = static_cast<std::int16_t>(std::int64_t{d} * yn / yr);
        }
    }
    return colour(index, c);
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
    const std::int32_t lx = p.x - area_.x;
    const std::int32_t ly = p.y - area_.y;
    if (lx < 0 || ly < 0 || lx >= area_.w || ly >= area_.h) {
        return;
    }
    const auto w = static_cast<std::size_t>(size_.w);
    const std::size_t first = offset(lx * scale_, ly * scale_);
    std::uint8_t* d = indices_.data() + first;
    if (scale_ == 2) {
        d[0] = index;
        d[1] = index;
        d[w] = index;
        d[w + 1] = index;
    } else {
        for (std::int32_t y = 0; y < scale_; ++y, d += w) {
            std::fill_n(d, scale_, index);
        }
    }
    if (!colours_.empty()) {
        std::uint32_t* c = colours_.data() + first;
        for (std::int32_t y = 0; y < scale_; ++y, c += w) {
            std::fill_n(c, scale_, 0U);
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

namespace {

// new[p] = old[p - by] for a plane of `size` pixels; rows are walked away from the direction of the move.
template <typename T>
void shift_plane(std::vector<T>& plane, Size size, Point by) noexcept {
    if (plane.empty() || by == Point{} || std::abs(by.x) >= size.w || std::abs(by.y) >= size.h) {
        return;
    }
    const std::int32_t n = size.w - std::abs(by.x);
    const std::int32_t from_x = std::max(0, -by.x);
    const std::int32_t to_x = std::max(0, by.x);
    const auto move_row = [&](std::int32_t y) {
        T* row = plane.data();
        std::memmove(row + static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) + to_x,
                     row + static_cast<std::size_t>(y - by.y) * static_cast<std::size_t>(size.w) + from_x,
                     static_cast<std::size_t>(n) * sizeof(T));
    };
    if (by.y > 0) {
        for (std::int32_t y = size.h - 1; y >= by.y; --y) {
            move_row(y);
        }
    } else {
        for (std::int32_t y = 0; y < size.h + by.y; ++y) {
            move_row(y);
        }
    }
}

}  // namespace

void HdCanvas::shift(Point by) noexcept {
    shift_plane(indices_, size_, by);
    shift_plane(colours_, size_, by);
}

void shift(Rgba32Image& image, Point by) noexcept {
    if (image.bytes.size() != static_cast<std::size_t>(image.size.w) * static_cast<std::size_t>(image.size.h) * 4) {
        return;
    }
    // One RGBA pixel = four bytes moved together: a byte plane four times as wide.
    shift_plane(image.bytes, {image.size.w * 4, image.size.h}, {by.x * 4, by.y});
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
    if (r0 >= r1 || c0 >= c1) {
        return;
    }
    const bool true_colour = image.true_colour();
    for (std::int32_t r = r0; r < r1; ++r) {
        const std::size_t src_row = static_cast<std::size_t>(r) * image.width;
        const std::uint8_t* src_i = image.indices.data() + src_row;
        const std::uint32_t* src_c = true_colour ? image.colours.data() + src_row : nullptr;
        const std::size_t dst_row = offset(0, hy0 + r) + static_cast<std::size_t>(hx0 + c0);
        std::uint8_t* dst_i = indices_.data() + dst_row;
        std::uint32_t* dst_c = colours_.empty() ? nullptr : colours_.data() + dst_row;
        for (std::int32_t c = c0; c < c1; ++c) {
            const auto s = static_cast<std::size_t>(options.mirrored ? w - 1 - c : c);
            const auto d = static_cast<std::size_t>(c - c0);
            std::uint8_t index = src_i[s];
            std::uint32_t colour = src_c != nullptr ? src_c[s] : 0U;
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
            dst_i[d] = index;
            if (colour != 0 && dst_c == nullptr) {
                colours_.assign(indices_.size(), 0U);  // the first true-colour pixel
                dst_c = colours_.data() + dst_row;
            }
            if (dst_c != nullptr) {
                dst_c[d] = colour;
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

void to_rgba32_part(const HdCanvas& canvas, const formats::Palette& palette, const formats::Palette& reference,
                    std::span<const Rect> parts, Rgba32Image& dst) {
    const Size size = canvas.size();
    if (dst.size != size ||
        dst.bytes.size() != static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h) * 4) {
        to_rgba32(canvas, palette, reference, {}, dst);
        return;
    }
    std::vector<Rect> clipped;
    clipped.reserve(parts.size());
    for (const Rect& p : parts) {
        if (const Rect r = intersect(p, {0, 0, size.w, size.h}); !r.empty()) {
            clipped.push_back(r);
        }
    }
    convert(canvas, palette, reference, clipped, dst);
}

}  // namespace oa4::render
