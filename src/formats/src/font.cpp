#include "oa4/formats/font.hpp"

#include <algorithm>

#include "detail.hpp"
#include "oa4/core/log.hpp"

namespace oa4::formats {

namespace {

constexpr std::uint32_t kStopCode16 = 0x70;  // 'p' ends 16-pixel strings (fonts.md, 28ad:046c)

struct Mapping {
    std::uint8_t code;
    char32_t unicode;
};

// Special glyphs of the game encoding (fonts.md, texts.md). Order is irrelevant.
constexpr Mapping kSpecial[] = {
    {'f', U'Ä'}, {'g', U'Ö'}, {'h', U'Ü'}, {'i', U'ß'}, {'b', U'¿'}, {'c', U'¡'}, {'j', U'▲'}, {'e', U'‰'},
};

void append_utf8(std::string& out, char32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0U | (cp >> 6U)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0U | (cp >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | (cp >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    }
}

// Decodes one code point at `pos` and advances it; invalid sequences give U+FFFD and consume one byte.
char32_t next_code_point(std::string_view s, std::size_t& pos) {
    const auto b0 = static_cast<std::uint8_t>(s[pos]);
    std::size_t len = 0;
    char32_t cp = 0;
    if (b0 < 0x80) {
        ++pos;
        return b0;
    }
    if ((b0 & 0xE0U) == 0xC0U) {
        len = 2;
        cp = b0 & 0x1FU;
    } else if ((b0 & 0xF0U) == 0xE0U) {
        len = 3;
        cp = b0 & 0x0FU;
    } else if ((b0 & 0xF8U) == 0xF0U) {
        len = 4;
        cp = b0 & 0x07U;
    } else {
        ++pos;
        return U'�';
    }
    if (pos + len > s.size()) {
        ++pos;
        return U'�';
    }
    for (std::size_t i = 1; i < len; ++i) {
        const auto b = static_cast<std::uint8_t>(s[pos + i]);
        if ((b & 0xC0U) != 0x80U) {
            ++pos;
            return U'�';
        }
        cp = (cp << 6U) | (b & 0x3FU);
    }
    pos += len;
    return cp;
}

BitmapFont make_font(const ByteSource& source, FontVariant variant, std::uint32_t cell_height, bool pairs) {
    const std::uint64_t unit = pairs ? 32 : 8;
    if (source.size() == 0 || source.size() % unit != 0) {
        detail::fail(source.name(), ": a font file must be a non-zero multiple of ", unit, " bytes, size is ",
                     source.size());
    }
    const auto bytes = source.read_vector(0, static_cast<std::size_t>(source.size()));
    const std::size_t glyphs = bytes.size() / cell_height;
    std::vector<std::uint8_t> rows(bytes.size());
    for (std::size_t g = 0; g < glyphs; ++g) {
        for (std::size_t r = 0; r < cell_height; ++r) {
            // pairs: row r of glyph g = byte (g div 2) * 32 + r * 2 + (g mod 2)
            const std::size_t at = pairs ? (g / 2) * 32 + r * 2 + (g % 2) : g * 8 + r;
            rows[g * cell_height + r] = bytes[at];
        }
    }
    return BitmapFont(source.name(), variant, cell_height, std::move(rows));
}

}  // namespace

BitmapFont::BitmapFont(std::string name, FontVariant variant, std::uint32_t cell_height, std::vector<std::uint8_t> rows)
    : name_(std::move(name)), variant_(variant), cell_height_(cell_height), rows_(std::move(rows)) {
    if (cell_height_ == 0 || rows_.size() % cell_height_ != 0) {
        detail::fail(name_, ": ", rows_.size(), " glyph bytes do not fit cell height ", cell_height_);
    }
}

std::span<const std::uint8_t> BitmapFont::glyph(std::size_t index) const {
    if (index >= glyph_count()) {
        detail::fail(name_, ": glyph ", index, " requested but the font has ", glyph_count(), " glyphs");
    }
    return std::span<const std::uint8_t>(rows_).subspan(index * cell_height_, cell_height_);
}

bool BitmapFont::glyph_empty(std::size_t index) const {
    const auto g = glyph(index);
    return std::ranges::all_of(g, [](std::uint8_t b) { return b == 0; });
}

BitmapFont read_m16(const ByteSource& source, FontVariant variant) {
    OA4_LOG_SCOPE("read_m16", "file={} size={}", source.name(), source.size());
    return make_font(source, variant, 16, true);
}

BitmapFont read_m08(const ByteSource& source, FontVariant variant) {
    OA4_LOG_SCOPE("read_m08", "file={} size={}", source.name(), source.size());
    return make_font(source, variant, 8, false);
}

FontVariant font_variant_from_name(std::string_view file_name) noexcept {
    const auto dot = file_name.rfind('.');
    if (dot == std::string_view::npos || dot == 0) {
        return FontVariant::large;
    }
    const char c = file_name[dot - 1];
    return (c == 'S' || c == 's') ? FontVariant::small : FontVariant::large;
}

std::uint32_t text_advance(const BitmapFont& font, std::uint8_t code) noexcept {
    if (font.cell_height() != 8) {
        return BitmapFont::kCellWidth;
    }
    const bool large = font.variant() == FontVariant::large;
    if (code == BitmapFont::kFirstCode) {
        return large ? 4U : 3U;
    }
    return large ? 9U : 6U;
}

IndexedImage render_text(const BitmapFont& font, std::string_view game_text, TextColors colors) {
    // Which codes end the string.
    const auto ends = [&](std::uint8_t c) {
        return c < BitmapFont::kFirstCode || (font.cell_height() != 8 && c == kStopCode16);
    };
    std::size_t length = 0;
    std::uint32_t width = 0;  // right edge of the last cell: a glyph cell is 8 wide even if the pen advances less
    std::uint32_t pen_end = 0;
    for (const char ch : game_text) {
        const auto code = static_cast<std::uint8_t>(ch);
        if (ends(code)) {
            break;
        }
        const bool drawn = !(font.cell_height() == 8 && code == BitmapFont::kFirstCode);
        width = std::max(width, pen_end + (drawn ? BitmapFont::kCellWidth : text_advance(font, code)));
        pen_end += text_advance(font, code);
        ++length;
    }
    width = std::max(width, pen_end);  // never narrower than the sum of the advances
    IndexedImage image;
    image.width = width;
    image.height = font.cell_height();
    image.pixels.assign(static_cast<std::size_t>(width) * image.height, colors.background);
    // Cells are opaque and drawn left to right: with the 6-pixel advance of ASC08S a glyph overwrites the two right
    // columns of the previous one.
    std::uint32_t pen = 0;
    for (std::size_t i = 0; i < length; ++i) {
        const auto code = static_cast<std::uint8_t>(game_text[i]);
        const auto glyph = static_cast<std::size_t>(code - BitmapFont::kFirstCode);
        const bool blank_advance = font.cell_height() == 8 && code == BitmapFont::kFirstCode;
        if (glyph < font.glyph_count() && !blank_advance) {
            const auto rows = font.glyph(glyph);
            for (std::uint32_t y = 0; y < font.cell_height(); ++y) {
                for (std::uint32_t x = 0; x < BitmapFont::kCellWidth; ++x) {
                    const bool set = ((rows[y] >> (7U - x)) & 1U) != 0;
                    image.pixels[static_cast<std::size_t>(y) * width + pen + x] =
                        set ? colors.foreground : colors.background;
                }
            }
        } else if (glyph >= font.glyph_count()) {
            OA4_LOG_DEBUG("formats", "{}: code {:#04x} has no glyph (font has {}); drawn blank", font.name(), code,
                          font.glyph_count());
        }
        pen += text_advance(font, code);
    }
    return image;
}

std::string game_text_to_utf8(std::string_view game_text) {
    std::string out;
    out.reserve(game_text.size());
    for (const char ch : game_text) {
        const auto code = static_cast<std::uint8_t>(ch);
        if (code >= 0x20 && code <= 0x5F) {
            out.push_back(ch);
            continue;
        }
        const auto* hit = std::ranges::find(kSpecial, code, &Mapping::code);
        if (hit != std::end(kSpecial)) {
            append_utf8(out, hit->unicode);
        } else {
            OA4_LOG_DEBUG("formats", "game text code {:#04x} has no known Unicode mapping", code);
            append_utf8(out, U'�');
        }
    }
    return out;
}

std::string utf8_to_game_text(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size());
    std::size_t pos = 0;
    while (pos < utf8.size()) {
        char32_t cp = next_code_point(utf8, pos);
        // The fonts have no lower case: umlauts a/o/u map to the same glyphs as the capitals.
        if (cp == U'ä') {
            cp = U'Ä';
        } else if (cp == U'ö') {
            cp = U'Ö';
        } else if (cp == U'ü') {
            cp = U'Ü';
        } else if (cp >= U'a' && cp <= U'z') {
            cp = cp - U'a' + U'A';
        }
        if (cp >= 0x20 && cp <= 0x5F) {
            out.push_back(static_cast<char>(cp));
            continue;
        }
        const auto* hit = std::ranges::find(kSpecial, cp, &Mapping::unicode);
        if (hit != std::end(kSpecial)) {
            out.push_back(static_cast<char>(hit->code));
        } else {
            OA4_LOG_DEBUG("formats", "U+{:04X} has no game text code; replaced by '?'", static_cast<std::uint32_t>(cp));
            out.push_back('?');
        }
    }
    return out;
}

}  // namespace oa4::formats
