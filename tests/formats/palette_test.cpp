#include "oa4/formats/palette.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdlib>

#include "oa4/formats/error.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;

namespace {
std::vector<std::uint8_t> ramp_bank(std::uint8_t start) {
    std::vector<std::uint8_t> v(Palette::kBytes);
    for (std::size_t i = 0; i < v.size(); ++i) {
        v[i] = static_cast<std::uint8_t>((start + i) % 64);
    }
    return v;
}
}  // namespace

TEST_CASE("6-bit to 8-bit expansion maps 0..63 onto 0..255", "[formats][palette]") {
    CHECK(expand_6bit(0) == 0);
    CHECK(expand_6bit(63) == 255);
    CHECK(expand_6bit(32) == 130);
    CHECK(expand_6bit(1) == 4);
    CHECK(expand_6bit(11) == 45);   // the bit trick (v << 2) | (v >> 4) would give 44
    CHECK(expand_6bit(48) == 194);  // ... and 195 here
    for (int v = 0; v < 64; ++v) {
        const int e = expand_6bit(static_cast<std::uint8_t>(v));
        CHECK(e == (v * 255 + 31) / 63);  // round(v * 255 / 63), as DOSBox Staging converts the DAC
        CHECK(std::abs(e * 63 - v * 255) <= 31);
    }
}

TEST_CASE("PAL is 768 bytes of 8-bit RGB", "[formats][palette]") {
    std::vector<std::uint8_t> bytes(Palette::kBytes);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<std::uint8_t>(i * 7);
    }
    const Palette p = read_pal(MemorySource("t.pal", bytes));
    CHECK(p.colors[0] == Rgb{0, 7, 14});
    CHECK(p.colors[255].b == static_cast<std::uint8_t>(767 * 7));

    CHECK_THROWS_WITH(read_pal(MemorySource("short.pal", std::vector<std::uint8_t>(767))),
                      ContainsSubstring("short.pal") && ContainsSubstring("767"));
}

TEST_CASE("COL holds several 6-bit banks", "[formats][palette]") {
    auto data = ramp_bank(0);
    const auto second = ramp_bank(5);
    data.insert(data.end(), second.begin(), second.end());
    const ColBanks cols = read_col(MemorySource("t.col", data));
    REQUIRE(cols.bank_count() == 2);
    CHECK(cols.bank(0).colors[0] == Rgb{0, expand_6bit(1), expand_6bit(2)});
    CHECK(cols.bank(1).colors[0] == Rgb{expand_6bit(5), expand_6bit(6), expand_6bit(7)});
    CHECK_THROWS_WITH(cols.bank(2), ContainsSubstring("bank 2"));
}

TEST_CASE("COL rejects bad sizes and values above 63", "[formats][palette]") {
    CHECK_THROWS_WITH(read_col(MemorySource("a.col", std::vector<std::uint8_t>(800))), ContainsSubstring("a.col"));
    CHECK_THROWS_AS(read_col(MemorySource("e.col", {})), FormatError);
    auto bad = ramp_bank(0);
    bad[300] = 64;
    CHECK_THROWS_WITH(read_col(MemorySource("b.col", bad)), ContainsSubstring("entry 100") && ContainsSubstring("64"));
}

TEST_CASE("dac_view: 8-bit values lose their low two bits, then widen like a 6-bit bank", "[formats][palette]") {
    Palette p;
    p.colors[0] = {0, 3, 255};
    p.colors[1] = {4, 130, 131};
    p.colors[2] = {252, 251, 7};
    const Palette d = dac_view(p);
    CHECK(d.colors[0] == Rgb{0, 0, 255});
    CHECK(d.colors[1] == Rgb{expand_6bit(1), expand_6bit(32), expand_6bit(32)});
    CHECK(d.colors[2] == Rgb{255, expand_6bit(62), expand_6bit(1)});
    CHECK(dac_view(d) == d);  // a widened 6-bit value stays
}

TEST_CASE("greyscale ramp", "[formats][palette]") {
    const Palette p = greyscale_palette();
    CHECK(p.colors[0] == Rgb{0, 0, 0});
    CHECK(p.colors[200] == Rgb{200, 200, 200});
}
