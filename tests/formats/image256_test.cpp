#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "oa4/formats/error.hpp"
#include "oa4/formats/indexed_image.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;

namespace {
std::vector<std::uint8_t> make_256(std::uint16_t w, std::uint16_t h, std::size_t pixel_bytes, std::uint16_t flags = 1) {
    std::vector<std::uint8_t> v(32, 0);
    const std::string name = "TEST    .256";
    std::copy(name.begin(), name.end(), v.begin());
    v[0x0C] = 0xAB;  // unknown header byte that must survive in raw_header
    v[0x18] = static_cast<std::uint8_t>(flags);
    v[0x19] = static_cast<std::uint8_t>(flags >> 8U);
    v[0x1A] = static_cast<std::uint8_t>(h);
    v[0x1B] = static_cast<std::uint8_t>(h >> 8U);
    v[0x1C] = static_cast<std::uint8_t>(w);
    v[0x1D] = static_cast<std::uint8_t>(w >> 8U);
    for (std::size_t i = 0; i < pixel_bytes; ++i) {
        v.push_back(static_cast<std::uint8_t>(i));
    }
    return v;
}
}  // namespace

TEST_CASE(".256 header and pixels", "[formats][image]") {
    const Image256 img = read_256(MemorySource("t.256", make_256(300, 2, 600, 0x10)));
    CHECK(img.name == "TEST    .256");
    CHECK(img.flags == 0x10);
    CHECK(img.image.width == 300);
    CHECK(img.image.height == 2);
    REQUIRE(img.image.pixels.size() == 600);
    CHECK(img.image.pixels[299] == static_cast<std::uint8_t>(299));
    CHECK(img.raw_header[0x0C] == 0xAB);
    CHECK(img.trailing_bytes == 0);
}

TEST_CASE(".256 with extra bytes keeps a count", "[formats][image]") {
    const Image256 img = read_256(MemorySource("t.256", make_256(4, 4, 20)));
    CHECK(img.trailing_bytes == 4);
    CHECK(img.image.pixels.size() == 16);
}

TEST_CASE(".256 errors name file, expected and actual size", "[formats][image]") {
    CHECK_THROWS_WITH(read_256(MemorySource("short.256", make_256(4, 4, 10))),
                      ContainsSubstring("short.256") && ContainsSubstring("48") && ContainsSubstring("42"));
    CHECK_THROWS_WITH(read_256(MemorySource("tiny.256", std::vector<std::uint8_t>(10))),
                      ContainsSubstring("tiny.256") && ContainsSubstring("header"));
    CHECK_THROWS_AS(read_256(MemorySource("zero.256", make_256(0, 5, 0))), FormatError);
}
