#include "oa4/formats/sprites.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "oa4/formats/error.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;

namespace {
using Bytes = std::vector<std::uint8_t>;

void put32(Bytes& b, std::size_t at, std::uint32_t v) {
    for (std::size_t i = 0; i < 4; ++i) {
        b[at + i] = static_cast<std::uint8_t>(v >> (8U * i));
    }
}
void put16(Bytes& b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<std::uint8_t>(v);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8U);
}

Bytes tile_dat() {
    Bytes b(TileDirectory::kFileSize);
    put32(b, 0 * 4, 0);
    put16(b, 0x800, 5);
    put16(b, 0xC00, 2);
    put32(b, 1 * 4, 64);  // sprite 1: second sprite, 3 rows
    put16(b, 0x800 + 2, 7);
    put16(b, 0xC00 + 2, 3);
    put32(b, 511 * 4, 0x01020304);
    put16(b, 0xC00 + 511 * 2, 9);
    return b;
}

Sprite make_sprite(std::uint32_t height) {
    Sprite s;
    s.image.width = 32;
    s.image.height = height;
    s.image.pixels.assign(32U * height, 0);
    s.y_offset = 5;
    return s;
}
}  // namespace

TEST_CASE("TILE.DAT: three tables of 512 entries", "[formats][sprites]") {
    const TileDirectory d = read_tile_dat(MemorySource("TILE.DAT", tile_dat()));
    CHECK(d.entry(0).offset == 0);
    CHECK(d.entry(0).y_offset == 5);
    CHECK(d.entry(0).height == 2);
    CHECK(d.entry(1).offset == 64);
    CHECK(d.entry(1).y_offset == 7);
    CHECK(d.entry(511).offset == 0x01020304);
    CHECK(d.entry(511).height == 9);
    CHECK(d.entry(2).height == 0);
    CHECK(d.non_empty_count() == 3);
    CHECK_THROWS_WITH(d.entry(512), ContainsSubstring("512"));
}

TEST_CASE("TILE.DAT with a wrong size is rejected", "[formats][sprites]") {
    CHECK_THROWS_WITH(read_tile_dat(MemorySource("TILE.DAT", Bytes(4095))),
                      ContainsSubstring("4096") && ContainsSubstring("4095"));
}

TEST_CASE("sprite() copies 32 x height pixels at the directory offset", "[formats][sprites]") {
    const TileDirectory d = read_tile_dat(MemorySource("TILE.DAT", tile_dat()));
    Bytes sheet(192);
    for (std::size_t i = 0; i < sheet.size(); ++i) {
        sheet[i] = static_cast<std::uint8_t>(i);
    }
    const SpriteSheet s(0, MemorySource("T01.X32", sheet));
    const Sprite a = s.sprite(d, 0);
    CHECK(a.image.width == 32);
    CHECK(a.image.height == 2);
    CHECK(a.y_offset == 5);
    CHECK(a.image.pixels.size() == 64);
    CHECK(a.image.pixels[63] == 63);
    const Sprite b = s.sprite(d, 1);
    CHECK(b.image.height == 3);
    CHECK(b.image.pixels.front() == 64);
    CHECK(b.image.pixels.back() == 159);
    const Sprite empty = s.sprite(d, 2);
    CHECK(empty.image.height == 0);
    CHECK(empty.image.pixels.empty());
}

TEST_CASE("sprite() validation names id, offset, height and file size", "[formats][sprites]") {
    const TileDirectory d = read_tile_dat(MemorySource("TILE.DAT", tile_dat()));
    const SpriteSheet s(0, MemorySource("T01.X32", Bytes(128)));  // sprite 1 needs 64 + 96 = 160 bytes
    CHECK_THROWS_WITH(s.sprite(d, 1), ContainsSubstring("T01.X32") && ContainsSubstring("sprite 1") &&
                                          ContainsSubstring("0x40") && ContainsSubstring("height 3") &&
                                          ContainsSubstring("0xa0") && ContainsSubstring("128"));
    CHECK_THROWS_WITH(s.sprite(d, 511), ContainsSubstring("sheet 7"));  // wrong sheet
    CHECK_THROWS_WITH(SpriteSheet(0, MemorySource("x", Bytes(33))), ContainsSubstring("33"));
    CHECK_THROWS_WITH(SpriteSheet(8, MemorySource("x", Bytes(32))), ContainsSubstring("8"));
}

