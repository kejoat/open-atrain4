#include "oa4/render/edge_fill.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <span>
#include <vector>

#include "oa4/core/log.hpp"

namespace oa4::render {
namespace {

// t of the header's formula for one bar at scale num / den, in doubled units (d2 = 2 d, big2 = 2 D, both odd) so it
// stays integral: d / s = d2 den / (2 num).
std::int32_t band_offset(std::int64_t d2, std::int64_t big2, std::int64_t num, std::int64_t den, std::int64_t band) {
    std::int64_t t = 0;
    if (big2 * den <= 2 * band * num) {
        t = d2 * den / (2 * num);  // plain mirror at the canvas's pixel size
    } else {
        const std::int64_t bb = big2 * big2;
        t = (d2 * den * bb + (2 * band * num - big2 * den) * d2 * d2) / (2 * num * bb);
    }
    return static_cast<std::int32_t>(std::min(t, band - 1));
}

using Rgba = std::array<std::uint8_t, 4>;

}  // namespace

std::vector<std::int32_t> edge_fill_axis(std::int32_t output, std::int32_t source, std::int32_t start,
                                         std::int32_t scale, std::int32_t band) {
    return edge_fill_axis(output, source, start, ScaleRatio{.num = scale, .den = 1}, band);
}

std::vector<std::int32_t> edge_fill_axis(std::int32_t output, std::int32_t source, std::int32_t start, ScaleRatio scale,
                                         std::int32_t band) {
    std::vector<std::int32_t> out(static_cast<std::size_t>(std::max(output, 0)));
    if (output <= 0 || source <= 0 || scale.num <= 0 || scale.den <= 0) {
        return out;
    }
    band = std::clamp(band, 1, source);
    const std::int64_t num = scale.num;
    const std::int64_t den = scale.den;
    const std::int64_t end = std::int64_t{start} + std::int64_t{source} * num / den;
    const std::int64_t big_before = 2 * std::int64_t{start} - 1;
    const std::int64_t big_after = 2 * (std::int64_t{output} - 1 - end) + 1;
    for (std::int32_t pos = 0; pos < output; ++pos) {
        std::int64_t src = 0;
        if (pos < start) {
            src = band_offset(2 * (std::int64_t{start} - 1 - pos) + 1, big_before, num, den, band);
        } else if (pos >= end) {
            src = source - 1 - band_offset(2 * (pos - end) + 1, big_after, num, den, band);
        } else {
            src = std::min<std::int64_t>((pos - start) * den / num, source - 1);
        }
        out[static_cast<std::size_t>(pos)] = static_cast<std::int32_t>(src);
    }
    return out;
}

std::vector<Rect> bar_rects(Size output, Rect dest) {
    std::vector<Rect> out;
    const std::int32_t top = std::clamp(dest.y, 0, std::max(output.h, 0));
    const std::int32_t bottom = std::clamp(dest.y + dest.h, top, std::max(output.h, 0));
    const std::int32_t left = std::clamp(dest.x, 0, std::max(output.w, 0));
    const std::int32_t right = std::clamp(dest.x + dest.w, left, std::max(output.w, 0));
    const auto add = [&out](Rect r) {
        if (!r.empty()) {
            out.push_back(r);
        }
    };
    add({0, 0, output.w, top});
    add({0, bottom, output.w, output.h - bottom});
    add({0, top, left, bottom - top});
    add({right, top, output.w - right, bottom - top});
    return out;
}

bool draw_edge_fill(const formats::IndexedImage& picture, const formats::Palette& palette, Size output,
                    const Presentation& where, EdgeBand band, Rgba32Image& out) {
    const auto pw = static_cast<std::int32_t>(picture.width);
    const auto ph = static_cast<std::int32_t>(picture.height);
    if (pw <= 0 || ph <= 0 || where.logical != Size{pw, ph} || where.dest.w <= 0 || where.dest.h <= 0 ||
        picture.pixels.size() != static_cast<std::size_t>(pw) * static_cast<std::size_t>(ph) || band.x < 1 ||
        band.y < 1 || output.w <= 0 || output.h <= 0 || output.w > kMaxFramebufferSide ||
        output.h > kMaxFramebufferSide) {
        return false;
    }
    const std::vector<Rect> bars = bar_rects(output, where.dest);
    if (bars.empty()) {
        return false;
    }
    // A whole-number presentation scales by where.scale; a stretched one (the focus view) by dest / picture per axis.
    const bool whole = !where.smooth && where.scale >= 1;
    const ScaleRatio sx = whole ? ScaleRatio{.num = where.scale, .den = 1} : ScaleRatio{.num = where.dest.w, .den = pw};
    const ScaleRatio sy = whole ? ScaleRatio{.num = where.scale, .den = 1} : ScaleRatio{.num = where.dest.h, .den = ph};
    const std::vector<std::int32_t> u = edge_fill_axis(output.w, pw, where.dest.x, sx, band.x);
    const std::vector<std::int32_t> v = edge_fill_axis(output.h, ph, where.dest.y, sy, band.y);
    std::array<Rgba, formats::Palette::kColors> lut{};
    for (std::size_t i = 0; i < lut.size(); ++i) {
        lut[i] = {palette.colors[i].r, palette.colors[i].g, palette.colors[i].b, 0xFF};
    }
    out.size = output;
    out.bytes.resize(static_cast<std::size_t>(output.w) * static_cast<std::size_t>(output.h) * 4);
    const std::size_t pitch = out.pitch();
    for (const Rect& r : bars) {
        for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
            std::uint8_t* row = out.bytes.data() + static_cast<std::size_t>(y) * pitch;
            const std::size_t first = static_cast<std::size_t>(r.x) * 4;
            const std::size_t bytes = static_cast<std::size_t>(r.w) * 4;
            // Rows of one source row are equal: copy the one above (same rectangle, so the same columns).
            if (y > r.y && v[static_cast<std::size_t>(y)] == v[static_cast<std::size_t>(y) - 1]) {
                std::memcpy(row + first, row - pitch + first, bytes);
                continue;
            }
            const std::uint8_t* src = picture.pixels.data() + static_cast<std::size_t>(v[static_cast<std::size_t>(y)]) *
                                                                  static_cast<std::size_t>(pw);
            std::uint8_t* px = row + first;
            for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                std::memcpy(px, lut[src[u[static_cast<std::size_t>(x)]]].data(), 4);
                px += 4;
            }
        }
    }
    return true;
}

