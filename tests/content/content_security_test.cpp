// Security review M8.13: regression tests for the content readers that see mod files (PNG, FLAC), synthetic data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "memory_layer.hpp"
#include "oa4/content/edition.hpp"
#include "oa4/content/flac.hpp"
#include "oa4/content/png_decode.hpp"
#include "oa4/content/replacements.hpp"
#include "oa4/content/vfs.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/png.hpp"

namespace {

using namespace oa4;
using Bytes = std::vector<std::uint8_t>;
using Catch::Matchers::ContainsSubstring;

formats::Palette grey_palette() {
    formats::Palette p;
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const auto v = formats::expand_6bit(static_cast<std::uint8_t>(i / 4));
        p.colors[i] = {.r = v, .g = v, .b = v};
    }
    return p;
}

void put32(Bytes& out, std::uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out.push_back(static_cast<std::uint8_t>(v >> static_cast<unsigned>(shift)));
    }
}

// One PNG chunk with a correct CRC.
Bytes chunk(std::string_view type, const Bytes& body) {
    Bytes out;
    put32(out, static_cast<std::uint32_t>(body.size()));
    Bytes typed(type.begin(), type.end());
    typed.insert(typed.end(), body.begin(), body.end());
    out.insert(out.end(), typed.begin(), typed.end());
    put32(out, formats::crc32(typed));
    return out;
}

// A valid 4 x 2 indexed PNG (signature, IHDR, PLTE of 256 entries, IDAT, IEND) with `extra` inserted after PLTE.
Bytes png_with(const Bytes& extra) {
    const formats::IndexedImage img{.width = 4, .height = 2, .pixels = Bytes(8, 3)};
    Bytes png = formats::encode_png_indexed(img, grey_palette());
    const std::size_t plte = 8 + 25;
    const std::uint32_t plte_length = (std::uint32_t{png[plte]} << 24U) | (std::uint32_t{png[plte + 1]} << 16U) |
                                      (std::uint32_t{png[plte + 2]} << 8U) | png[plte + 3];
    const std::size_t after = plte + 12 + plte_length;
    png.insert(png.begin() + static_cast<std::ptrdiff_t>(after), extra.begin(), extra.end());
    return png;
}

// An IHDR chunk: width, height, bit depth, colour type, no interlace.
Bytes ihdr(std::uint32_t width, std::uint32_t height, std::uint8_t depth, std::uint8_t colour_type) {
    Bytes body;
    put32(body, width);
    put32(body, height);
    body.insert(body.end(), {depth, colour_type, 0, 0, 0});
    return chunk("IHDR", body);
}

// `png` with its IHDR replaced (the first chunk after the signature; its CRC recomputed).
Bytes with_header(Bytes png, std::uint32_t width, std::uint32_t height, std::uint8_t depth, std::uint8_t colour_type) {
    const Bytes header = ihdr(width, height, depth, colour_type);
    std::copy(header.begin(), header.end(), png.begin() + 8);
    return png;
}

Bytes cat(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const Bytes& p : parts) {
        out.insert(out.end(), p.begin(), p.end());
    }
    return out;
}

const Bytes kSignature{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};

}  // namespace

TEST_CASE("PNG: a second PLTE chunk is rejected (it grew the palette past 256 entries)", "[content][png][security]") {
    REQUIRE(content::decode_png(png_with({}), "ok.png").palette.size() == 256);
    Bytes colours;
    for (int i = 0; i < 256 * 3; ++i) {
        colours.push_back(static_cast<std::uint8_t>(i));
    }
    const Bytes twice = png_with(chunk("PLTE", colours));
    CHECK_THROWS_AS(content::decode_png(twice, "twice.png"), formats::FormatError);

    // Before the fix, Replacements compared all 512 entries with the 256 of the original palette (read past the
    // array). Now the file is rejected and the original stays.
    auto layer =
        std::make_shared<test::MemoryLayer>("evil", std::map<std::string, Bytes>{{"pictures/A.256.png", twice}});
    content::Vfs vfs;
    vfs.mount(layer);
    content::Replacements r(vfs);
    const formats::IndexedImage original{.width = 4, .height = 2, .pixels = Bytes(8, 0)};
    CHECK_FALSE(r.picture("A.256", original, grey_palette()).has_value());
    REQUIRE(r.rejections().size() == 1);
    CHECK_THAT(r.rejections()[0].reason, ContainsSubstring("PLTE"));
}

TEST_CASE("PNG: tRNS longer than the palette or before it is rejected", "[content][png][security]") {
    CHECK(content::decode_png(png_with(chunk("tRNS", Bytes(256, 255))), "ok.png").alpha.size() == 256);
    CHECK_THROWS_AS(content::decode_png(png_with(chunk("tRNS", Bytes(300, 0))), "long.png"), formats::FormatError);
}

