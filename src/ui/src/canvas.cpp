#include "oa4/ui/canvas.hpp"

#include <algorithm>
#include <cstdlib>
#include <exception>

namespace oa4::ui {
namespace {

std::size_t offset_of(const render::Framebuffer8& fb, std::int32_t x, std::int32_t y) noexcept {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(fb.width()) + static_cast<std::size_t>(x);
}

}  // namespace

void Canvas::set_clip(ClipRect clip) noexcept {
    clip_.x1 = std::max(clip.x1, 0);
    clip_.y1 = std::max(clip.y1, 0);
    clip_.x2 = std::min(clip.x2, fb_->width() - 1);
    clip_.y2 = std::min(clip.y2, fb_->height() - 1);
}

void Canvas::reset_clip() noexcept {
    clip_ = {0, 0, fb_->width() - 1, fb_->height() - 1};
    reset_text_clip();
}

void Canvas::set_text_clip(std::int32_t x1, std::int32_t x2) noexcept {
    text_x1_ = x1;
    text_x2_ = x2;
}

void Canvas::reset_text_clip() noexcept {
    text_x1_ = 0;
    text_x2_ = fb_->width() - 1;
}

std::uint16_t Canvas::tag_picture(const PicturePlacement& placement) {
    const std::uint16_t previous = tag_;
    if (layers_ != nullptr) {
        tag_ = layers_->tag_for(placement);
    }
    return previous;
}

void Canvas::pixel(std::int32_t x, std::int32_t y, std::uint8_t index) noexcept {
    if (x >= clip_.x1 && x <= clip_.x2 && y >= clip_.y1 && y <= clip_.y2) {
        fb_->pixels()[offset_of(*fb_, x, y)] = index;
        if (layers_ != nullptr) {
            layers_->set({x, y}, tag_);
        }
    }
}

void Canvas::line(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::uint8_t index) noexcept {
    const std::int32_t dx = std::abs(x2 - x1);
    const std::int32_t dy = -std::abs(y2 - y1);
    const std::int32_t sx = x1 < x2 ? 1 : -1;
    const std::int32_t sy = y1 < y2 ? 1 : -1;
    std::int32_t err = dx + dy;
    while (true) {
        pixel(x1, y1, index);
        if (x1 == x2 && y1 == y2) {
            break;
        }
        const std::int32_t e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x1 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y1 += sy;
        }
    }
}

void Canvas::box(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::uint8_t index) noexcept {
    if (x1 > x2) {
        std::swap(x1, x2);
    }
    if (y1 > y2) {
        std::swap(y1, y2);
    }
    x1 = std::max(x1, clip_.x1);
    x2 = std::min(x2, clip_.x2);
    y1 = std::max(y1, clip_.y1);
    y2 = std::min(y2, clip_.y2);
    if (x1 > x2) {
        return;  // entirely outside the clip: an inverted range would make std::fill run away
    }
    for (std::int32_t y = y1; y <= y2; ++y) {
        const auto base = fb_->pixels().begin() + static_cast<std::ptrdiff_t>(offset_of(*fb_, 0, y));
        std::fill(base + x1, base + x2 + 1, index);
    }
    if (layers_ != nullptr) {
        layers_->fill({x1, y1, x2 - x1 + 1, y2 - y1 + 1}, tag_);
    }
}

void Canvas::outline(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::uint8_t index) noexcept {
    if (x1 > x2) {
        std::swap(x1, x2);
    }
    if (y1 > y2) {
        std::swap(y1, y2);
    }
    line(x1, y1, x2, y1, index);
    if (y2 > y1) {
        line(x1, y2, x2, y2, index);
    }
    if (y2 - y1 > 1) {
        line(x1, y1 + 1, x1, y2 - 1, index);
        if (x2 > x1) {
            line(x2, y1 + 1, x2, y2 - 1, index);
        }
    }
}

void Canvas::rect(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::uint8_t index,
                  DrawMode mode) noexcept {
    switch (mode) {
        case DrawMode::line:
            line(x1, y1, x2, y2, index);
            break;
        case DrawMode::outline:
            outline(x1, y1, x2, y2, index);
            break;
        case DrawMode::box:
            box(x1, y1, x2, y2, index);
            break;
    }
}