bool fill_canvas_outside(const formats::IndexedImage* picture, Framebuffer8& canvas, Rect area, EdgeBand band,
                         std::uint8_t black_index) {
    const Size size = canvas.size();
    if (area.w <= 0 || area.h <= 0 || area.x < 0 || area.y < 0 || area.x + area.w > size.w ||
        area.y + area.h > size.h) {
        return false;
    }
    std::vector<std::int32_t> u;
    std::vector<std::int32_t> v;
    if (picture != nullptr) {
        if (static_cast<std::int32_t>(picture->width) != area.w ||
            static_cast<std::int32_t>(picture->height) != area.h ||
            picture->pixels.size() != static_cast<std::size_t>(area.w) * static_cast<std::size_t>(area.h) ||
            band.x < 1 || band.y < 1) {
            return false;
        }
        u = edge_fill_axis(size.w, area.w, area.x, 1, band.x);
        v = edge_fill_axis(size.h, area.h, area.y, 1, band.y);
    }
    for (std::int32_t y = 0; y < size.h; ++y) {
        const bool inside_rows = y >= area.y && y < area.y + area.h;
        const std::span<std::uint8_t> row = canvas.row(y);
        for (std::int32_t x = 0; x < size.w; ++x) {
            if (inside_rows && x == area.x) {
                x = area.x + area.w - 1;  // the picture stays
                continue;
            }
            if (picture == nullptr) {
                row[static_cast<std::size_t>(x)] = black_index;
                continue;
            }
            const auto sy = static_cast<std::size_t>(v[static_cast<std::size_t>(y)]);
            const auto sx = static_cast<std::size_t>(u[static_cast<std::size_t>(x)]);
            row[static_cast<std::size_t>(x)] = picture->pixels[sy * static_cast<std::size_t>(area.w) + sx];
        }
    }
    return true;
}

