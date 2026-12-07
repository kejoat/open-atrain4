// BMP / PNG / JPG picture files of the BMP button (issue #125): each format is written and read back.
#include "oa4/content/image_export.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#include <stb_image.h>

#include "../test_tmp.hpp"
#include "oa4/content/png_decode.hpp"

using namespace oa4;
using content::ImageFormat;

namespace {

constexpr std::uint32_t kW = 37;  // not a multiple of 4: the BMP rows are padded
constexpr std::uint32_t kH = 21;

// A smooth gradient: JPEG keeps it within a few levels, which a noisy picture would not.
std::vector<std::uint8_t> gradient() {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(kW) * kH * 4);
    for (std::uint32_t y = 0; y < kH; ++y) {
        for (std::uint32_t x = 0; x < kW; ++x) {
            std::uint8_t* p = &px[(static_cast<std::size_t>(y) * kW + x) * 4];
            p[0] = static_cast<std::uint8_t>(x * 6);
            p[1] = static_cast<std::uint8_t>(y * 10);
            p[2] = static_cast<std::uint8_t>(100 + x + y);
            p[3] = 255;
        }
    }
    return px;
}

std::vector<std::uint8_t> read_all(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_CASE("picture export: PNG is lossless and readable", "[content][image]") {
    const std::filesystem::path file = test::unique_root("oa4-picture-png") / "map.PNG";
    const std::vector<std::uint8_t> px = gradient();
    REQUIRE(content::write_picture(file, ImageFormat::png, kW, kH, px));
    const std::vector<std::uint8_t> bytes = read_all(file);
    const content::DecodedPng png = content::decode_png(bytes, "test", {.width = kW, .height = kH});
    REQUIRE(png.true_colour());
    CHECK(png.rgba == px);
}

TEST_CASE("picture export: JPG decodes to the same size and nearly the same colours", "[content][image]") {
    const std::filesystem::path file = test::unique_root("oa4-picture-jpg") / "map.JPG";
    const std::vector<std::uint8_t> px = gradient();
    REQUIRE(content::write_picture(file, ImageFormat::jpg, kW, kH, px));
    const std::vector<std::uint8_t> bytes = read_all(file);
    REQUIRE(bytes.size() > 4);
    CHECK(bytes[0] == 0xFF);
    CHECK(bytes[1] == 0xD8);  // SOI
    int w = 0;
    int h = 0;
    int comp = 0;
    stbi_uc* decoded = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &comp, 4);
    REQUIRE(decoded != nullptr);
    CHECK(w == static_cast<int>(kW));
    CHECK(h == static_cast<int>(kH));
    int worst = 0;
    for (std::size_t i = 0; i < px.size(); i += 4) {
        for (std::size_t c = 0; c < 3; ++c) {
            worst = std::max(worst, std::abs(static_cast<int>(decoded[i + c]) - static_cast<int>(px[i + c])));
        }
    }
    stbi_image_free(decoded);
    CHECK(worst <= 24);
}

TEST_CASE("picture export: BMP is a 24-bit bottom-up file with padded rows", "[content][image]") {
    const std::vector<std::uint8_t> px = gradient();
    const std::vector<std::uint8_t> bmp = content::encode_picture(ImageFormat::bmp, kW, kH, px);
    const std::size_t stride = (kW * 3 + 3) / 4 * 4;
    REQUIRE(bmp.size() == 54 + stride * kH);
    CHECK(bmp[0] == 'B');
    CHECK(bmp[1] == 'M');
    const auto u32 = [&](std::size_t at) {
        return static_cast<std::uint32_t>(bmp[at] | (bmp[at + 1] << 8U) | (bmp[at + 2] << 16U) |
                                          (static_cast<std::uint32_t>(bmp[at + 3]) << 24U));
    };
    CHECK(u32(2) == bmp.size());
    CHECK(u32(10) == 54);
    CHECK(u32(18) == kW);
    CHECK(u32(22) == kH);
    CHECK(bmp[28] == 24);
    // The first stored row is the picture's last; the bytes are B, G, R.
    const std::size_t last_row = static_cast<std::size_t>(kH - 1) * kW * 4;
    CHECK(bmp[54 + 0] == px[last_row + 2]);
    CHECK(bmp[54 + 1] == px[last_row + 1]);
    CHECK(bmp[54 + 2] == px[last_row + 0]);
    const std::size_t top = 54 + stride * (kH - 1);  // the picture's first row
    CHECK(bmp[top + 3] == px[4 + 2]);                // pixel (1, 0), blue
    const std::filesystem::path file = test::unique_root("oa4-picture-bmp") / "map.BMP";
    REQUIRE(content::write_picture(file, ImageFormat::bmp, kW, kH, px));
    CHECK(read_all(file) == bmp);
}

TEST_CASE("picture export: bad input is refused and leaves no file", "[content][image]") {
    const std::filesystem::path dir = test::unique_root("oa4-picture-bad");
    const std::vector<std::uint8_t> px = gradient();
    for (const ImageFormat f : {ImageFormat::bmp, ImageFormat::png, ImageFormat::jpg}) {
        CHECK(content::encode_picture(f, 0, kH, px).empty());
        CHECK(content::encode_picture(f, kW, kH, std::span(px).first(px.size() - 1)).empty());
        const std::filesystem::path file = dir / (std::string("bad.") + std::string(content::format_label(f)));
        CHECK_FALSE(content::write_picture(file, f, kW, kH + 1, px));
        CHECK_FALSE(std::filesystem::exists(file));
    }
}

TEST_CASE("picture export: format names and stepping", "[content][image]") {
    CHECK(content::next_format(ImageFormat::bmp) == ImageFormat::png);
    CHECK(content::next_format(ImageFormat::png) == ImageFormat::jpg);
    CHECK(content::next_format(ImageFormat::jpg) == ImageFormat::bmp);
    CHECK(content::format_label(ImageFormat::jpg) == "JPG");
    ImageFormat f = ImageFormat::bmp;
    CHECK(content::parse_format("png", f));
    CHECK(f == ImageFormat::png);
    CHECK_FALSE(content::parse_format("gif", f));
    CHECK(f == ImageFormat::png);
}