void Canvas::picture(const formats::IndexedImage& image, std::int32_t x, std::int32_t y) noexcept {
    std::uint16_t tag = kNoTag;
    if (layers_ != nullptr) {
        try {
            tag = layers_->tag_for({.image = &image, .at = {x, y}});
        } catch (const std::exception&) {
            tag = kNoTag;  // out of memory for the placement table: the pixels count as plain canvas
        }
    }
    for (std::uint32_t row = 0; row < image.height; ++row) {
        const std::int32_t py = y + static_cast<std::int32_t>(row);
        if (py < clip_.y1 || py > clip_.y2) {
            continue;
        }
        const std::int32_t first = std::max(clip_.x1 - x, 0);
        const std::int32_t last = std::min(clip_.x2 - x, static_cast<std::int32_t>(image.width) - 1);
        if (first > last) {
            continue;
        }
        const auto src = image.pixels.begin() + static_cast<std::ptrdiff_t>(row * image.width) + first;
        const auto dst = fb_->pixels().begin() + static_cast<std::ptrdiff_t>(offset_of(*fb_, x + first, py));
        std::copy(src, src + (last - first + 1), dst);
        if (layers_ != nullptr) {
            const auto tags = layers_->row_from(x + first, py);
            const auto n = std::min<std::size_t>(tags.size(), static_cast<std::size_t>(last - first + 1));
            if (std::any_of(tags.begin(), tags.begin() + static_cast<std::ptrdiff_t>(n),
                            [tag](std::uint16_t t) { return t != tag; })) {
                std::fill_n(tags.begin(), n, tag);
                layers_->mark_dirty({x + first, py, static_cast<std::int32_t>(n), 1});
            }
        }
    }
}

void Canvas::picture_keyed(const formats::IndexedImage& image, std::int32_t x, std::int32_t y,
                           std::uint8_t transparent) noexcept {
    std::uint16_t previous = tag_;
    if (layers_ != nullptr) {
        try {
            previous = tag_picture({.image = &image, .at = {x, y}});
        } catch (const std::exception&) {
            tag_ = kNoTag;
        }
    }
    for (std::uint32_t row = 0; row < image.height; ++row) {
        for (std::uint32_t col = 0; col < image.width; ++col) {
            const std::uint8_t value = image.pixels[static_cast<std::size_t>(row) * image.width + col];
            if (value != transparent) {
                pixel(x + static_cast<std::int32_t>(col), y + static_cast<std::int32_t>(row), value);
            }
        }
    }
    tag_ = previous;
}

bool Canvas::glyph_transparent(const formats::BitmapFont& font, std::uint8_t code, std::int32_t x, std::int32_t y,
                               std::uint8_t index, std::uint32_t rows) noexcept {
    if (code < formats::BitmapFont::kFirstCode || x < text_x1_ || x + 7 > text_x2_) {
        return false;
    }
    const std::size_t glyph = static_cast<std::size_t>(code) - formats::BitmapFont::kFirstCode;
    if (glyph >= font.glyph_count()) {
        return false;
    }
    const auto bits = font.glyph(glyph);
    const std::uint32_t count = std::min<std::uint32_t>(rows, static_cast<std::uint32_t>(bits.size()));
    for (std::uint32_t r = 0; r < count; ++r) {
        for (std::int32_t c = 0; c < 8; ++c) {
            if ((bits[r] & (0x80U >> static_cast<unsigned>(c))) != 0) {
                pixel(x + c, y + static_cast<std::int32_t>(r), index);
            }
        }
    }
    return true;
}

void Canvas::glyph_inverse(const formats::BitmapFont& font, std::uint8_t code, std::int32_t x, std::int32_t y,
                           std::uint8_t background, std::uint32_t rows, std::uint8_t foreground) noexcept {
    std::span<const std::uint8_t> bits;
    if (code >= formats::BitmapFont::kFirstCode &&
        static_cast<std::size_t>(code) - formats::BitmapFont::kFirstCode < font.glyph_count()) {
        bits = font.glyph(static_cast<std::size_t>(code) - formats::BitmapFont::kFirstCode);
    }
    const std::uint32_t count = std::min<std::uint32_t>(rows, font.cell_height());
    for (std::uint32_t r = 0; r < count; ++r) {
        const std::uint8_t row_bits = r < bits.size() ? bits[r] : std::uint8_t{0};
        for (std::int32_t c = 0; c < 8; ++c) {
            const bool set = (row_bits & (0x80U >> static_cast<unsigned>(c))) != 0;
            pixel(x + c, y + static_cast<std::int32_t>(r), set ? foreground : background);
        }
    }
}