void compose_window(const Rgba32Image* backdrop, const Rgba32Image& canvas, Size output, const Presentation& where,
                    Rgba32Image& out) {
    out.size = {std::max(output.w, 0), std::max(output.h, 0)};
    const std::size_t pitch = out.pitch();
    if (backdrop != nullptr && backdrop->size == out.size) {
        out.bytes = backdrop->bytes;
    } else {
        out.bytes.assign(pitch * static_cast<std::size_t>(out.size.h), 0);
        for (std::size_t i = 3; i < out.bytes.size(); i += 4) {
            out.bytes[i] = 0xFF;
        }
    }
    if (canvas.size.w <= 0 || canvas.size.h <= 0 || where.dest.empty() ||
        canvas.bytes.size() != canvas.pitch() * static_cast<std::size_t>(canvas.size.h)) {
        return;
    }
    // Nearest neighbour from dest back to the image (exact for whole-number scales; a stretched presentation, which
    // the window filters linearly, is shown unfiltered).
    const std::int32_t x0 = std::max(where.dest.x, 0);
    const std::int32_t y0 = std::max(where.dest.y, 0);
    const std::int32_t x1 = std::min(where.dest.x + where.dest.w, out.size.w);
    const std::int32_t y1 = std::min(where.dest.y + where.dest.h, out.size.h);
    for (std::int32_t y = y0; y < y1; ++y) {
        const auto sy = static_cast<std::size_t>(std::int64_t{y - where.dest.y} * canvas.size.h / where.dest.h);
        const std::uint8_t* src = canvas.bytes.data() + sy * canvas.pitch();
        std::uint8_t* px = out.bytes.data() + static_cast<std::size_t>(y) * pitch + static_cast<std::size_t>(x0) * 4;
        for (std::int32_t x = x0; x < x1; ++x) {
            const auto sx = static_cast<std::size_t>(std::int64_t{x - where.dest.x} * canvas.size.w / where.dest.w);
            std::memcpy(px, src + sx * 4, 4);
            px += 4;
        }
    }
}

const Rgba32Image* EdgeFill::update(const formats::IndexedImage& picture, const formats::Palette& palette, Size output,
                                    const Presentation& where, EdgeBand band) {
    const bool same = valid_ && output_ == output && where_ == where && band_ == band && palette_ == palette &&
                      picture_w_ == picture.width && picture_h_ == picture.height && picture_ == picture.pixels;
    if (!same) {
        const bool resized = !valid_ || output_ != output || where_ != where;
        applies_ = draw_edge_fill(picture, palette, output, where, band, image_);
        valid_ = true;
        output_ = output;
        where_ = where;
        band_ = band;
        palette_ = palette;
        picture_w_ = picture.width;
        picture_h_ = picture.height;
        picture_ = picture.pixels;
        ++generation_;
        if (resized) {
            OA4_LOG_DEBUG("render", "edge fill {} for window {}x{}, canvas {}x{} x{} at {},{}",
                          applies_ ? "drawn" : "not applicable", output.w, output.h, where.logical.w, where.logical.h,
                          where.scale, where.dest.x, where.dest.y);
        }
        if (!applies_) {
            image_ = {};
        }
    }
    return applies_ ? &image_ : nullptr;
}

void EdgeFill::clear() {
    if (valid_) {
        OA4_LOG_DEBUG("render", "edge fill released");
    }
    valid_ = false;
    applies_ = false;
    image_ = {};
    picture_.clear();
    picture_.shrink_to_fit();
}

}  // namespace oa4::render
