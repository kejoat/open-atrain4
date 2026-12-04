#include "oa4/formats/png.hpp"

#include <catch2/catch_test_macros.hpp>

#include "oa4/formats/error.hpp"

using namespace oa4::formats;

namespace {
using Bytes = std::vector<std::uint8_t>;

struct Chunk {
    std::string type;
    Bytes data;
};

std::uint32_t rd32(const Bytes& b, std::size_t at) {
    return (std::uint32_t{b[at]} << 24U) | (std::uint32_t{b[at + 1]} << 16U) | (std::uint32_t{b[at + 2]} << 8U) |
           b[at + 3];
}

// Re-parses a PNG: checks signature and every chunk CRC.
std::vector<Chunk> parse_png(const Bytes& png) {
    const Bytes sig{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    REQUIRE(png.size() > 8);
    REQUIRE(Bytes(png.begin(), png.begin() + 8) == sig);
    std::vector<Chunk> chunks;
    std::size_t pos = 8;
    while (pos < png.size()) {
        const std::uint32_t len = rd32(png, pos);
        REQUIRE(pos + 12 + len <= png.size());
        const std::uint8_t* at = png.data() + pos;  // pointer arithmetic: no size_t -> difference_type conversion
        Chunk c{std::string(at + 4, at + 8), Bytes(at + 8, at + 8 + len)};
        const std::uint32_t crc = crc32(std::span<const std::uint8_t>(png).subspan(pos + 4, 4 + len));
        CHECK(rd32(png, pos + 8 + len) == crc);
        chunks.push_back(std::move(c));
        pos += 12 + len;
    }
    return chunks;
}

// Inflates stored-only zlib data and verifies the Adler-32.
Bytes unzlib_stored(const Bytes& z) {
    REQUIRE(z.size() >= 6);
    CHECK(z[0] == 0x78);
    Bytes out;
    std::size_t pos = 2;
    bool last = false;
    while (!last) {
        last = (z[pos] & 1U) != 0;
        CHECK((z[pos] & 6U) == 0);  // BTYPE 00 = stored
        const std::size_t n = std::size_t{z[pos + 1]} | (std::size_t{z[pos + 2]} << 8U);
        CHECK(static_cast<std::uint16_t>(~(z[pos + 3] | (z[pos + 4] << 8U))) == n);
        out.insert(out.end(), z.data() + pos + 5, z.data() + pos + 5 + n);
        pos += 5 + n;
    }
    CHECK(rd32(z, pos) == adler32(out));
    CHECK(pos + 4 == z.size());
    return out;
}
}  // namespace

TEST_CASE("CRC-32 and Adler-32 known values", "[formats][png]") {
    const std::string s = "123456789";
    const Bytes b(s.begin(), s.end());
    CHECK(crc32(b) == 0xCBF43926U);
    CHECK(adler32(b) == 0x091E01DEU);
    CHECK(crc32({}) == 0);
    CHECK(adler32({}) == 1);
}

TEST_CASE("indexed PNG round trip", "[formats][png]") {
    IndexedImage img{3, 2, {0, 1, 2, 3, 4, 255}};
    Palette pal = greyscale_palette();
    pal.colors[1] = {10, 20, 30};
    const auto chunks = parse_png(encode_png_indexed(img, pal));
    REQUIRE(chunks.size() == 4);
    CHECK(chunks[0].type == "IHDR");
    CHECK(chunks[1].type == "PLTE");
    CHECK(chunks[2].type == "IDAT");
    CHECK(chunks[3].type == "IEND");
    CHECK(rd32(chunks[0].data, 0) == 3);
    CHECK(rd32(chunks[0].data, 4) == 2);
    CHECK(chunks[0].data[8] == 8);
    CHECK(chunks[0].data[9] == 3);
    REQUIRE(chunks[1].data.size() == 768);
    CHECK(chunks[1].data[3] == 10);
    CHECK(chunks[1].data[5] == 30);
    CHECK(unzlib_stored(chunks[2].data) == Bytes{0, 0, 1, 2, 0, 3, 4, 255});
}

TEST_CASE("large images need several stored blocks", "[formats][png]") {
    IndexedImage img{640, 480, Bytes(640 * 480)};
    for (std::size_t i = 0; i < img.pixels.size(); ++i) {
        img.pixels[i] = static_cast<std::uint8_t>(i * 13);
    }
    const auto chunks = parse_png(encode_png_indexed(img, greyscale_palette()));
    const Bytes raw = unzlib_stored(chunks[2].data);
    REQUIRE(raw.size() == 641 * 480);
    CHECK(raw[641 * 479 + 1 + 639] == img.pixels[479 * 640 + 639]);
}

TEST_CASE("RGBA PNG and to_rgba", "[formats][png]") {
    IndexedImage img{2, 1, {1, 0}};
    Palette pal;
    pal.colors[1] = {1, 2, 3};
    const Bytes rgba = to_rgba(img, pal);
    CHECK(rgba == Bytes{1, 2, 3, 255, 0, 0, 0, 255});
    const auto chunks = parse_png(encode_png_rgba(2, 1, rgba));
    REQUIRE(chunks.size() == 3);  // no PLTE
    CHECK(chunks[0].data[9] == 6);
    CHECK(unzlib_stored(chunks[1].data).size() == 1 + 8);
}

TEST_CASE("PNG writer validates sizes", "[formats][png]") {
    CHECK_THROWS_AS(encode_png_indexed(IndexedImage{2, 2, {1, 2, 3}}, greyscale_palette()), FormatError);
    CHECK_THROWS_AS(encode_png_indexed(IndexedImage{}, greyscale_palette()), FormatError);
    CHECK_THROWS_AS(encode_png_rgba(1, 1, Bytes(3)), FormatError);
}
