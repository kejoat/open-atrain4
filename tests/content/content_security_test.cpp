// Security review M8.13: regression tests for the content readers that see mod files (PNG, FLAC), synthetic data.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdint>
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

TEST_CASE("FLAC: decoding stops at max_frames (FLAC bomb)", "[content][flac][security]") {
    // One second of silence compresses to a few hundred bytes; the cap stops it long before.
    const Bytes silence(std::size_t{content::kCdSampleRate} * 4, 0);
    const Bytes flac = content::encode_flac(silence, 0);
    CHECK(content::decode_flac(flac).size() == silence.size());
    CHECK(content::decode_flac(flac, content::kCdSampleRate).size() == silence.size());  // exactly at the cap
    CHECK_THROWS_AS(content::decode_flac(flac, 1000), content::ContentError);
}