TEST_CASE("PNG: a second IHDR is rejected (it changed size and depth after PLTE was checked)",
          "[content][png][security]") {
    // Review M8.13 R12: a 2 x 2 1-bit header with a 2-entry palette, then an 8-bit 64 x 64 header and its data. The
    // palette and tRNS checks had used the first header, the pixels the second.
    const formats::IndexedImage big{.width = 64, .height = 64, .pixels = Bytes(64 * 64, 200)};
    const Bytes valid = formats::encode_png_indexed(big, grey_palette());
    const Bytes second_header(valid.begin() + 8, valid.begin() + 8 + 25);
    const std::size_t plte = 8 + 25;
    const std::size_t plte_end = plte + 12 +
                                 ((std::size_t{valid[plte]} << 24U) | (std::size_t{valid[plte + 1]} << 16U) |
                                  (std::size_t{valid[plte + 2]} << 8U) | valid[plte + 3]);
    const Bytes rest(valid.begin() + static_cast<std::ptrdiff_t>(plte_end), valid.end());  // IDAT, IEND
    const Bytes two = cat({kSignature, ihdr(2, 2, 1, 3), chunk("PLTE", Bytes(6, 0)), second_header, rest});
    CHECK_THROWS_WITH(content::decode_png(two, "two.png"), ContainsSubstring("second IHDR"));
    // The same header twice in a row is just as wrong.
    const Bytes repeated =
        cat({Bytes(valid.begin(), valid.begin() + 33), second_header, Bytes(valid.begin() + 33, valid.end())});
    CHECK_THROWS_WITH(content::decode_png(repeated, "repeated.png"), ContainsSubstring("second IHDR"));
    CHECK(content::decode_png(valid, "valid.png").image.pixels.size() == 64 * 64);
}

TEST_CASE("PNG: the expected size and the pixel budget are checked at the header, before inflating",
          "[content][png][security]") {
    // Review M8.13 R7: a 4096 x 4096 RGBA header with a few bytes of image data made the decoder allocate 64 MiB
    // (and a valid 65 KB file 128 MiB) before any size check of the caller.
    const Bytes big =
        cat({kSignature, ihdr(4096, 4096, 8, 6), chunk("IDAT", Bytes{0x78, 0x9C, 0x03, 0x00}), chunk("IEND", {})});
    CHECK_THROWS_WITH(content::decode_png(big, "big.png", {.width = 10, .height = 4}),
                      ContainsSubstring("size 4096 x 4096, expected 10 x 4"));
    CHECK_THROWS_WITH(content::decode_png(big, "big.png", {.height = 4}),
                      ContainsSubstring("size 4096 x 4096, expected any x 4"));
    CHECK_THROWS_WITH(content::decode_png(big, "big.png", {.max_pixels = 1'000'000}),
                      ContainsSubstring("16777216 pixels, at most 1000000"));
    // Without limits the header passes and the broken data is reported (the buffer grows with the data only).
    CHECK_THROWS_WITH(content::decode_png(big, "big.png"), ContainsSubstring("image data is damaged"));

    // The exact size passes; a header that describes fewer or more rows than the data is damaged.
    const formats::IndexedImage img{.width = 4, .height = 2, .pixels = Bytes(8, 3)};
    const Bytes ok = formats::encode_png_indexed(img, grey_palette());
    CHECK(content::decode_png(ok, "ok.png", {.width = 4, .height = 2, .max_pixels = 8}).image.pixels.size() == 8);
    CHECK_THROWS_WITH(content::decode_png(ok, "ok.png", {.max_pixels = 7}), ContainsSubstring("at most 7"));
    CHECK_THROWS_WITH(content::decode_png(with_header(ok, 4, 1, 8, 3), "short.png"),
                      ContainsSubstring("more than 5 bytes, expected 5"));
    CHECK_THROWS_WITH(content::decode_png(with_header(ok, 4, 3, 8, 3), "long.png"),
                      ContainsSubstring("10 bytes, expected 15"));

    // HD art: the replacement is refused for its header, the original stays.
    content::Vfs vfs;
    vfs.mount(
        std::make_shared<test::MemoryLayer>("evil", std::map<std::string, Bytes>{{"hd/2x/pictures/A.256.png", big}}));
    content::Replacements r(vfs);
    const formats::IndexedImage original{.width = 5, .height = 2, .pixels = Bytes(10, 1)};
    CHECK_FALSE(r.hd_picture("A.256", original, grey_palette(), 2).has_value());
    REQUIRE(r.rejections().size() == 1);
    CHECK_THAT(r.rejections()[0].reason, ContainsSubstring("size 4096 x 4096, expected 10 x 4"));
    CHECK(content::hd_art_pixel_budget(4) == std::uint64_t{2560} * 1920);
}

TEST_CASE("FLAC: decoding stops at max_frames (FLAC bomb)", "[content][flac][security]") {
    // One second of silence compresses to a few hundred bytes; the cap stops it long before.
    const Bytes silence(std::size_t{content::kCdSampleRate} * 4, 0);
    const Bytes flac = content::encode_flac(silence, 0);
    CHECK(content::decode_flac(flac).size() == silence.size());
    CHECK(content::decode_flac(flac, content::kCdSampleRate).size() == silence.size());  // exactly at the cap
    CHECK_THROWS_AS(content::decode_flac(flac, 1000), content::ContentError);
}
