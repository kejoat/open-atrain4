#include "oa4/ui/fmt_window.hpp"

#include <algorithm>
#include <array>
#include <vector>

#include "oa4/core/log.hpp"

namespace oa4::ui {
namespace {

bool is_box_type(char type) noexcept {
    switch (type) {
        case 'A':
        case 'B':
        case 'C':
        case 'D':
        case 'E':
        case 'I':
        case 'J':
        case 'b':
        case 'c':
        case 'd':
        case 'e':
            return true;
        default:
            return false;
    }
}

bool no_bottom_corner_window(std::uint32_t id) noexcept {
    return id == 6 || id == 7 || id == 9 || (id >= 70 && id <= 84);
}

// Value of numeric field `i`, 0 when missing.
std::int32_t num(const formats::FmtRecord& r, std::size_t i) noexcept {
    return i < r.numbers.size() ? r.numbers[i] : 0;
}

}  // namespace

std::uint8_t FmtRenderer::map_line_colour(std::int32_t code) noexcept {
    static constexpr std::array<std::uint8_t, 16> kMap = {0x0B, 0xC1, 2,    3,    0x90, 0xBB, 6,    0x90,
                                                          0x0F, 9,    0x0B, 0xCB, 0xCC, 0x0F, 0xB7, 0xBF};
    if (code >= 0 && code < 16) {
        return kMap[static_cast<std::size_t>(code)];
    }
    return static_cast<std::uint8_t>(code & 0xFF);
}

std::int32_t FmtRenderer::centred_text_offset(std::int32_t width, std::size_t length) noexcept {
    const auto v = static_cast<std::uint16_t>(width - 8 * static_cast<std::int32_t>(length) - 1);
    return static_cast<std::int32_t>(static_cast<std::uint16_t>(v / 2 - 1));
}

DrawnWindow FmtRenderer::draw(Canvas& canvas, std::uint32_t id, std::int32_t x, std::int32_t y,
                              const FmtDrawOptions& options) const {
    const formats::FmtWindow& window = fmt_->window(id);
    DrawnWindow out;
    out.id = id;
    const auto w = static_cast<std::int32_t>(window.width);
    const auto h = static_cast<std::int32_t>(window.height);
    out.rect = {x, y, w, h};
    if (w <= 0 || h <= 0) {
        OA4_LOG_DEBUG("ui", "window {} is empty, nothing drawn", id);
        out.hits.push_back(HitEntry{});
        return out;
    }

    const bool bar = id >= 70 && id <= 72;
    canvas.reset_clip();
    if (bar && options.bar_clip) {
        canvas.set_clip(*options.bar_clip);
    }
    if (bar && options.bar_text_clip) {
        canvas.set_text_clip(options.bar_text_clip->first, options.bar_text_clip->second);
    }
    const ClipRect clip = canvas.clip();

    // Frame: black border, solid light grey interior (the 10-entry rectangle table collapses to this).
    canvas.outline(x, y, x + w - 1, y + h - 1, colour::black);
    canvas.box(x + 1, y + 1, x + w - 2, y + h - 2, colour::light_grey);
    canvas.pixel(x + 1, y + 1, colour::dark);
    if (!bar && options.satellite_stage >= 2) {
        canvas.pixel(x + w - 2, y + 1, colour::dark);
    }
    if (no_bottom_corner_window(id)) {
        canvas.box(x + 2, y + h - 7, x + w - 3, y + h - 2, colour::light_grey);
    } else {
        canvas.pixel(x + 1, y + h - 2, colour::dark);
        canvas.pixel(x + w - 2, y + h - 2, colour::dark);
    }

    const render::Point origin = options.hit_origin.value_or(render::Point{x, y});
    std::int32_t hit_index = options.hit_base;
    const auto add_hit = [&](std::int32_t bx, std::int32_t by, std::int32_t bw, std::int32_t bh, std::uint16_t flags) {
        HitEntry e = make_box(kHitOffset, 1000 + hit_index, x + bx - origin.x, y + by - origin.y,
                              x + bx - origin.x + bw - 1, y + by - origin.y + bh - 1, flags);
        out.hits.push_back(e);
        ++hit_index;
    };

    for (const formats::FmtRecord& r : window.records) {
        const char type = r.type;
        if (r.kind == formats::FmtKind::unknown) {
            continue;  // an unparsable line (the German file has one) or an unknown letter: ignored like the original
        }
        if (is_box_type(type)) {
            const std::int32_t bx = num(r, 0);
            const std::int32_t by = num(r, 1);
            const std::int32_t bw = num(r, 2);
            const std::int32_t bh = num(r, 3);
            const bool left = type >= 'a';
            const char upper = left ? static_cast<char>(type - 'a' + 'A') : type;
            const std::int32_t bevel = (upper == 'A' || upper == 'B' || upper == 'I') ? 0 : 1;
            const std::uint8_t fill = (upper == 'D' || upper == 'E') ? colour::white : colour::grey;
            const std::int32_t left_edge = x + bx;
            const std::int32_t right_edge = x + bx + bw - 1;
            if (right_edge >= clip.x1 && left_edge <= clip.x2) {
                if (upper != 'A' && upper != 'J') {
                    canvas.box(x + bx + bevel, y + by + bevel, x + bx + bw - 1 - bevel, y + by + bh - 1 - bevel, fill);
                }
                if (bevel == 1) {
                    canvas.outline(x + bx, y + by, x + bx + bw - 1, y + by + bh - 1, colour::grey);
                }
                if (upper == 'I' || upper == 'J') {
                    if (pictures_ != nullptr && r.numbers.size() >= 7) {
                        // 2.10: p0, p1, p2, then the 35 cell codes (missing ones count as empty).
                        std::vector<std::uint16_t> cells;
                        for (std::size_t i = 7; i < r.numbers.size(); ++i) {
                            cells.push_back(static_cast<std::uint16_t>(r.numbers[i]));
                        }
                        pictures_->draw(canvas, &r, num(r, 4), num(r, 5), num(r, 6), cells, {x + bx, y + by, bw, bh});
                    } else {
                        ++out.skipped_records;
                    }
                } else if (fonts_.asc16l != nullptr) {
                    const std::int32_t offset = left ? 0 : centred_text_offset(bw, r.text.size());
                    draw_text16(canvas, *fonts_.asc16l, r.text, x + bx + offset + 1, y + by + bevel + 3, colour::black);
                }
            }
            if (bw > 0 && (upper == 'A' || upper == 'B' || upper == 'C' || upper == 'I')) {
                add_hit(bx, by, bw, bh, upper == 'I' ? std::uint16_t{0} : kFlagHoverGrey);
            }
        } else if (type == 'L' || type == 'l') {
            canvas.rect(x + num(r, 0), y + num(r, 1), x + num(r, 2), y + num(r, 3), map_line_colour(num(r, 4)),
                        static_cast<DrawMode>(std::clamp(num(r, 5), 0, 2)));
        } else if (type == 'M') {
            add_hit(num(r, 0), num(r, 1), num(r, 2), num(r, 3), 0);
        } else if (type == '0' || type == '1' || type == '4' || type == '3') {
            const formats::BitmapFont* font = type == '3' ? fonts_.asc16s : fonts_.asc16l;
            const std::int32_t ty = y + num(r, 1) + (type == '0' || type == '1' ? 2 : 0);
            const std::int32_t tx = x + num(r, 0);
            if (font == nullptr) {
                continue;
            }
            const std::int32_t width = 8 * static_cast<std::int32_t>(r.text.size());
            if ((type == '0' || type == '1') && (tx + width - 1 < clip.x1 || tx > clip.x2)) {
                continue;
            }
            draw_text16(canvas, *font, r.text, tx, ty, colour::black, type == '3' || type == '4');
        } else if (type == '5' || type == '6' || type == '7') {
            const formats::BitmapFont* font = type == '6' ? fonts_.asc08l : fonts_.asc08s;
            if (font != nullptr) {
                draw_text8(canvas, *font, r.text, x + num(r, 0), y + num(r, 1), colour::black, type == '7');
            }
        } else if (type == 'P') {
            ++out.skipped_records;  // built-in widgets: look not traced yet (spec 2.3)
        }
    }
    out.hits.push_back(HitEntry{});  // end marker
    canvas.reset_clip();
    OA4_LOG_TRACE("ui", "window drawn: id={} at {},{} size {}x{} hits={} skipped={}", id, x, y, w, h,
                  out.hits.size() - 1, out.skipped_records);
    return out;
}

}  // namespace oa4::ui
