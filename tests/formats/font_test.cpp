#include "oa4/formats/font.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "oa4/formats/error.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;

namespace {
using Bytes = std::vector<std::uint8_t>;

// 4 glyphs in pair layout: glyph g row r = g * 16 + r.
Bytes pair_file() {
    Bytes b(64);
    for (std::size_t g = 0; g < 4; ++g) {
        for (std::size_t r = 0; r < 16; ++r) {
            b[(g / 2) * 32 + r * 2 + (g % 2)] = static_cast<std::uint8_t>(g * 16 + r);
        }
    }
    return b;
}
}  // namespace

TEST_CASE("M16 pairs: row r of glyph g is byte (g/2)*32 + r*2 + g%2", "[formats][font]") {
    const BitmapFont f = read_m16(MemorySource("t.M16", pair_file()), FontVariant::large);
    CHECK(f.glyph_count() == 4);
    CHECK(f.cell_height() == 16);
    for (std::size_t g = 0; g < 4; ++g) {
        const auto rows = f.glyph(g);
        REQUIRE(rows.size() == 16);
        for (std::size_t r = 0; r < 16; ++r) {
            CHECK(rows[r] == g * 16 + r);
        }
    }
    CHECK_THROWS_WITH(f.glyph(4), ContainsSubstring("glyph 4"));
}

TEST_CASE("M08 is sequential, 8 bytes per glyph", "[formats][font]") {
    Bytes b(24);
    for (std::size_t i = 0; i < b.size(); ++i) {
        b[i] = static_cast<std::uint8_t>(i);
    }
    const BitmapFont f = read_m08(MemorySource("t.M08", b), FontVariant::small);
    CHECK(f.glyph_count() == 3);
    CHECK(f.cell_height() == 8);
    CHECK(f.glyph(2)[0] == 16);
    CHECK(f.glyph(1)[7] == 15);
}

TEST_CASE("font files with a wrong size are rejected with file name and size", "[formats][font]") {
    CHECK_THROWS_WITH(read_m16(MemorySource("a.M16", Bytes(48)), FontVariant::large),
                      ContainsSubstring("a.M16") && ContainsSubstring("48"));
    CHECK_THROWS_WITH(read_m08(MemorySource("a.M08", Bytes(12)), FontVariant::large), ContainsSubstring("12"));
    CHECK_THROWS_AS(read_m08(MemorySource("a.M08", Bytes{}), FontVariant::large), FormatError);
}

TEST_CASE("font variant comes from the letter before the extension", "[formats][font]") {
    CHECK(font_variant_from_name("ASC16S.M16") == FontVariant::small);
    CHECK(font_variant_from_name("asc08l.m08") == FontVariant::large);
    CHECK(font_variant_from_name("x") == FontVariant::large);
}

TEST_CASE("glyph_empty", "[formats][font]") {
    Bytes b(16);
    b[8] = 0x80;  // glyph 1 of an 8-row font
    const BitmapFont f = read_m08(MemorySource("t.M08", b), FontVariant::large);
    CHECK(f.glyph_empty(0));
    CHECK_FALSE(f.glyph_empty(1));
}

TEST_CASE("render_text draws opaque cells, MSB leftmost, 16-pixel advance 8", "[formats][font]") {
    // Glyph 0x21 - 0x20 = 1 has the top-left and the bottom-right pixel set.
    Bytes b(64);
    b[(1 / 2) * 32 + 0 * 2 + 1] = 0x80;
    b[(1 / 2) * 32 + 15 * 2 + 1] = 0x01;
    const BitmapFont f = read_m16(MemorySource("t.M16", b), FontVariant::large);
    const IndexedImage img = render_text(f, "!!", {.foreground = 7, .background = 3});
    REQUIRE(img.width == 16);
    REQUIRE(img.height == 16);
    CHECK(img.pixels[0] == 7);
    CHECK(img.pixels[1] == 3);
    CHECK(img.pixels[15 * 16 + 7] == 7);
    CHECK(img.pixels[8] == 7);  // second cell, top-left
    CHECK(img.pixels[15 * 16 + 15] == 7);
}