TEST_CASE("shrink_half: size, y offset and row selection", "[formats][sprites]") {
    Sprite s = make_sprite(10);
    const Sprite h = shrink_half(s, 0);
    CHECK(h.image.width == 16);
    CHECK(h.image.height == 5);
    CHECK(h.y_offset == 3);  // (5 + 1) / 2
    s.y_offset = 6;
    CHECK(shrink_half(s, 0).y_offset == 3);  // (6 + 1) / 2
    CHECK(shrink_half(make_sprite(7), 0).image.height == 3);
}

TEST_CASE("shrink_half: parity 0 uses rows 1, 3, 5..; none is a multiple of 4, so pairs are merged",
          "[formats][sprites]") {
    Sprite s = make_sprite(4);
    for (std::uint32_t y = 0; y < 4; ++y) {
        for (std::uint32_t x = 0; x < 32; ++x) {
            s.image.pixels[y * 32 + x] = static_cast<std::uint8_t>(100 + y * 30 + x);  // 100..229: no keep index
        }
    }
    const Sprite h = shrink_half(s, 0);
    REQUIRE(h.image.height == 2);
    // Source rows 1 and 3; no right pixel (values 100..229) is a keep index, so the left pixel is taken.
    for (std::uint32_t x = 0; x < 16; ++x) {
        CHECK(h.image.pixels[x] == 130 + 2 * x);
        CHECK(h.image.pixels[16 + x] == 190 + 2 * x);
    }
}

TEST_CASE("shrink_half: parity bit 0 starts at row 0; rows multiple of 4 decimate", "[formats][sprites]") {
    Sprite s = make_sprite(8);
    for (std::uint32_t y = 0; y < 8; ++y) {
        for (std::uint32_t x = 0; x < 32; ++x) {
            s.image.pixels[y * 32 + x] = static_cast<std::uint8_t>(0x10 + y);
        }
    }
    // Source row 4 (result row 2): put a keep index on the right pixel of pair 0 and distinct left pixel.
    s.image.pixels[4 * 32 + 0] = 0x01;
    s.image.pixels[4 * 32 + 1] = 0x2E;
    // Source row 2 (result row 1): same pattern, but row 2 is not a multiple of 4, so the right pixel wins.
    s.image.pixels[2 * 32 + 0] = 0x01;
    s.image.pixels[2 * 32 + 1] = 0x2E;
    const Sprite h = shrink_half(s, 1);
    REQUIRE(h.image.height == 4);
    CHECK(h.image.pixels[0 * 16] == 0x10);  // row 0 is a multiple of 4: x = 0
    CHECK(h.image.pixels[1 * 16] == 0x2E);  // row 2: right pixel kept
    CHECK(h.image.pixels[2 * 16] == 0x01);  // row 4 is a multiple of 4: left pixel x = 0 although the right is special
    CHECK(h.image.pixels[3 * 16] == 0x16);  // row 6
    // Bit 0 only: parity 3 behaves like 1, parity 2 like 0.
    CHECK(shrink_half(s, 3).image.pixels == h.image.pixels);
    CHECK(shrink_half(s, 2).image.pixels == shrink_half(s, 0).image.pixels);
}

TEST_CASE("shrink_half keeps each of the ten special indices on the right of a pair", "[formats][sprites]") {
    for (const std::uint8_t keep : kHalfSizeKeepIndices) {
        Sprite s = make_sprite(2);
        s.image.pixels[32 + 6] = 0x05;  // row 1, pair 3 left
        s.image.pixels[32 + 7] = keep;  // right
        s.image.pixels[32 + 8] = 0x05;
        s.image.pixels[32 + 9] = 0x06;  // not special
        const Sprite h = shrink_half(s, 0);
        INFO("index " << static_cast<int>(keep));
        CHECK(h.image.pixels[3] == keep);
        CHECK(h.image.pixels[4] == 0x05);
    }
    CHECK(kHalfSizeKeepIndices.size() == 10);
}

TEST_CASE("shrink_half rejects sprites that are not 32 wide", "[formats][sprites]") {
    Sprite s;
    s.image.width = 16;
    s.image.height = 2;
    s.image.pixels.assign(32, 0);
    CHECK_THROWS_AS(shrink_half(s, 0), FormatError);
}

TEST_CASE("shrink_half of an empty sprite is empty", "[formats][sprites]") {
    const Sprite h = shrink_half(make_sprite(0), 0);
    CHECK(h.image.height == 0);
    CHECK(h.image.pixels.empty());
}
