#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/indexed_image.hpp"

namespace oa4::formats {

// Bitmap fonts of the original (docs/spec/formats/fonts.md): 8 pixels wide, 8 (`.M08`) or 16 (`.M16`) rows high,
// 1 bit per pixel, most significant bit = leftmost pixel. Glyph number = character code - 0x20.
// "L" = large/bold, "S" = small/thin; the variant only changes the pen advance of the 8-pixel fonts.
enum class FontVariant : std::uint8_t { large, small };

class BitmapFont {
public:
    static constexpr std::uint32_t kCellWidth = 8;
    static constexpr std::uint8_t kFirstCode = 0x20;

    // `rows` holds glyph_count * cell_height bytes, glyph after glyph, one byte per row (already de-interleaved).
    BitmapFont(std::string name, FontVariant variant, std::uint32_t cell_height, std::vector<std::uint8_t> rows);

    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] FontVariant variant() const noexcept { return variant_; }
    [[nodiscard]] std::uint32_t cell_height() const noexcept { return cell_height_; }
    [[nodiscard]] std::size_t glyph_count() const noexcept { return rows_.size() / cell_height_; }
    // Rows of glyph `index` (cell_height() bytes, top first). Throws FormatError for an index >= glyph_count().
    [[nodiscard]] std::span<const std::uint8_t> glyph(std::size_t index) const;
    // True when no pixel of the glyph is set.
    [[nodiscard]] bool glyph_empty(std::size_t index) const;

private:
    std::string name_;
    FontVariant variant_;
    std::uint32_t cell_height_;
    std::vector<std::uint8_t> rows_;
};

// `.M16`: 16-row glyphs stored as pairs (even glyph byte, odd glyph byte per row); size must be a multiple of 32.
[[nodiscard]] BitmapFont read_m16(const ByteSource& source, FontVariant variant);
// `.M08`: 8-row glyphs one after another; size must be a multiple of 8.
[[nodiscard]] BitmapFont read_m08(const ByteSource& source, FontVariant variant);
// Variant from a game file name like "ASC16L.M16" (the letter before the dot); `large` when unclear.
[[nodiscard]] FontVariant font_variant_from_name(std::string_view file_name) noexcept;

struct TextColors {
    std::uint8_t foreground = 1;
    std::uint8_t background = 0;
};

// Draws `game_text` (game encoding, see game_text_to_utf8) with opaque cells like the original's string drawers:
// the string ends at a code below 0x20 (and, with the 16-pixel fonts, at 0x70 'p'); the pen advances 8 pixels
// (16-pixel fonts), 9 (ASC08L; space 4) or 6 (ASC08S; space 3). Codes without a glyph are drawn as blank cells. A cell
// is always 8 pixels wide, so with ASC08S a glyph overwrites the two right columns of the previous one, and the
// image reaches to the right edge of the last cell. An empty string gives a 0 x cell_height image.
[[nodiscard]] IndexedImage render_text(const BitmapFont& font, std::string_view game_text, TextColors colors);
// Pen advance of one character code in pixels.
[[nodiscard]] std::uint32_t text_advance(const BitmapFont& font, std::uint8_t code) noexcept;

// Game text encoding <-> UTF-8. Known codes: ASCII 0x20..0x5F as is; f g h i = A/O/U umlaut and sharp s; b c = inverted
// question and exclamation mark; j = black up-pointing triangle; e = per mille sign. Everything else maps to
// U+FFFD (debug-logged). The reverse direction accepts the lower-case umlauts too (the fonts have no lower case)
// and maps anything it cannot represent to '?'.
[[nodiscard]] std::string game_text_to_utf8(std::string_view game_text);
[[nodiscard]] std::string utf8_to_game_text(std::string_view utf8);

}  // namespace oa4::formats