TEST_CASE("render_text ends at control codes and, for 16-pixel fonts, at 'p'", "[formats][font]") {
    const BitmapFont f16 = read_m16(MemorySource("t.M16", Bytes(2048)), FontVariant::large);
    CHECK(render_text(f16,
                      "AB\x01"
                      "CD",
                      {})
              .width == 16);
    CHECK(render_text(f16, "ABpCD", {}).width == 16);
    CHECK(render_text(f16, "", {}).width == 0);
    CHECK(render_text(f16, "", {}).height == 16);
    const BitmapFont f8 = read_m08(MemorySource("t.M08", Bytes(544)), FontVariant::large);
    CHECK(render_text(f8, "ApB", {}).width == 27);  // 'p' (0x70) is beyond the 68 glyphs: blank cell, no stop
}

TEST_CASE("8-pixel fonts advance 9 (L) or 6 (S); space 4 or 3", "[formats][font]") {
    const BitmapFont l = read_m08(MemorySource("l.M08", Bytes(544)), FontVariant::large);
    const BitmapFont s = read_m08(MemorySource("s.M08", Bytes(544)), FontVariant::small);
    CHECK(render_text(l, "AB", {}).width == 18);
    CHECK(render_text(l, "A B", {}).width == 22);
    CHECK(render_text(s, "AB", {}).width == 14);  // 6 + a full 8-pixel cell
    CHECK(render_text(s, "A B", {}).width == 17);
    CHECK(text_advance(l, 'A') == 9);
    CHECK(text_advance(s, ' ') == 3);
}

TEST_CASE("8-pixel glyph pixels land at the pen position", "[formats][font]") {
    Bytes b(544);
    b[('A' - 0x20) * 8] = 0x80;  // top-left pixel of 'A'
    const BitmapFont s = read_m08(MemorySource("s.M08", b), FontVariant::small);
    const IndexedImage img = render_text(s, "AA", {.foreground = 9, .background = 1});
    CHECK(img.width == 14);
    CHECK(img.pixels[0] == 9);
    CHECK(img.pixels[6] == 9);
    CHECK(img.pixels[1] == 1);
}

TEST_CASE("game text <-> UTF-8", "[formats][font][texts]") {
    CHECK(game_text_to_utf8("HELLO 123") == "HELLO 123");
    CHECK(game_text_to_utf8("K"
                            "f"
                            "LN") == "K\xC3\x84LN");     // f = A umlaut
    CHECK(game_text_to_utf8("g") == "\xC3\x96");         // O umlaut
    CHECK(game_text_to_utf8("h") == "\xC3\x9C");         // U umlaut
    CHECK(game_text_to_utf8("i") == "\xC3\x9F");         // sharp s
    CHECK(game_text_to_utf8("\x80") == "\xEF\xBF\xBD");  // unknown -> U+FFFD
    CHECK(game_text_to_utf8("a") == "\xEF\xBF\xBD");
    CHECK(utf8_to_game_text("K\xC3\x84LN") == "KfLN");
    CHECK(utf8_to_game_text("k\xC3\xBCh") == "KhH");  // lower-case u umlaut -> h glyph, lower-case h -> H
    CHECK(utf8_to_game_text("\xE2\x82\xAC") == "?");  // euro sign: no glyph
    CHECK(utf8_to_game_text("\xC3") == "?");          // truncated sequence
    for (const char c : std::string_view("fghibcje")) {
        const std::string game(1, c);
        CHECK(utf8_to_game_text(game_text_to_utf8(game)) == game);
    }
}

TEST_CASE("ASC08S cells overlap: the next opaque cell overwrites the right columns of the previous one",
          "[formats][font]") {
    Bytes b(544);
    b[('A' - 0x20) * 8] = 0x01;  // 'A': rightmost pixel of the top row (column 7)
    const BitmapFont s = read_m08(MemorySource("s.M08", b), FontVariant::small);
    const IndexedImage two = render_text(s, "AB", {.foreground = 9, .background = 1});
    CHECK(two.pixels[7] == 1);  // column 7 belongs to 'B' (pen 6 + 1), which is empty: background wins
    const IndexedImage one = render_text(s, "A", {.foreground = 9, .background = 1});
    CHECK(one.width == 8);
    CHECK(one.pixels[7] == 9);
}
