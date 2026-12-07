#pragma once
// The two data pieces of the launcher's identification form (ACCRED.EXE, docs/spec/formats/accred.md): the sprite
// library SWITCH.VSC and the proportional text font that lives inside ACCRED.EXE. Both are read from the player's own
// files at run time.
#include <cstdint>
#include <string_view>
#include <vector>

#include "oa4/formats/byte_source.hpp"

namespace oa4::formats {

// One picture of SWITCH.VSC: width x height palette indices (the form's palette, ACCRED.LBM's), blitted opaque.
struct SwitchSprite {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels;  // width * height
};

// SWITCH.VSC: [u32 0x18][u32 table offset T][..][u32 palette start][u32 end] ... At T: u32 offsets (relative to T) of
// the sprites, the first one is also the size of the table incl. 2 padding bytes. A sprite is u16 width, u16 height,
// then per row 4 framing bytes, `width` pixels and one 0 byte (stride width + 5). The palette at the end equals
// ACCRED.LBM's and is not read. Throws FormatError when the table or a sprite runs outside the file.
struct SwitchLibrary {
    std::vector<SwitchSprite> sprites;
};
[[nodiscard]] SwitchLibrary read_switch_vsc(const ByteSource& source);

struct FormGlyph {
    std::uint8_t width = 0;
    std::uint8_t height = 0;
    std::uint8_t left = 0;             // pixels the glyph starts left of the pen (the original subtracts it)
    std::uint8_t top = 0;              // rows the glyph reaches above the baseline
    std::uint8_t advance = 0;          // pen advance (the form adds 1 pixel of spacing)
    std::vector<std::uint8_t> pixels;  // width * height, 0 = transparent, other values = the glyph's colour slot
};

// Header 01 00 first last u16 u16, then (last - first + 1) records of 10 bytes (u32 data offset from the header,
// width, height, left, top, advance, pad); data of a glyph: height rows of width bytes. Located in ACCRED.EXE (the
// DOS/4GW program, file offset 0x33454 in the German and US CD builds, else found by its header pattern).
struct FormFont {
    static constexpr int kSpacing = 1;  // pixels between two glyphs (measured against the original's screen)

    std::uint8_t first = 0;
    std::uint8_t last = 0;
    std::vector<FormGlyph> glyphs;  // index code - first

    // Null for a code outside first..last.
    [[nodiscard]] const FormGlyph* glyph(std::uint8_t code) const noexcept;
    // Width of a string like the original's measure routine: advances + spacing, minus the last spacing; codes
    // without a glyph are skipped.
    [[nodiscard]] int text_width(std::string_view text) const noexcept;
};

// Throws FormatError when no font header is found in `exe`.
[[nodiscard]] FormFont read_accred_font(const ByteSource& exe);

}  // namespace oa4::formats