void draw_text16(Canvas& canvas, const formats::BitmapFont& font, std::string_view text, std::int32_t x, std::int32_t y,
                 std::uint8_t index, bool stop_at_p) noexcept {
    for (const char ch : text) {
        const auto code = static_cast<std::uint8_t>(ch);
        if (code < formats::BitmapFont::kFirstCode || (stop_at_p && ch == 'p') || x > canvas.text_clip_x2()) {
            break;  // the rest is past the clip: nothing more to draw (and x cannot overflow on very long text)
        }
        canvas.glyph_transparent(font, code, x, y, index, font.cell_height());
        x += 8;
    }
}

void draw_text8(Canvas& canvas, const formats::BitmapFont& font, std::string_view text, std::int32_t x, std::int32_t y,
                std::uint8_t index, bool fixed_pen) noexcept {
    const bool large = font.variant() == formats::FontVariant::large;
    for (const char ch : text) {
        const auto code = static_cast<std::uint8_t>(ch);
        if (code < formats::BitmapFont::kFirstCode || x > canvas.text_clip_x2()) {
            break;
        }
        // The 8-pixel fonts have no Ae/Oe/Ue glyphs (f/g/h are blank): compose them from A/O/U plus two dots above the
        // cell, with a gap row between (the cells have no room above the capital), see issue #146.
        const bool umlaut = code >= 'f' && code <= 'h';
        const std::uint8_t base = umlaut ? static_cast<std::uint8_t>("AOU"[code - 'f']) : code;
        canvas.glyph_transparent(font, base, x, y, index, font.cell_height());
        if (umlaut) {
            const std::int32_t left = large ? 2 : 1;
            const std::int32_t right = large ? 5 : 3;
            canvas.pixel(x + left, y - 2, index);
            canvas.pixel(x + right, y - 2, index);
        }
        if (!fixed_pen) {
            x += code == 0x20 ? (large ? 4 : 3) : (large ? 9 : 6);
        }
    }
}

void draw_text8_vertical(Canvas& canvas, const formats::BitmapFont& font, std::string_view text, std::int32_t x,
                         std::int32_t y_bottom, std::uint8_t index) noexcept {
    const bool large = font.variant() == formats::FontVariant::large;
    std::int32_t pen = 0;
    for (const char ch : text) {
        const auto code = static_cast<std::uint8_t>(ch);
        if (code < formats::BitmapFont::kFirstCode) {
            break;
        }
        const std::size_t glyph = code - formats::BitmapFont::kFirstCode;
        if (code != 0x20 && glyph < font.glyph_count()) {
            const auto rows = font.glyph(glyph);
            for (std::size_t r = 0; r < rows.size(); ++r) {
                for (std::int32_t c = 0; c < static_cast<std::int32_t>(formats::BitmapFont::kCellWidth); ++c) {
                    if ((rows[r] & (0x80U >> c)) != 0) {
                        canvas.pixel(x + static_cast<std::int32_t>(r), y_bottom - (pen + c), index);
                    }
                }
            }
        }
        pen += code == 0x20 ? (large ? 4 : 3) : (large ? 9 : 6);
    }
}

std::int32_t text8_length(const formats::BitmapFont& font, std::string_view text) noexcept {
    const bool large = font.variant() == formats::FontVariant::large;
    std::int32_t pen = 0;
    for (const char ch : text) {
        const auto code = static_cast<std::uint8_t>(ch);
        if (code < formats::BitmapFont::kFirstCode) {
            break;
        }
        pen += code == 0x20 ? (large ? 4 : 3) : (large ? 9 : 6);
    }
    return std::max<std::int32_t>(0, pen - 1);
}

}  // namespace oa4::ui
