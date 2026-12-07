// SWITCH.VSC sprites and the form font of ACCRED.EXE (docs/spec/formats/accred.md) on synthetic files.
#include "oa4/formats/accred.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "accred_writer.hpp"
#include "oa4/formats/error.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;
namespace acc = oa4::test::accred;

namespace {

std::uint8_t px_a(int x, int y) {
    return static_cast<std::uint8_t>(x + 3 * y);
}
std::uint8_t px_b(int, int y) {
    return static_cast<std::uint8_t>(0xE0 + y);
}

}  // namespace

TEST_CASE("SWITCH.VSC: sprites are read from the offset table with their row framing skipped", "[formats][accred]") {
    const acc::Bytes file = acc::vsc_file({{20, 4, px_a}, {3, 2, px_b}, {64, 3, px_a}});
    const SwitchLibrary lib = read_switch_vsc(MemorySource("s.vsc", file));
    REQUIRE(lib.sprites.size() == 3);
    CHECK(lib.sprites[0].width == 20);
    CHECK(lib.sprites[0].height == 4);
    CHECK(lib.sprites[0].pixels.size() == 80);
    CHECK(lib.sprites[0].pixels[0] == 0);
    CHECK(lib.sprites[0].pixels[19] == 19);
    CHECK(lib.sprites[0].pixels[20] == 3);  // row 1 starts at x + 3y = 3
    CHECK(lib.sprites[1].pixels == std::vector<std::uint8_t>{0xE0, 0xE0, 0xE0, 0xE1, 0xE1, 0xE1});
    CHECK(lib.sprites[2].width == 64);
    CHECK(lib.sprites[2].pixels.back() == static_cast<std::uint8_t>(63 + 6));
}

TEST_CASE("SWITCH.VSC: damaged files give messages with file, offset and values", "[formats][accred]") {
    CHECK_THROWS_WITH(read_switch_vsc(MemorySource("tiny.vsc", acc::Bytes(3, 0))),
                      ContainsSubstring("tiny.vsc") && ContainsSubstring("too short"));
    acc::Bytes file = acc::vsc_file({{20, 4, px_a}});
    file.resize(file.size() - 800);  // cuts the sprite rows and the palette
    CHECK_THROWS_WITH(read_switch_vsc(MemorySource("cut.vsc", file)),
                      ContainsSubstring("cut.vsc") && ContainsSubstring("20x4") && ContainsSubstring("past the end"));
    acc::Bytes bad_table = acc::vsc_file({{20, 4, px_a}});
    bad_table[4] = 0xFF;  // table offset 0xFF: beyond a 150 byte file
    bad_table[5] = 0x7F;
    CHECK_THROWS_WITH(read_switch_vsc(MemorySource("t.vsc", bad_table)), ContainsSubstring("outside the file"));
    acc::Bytes zero_size = acc::vsc_file({{20, 4, px_a}});
    zero_size[0x20 + 6] = 0;  // first sprite's width 0 (table 0x20, one entry + 2 pad bytes -> sprite at 0x20 + 6)
    zero_size[0x20 + 7] = 0;
    CHECK_THROWS_WITH(read_switch_vsc(MemorySource("z.vsc", zero_size)), ContainsSubstring("size 0x4"));
}

TEST_CASE("form font: found by its header, glyph records and widths", "[formats][accred]") {
    const FormFont font = read_accred_font(MemorySource("a.exe", acc::exe_with_font(100)));
    CHECK(font.first == 0x20);
    CHECK(font.last == 0xFF);
    const FormGlyph* a = font.glyph('A');
    REQUIRE(a != nullptr);
    CHECK(a->width == 5);
    CHECK(a->height == 8);
    CHECK(a->top == 8);
    CHECK(a->advance == 6);
    CHECK(a->pixels.size() == 40);
    const FormGlyph* space = font.glyph(' ');
    REQUIRE(space != nullptr);
    CHECK(space->pixels.empty());
    CHECK(space->advance == 4);
    CHECK(font.glyph(0x1F) == nullptr);
    CHECK(font.glyph(0xDB)->width == 8);
    // advance + 1 per glyph, minus the last spacing; a code without glyph is skipped
    CHECK(font.text_width("") == 0);
    CHECK(font.text_width("A") == 6);
    CHECK(font.text_width("AB") == 6 + 1 + 6);
    CHECK(font.text_width("A B") == 6 + 1 + 4 + 1 + 6);
    CHECK(font.text_width("A\x01"
                          "B") == 13);
}

TEST_CASE("form font: the known file offset is used when the header is there", "[formats][accred]") {
    const acc::Bytes exe = acc::exe_with_font(0x33454);
    const FormFont font = read_accred_font(MemorySource("a.exe", exe));
    CHECK(font.glyph('Z')->advance == 6);
}

TEST_CASE("form font: no header or a glyph table that leaves the file is an error", "[formats][accred]") {
    CHECK_THROWS_WITH(read_accred_font(MemorySource("none.exe", acc::Bytes(500, 7))),
                      ContainsSubstring("none.exe") && ContainsSubstring("no text font"));
    acc::Bytes exe = acc::exe_with_font(10);
    exe.resize(10 + 8 + 100);  // records cut off
    CHECK_THROWS_WITH(read_accred_font(MemorySource("cut.exe", exe)), ContainsSubstring("no text font"));
}
