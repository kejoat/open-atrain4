// HD target for larger replacement art (D6 (b), docs/design/hd-art.md) on synthetic images only.
#include "oa4/render/hd_canvas.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <vector>

#include "oa4/formats/hd_image.hpp"

using namespace oa4;
using formats::Rgb;
using render::HdCanvas;
using render::Point;
using render::Rect;

namespace {

formats::Palette ramp() {
    formats::Palette p;
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        p.colors[i] = {.r = v, .g = static_cast<std::uint8_t>(255 - i), .b = static_cast<std::uint8_t>(i / 2)};
    }
    return p;
}

// 2 x 1 original pixels at scale 2: left half index 5, right half index 0 except one pixel 9.
formats::HdImage two_by_one() {
    return formats::make_hd_image(formats::IndexedImage{.width = 4, .height = 2, .pixels = {5, 5, 0, 9, 5, 5, 0, 0}},
                                  2);
}

}  // namespace

TEST_CASE("art scale: the largest available scale that divides the density", "[render][hd]") {
    const std::array<std::int32_t, 2> two_four{2, 4};
    CHECK(render::choose_art_scale(1, two_four) == 1);
    CHECK(render::choose_art_scale(2, two_four) == 2);
    CHECK(render::choose_art_scale(3, two_four) == 1);
    CHECK(render::choose_art_scale(4, two_four) == 4);
    CHECK(render::choose_art_scale(6, two_four) == 2);
    CHECK(render::choose_art_scale(8, two_four) == 4);
    const std::array<std::int32_t, 3> odd{3, 5, 1};  // 5 and 1 are no art scales
    CHECK(render::choose_art_scale(9, odd) == 3);
    CHECK(render::choose_art_scale(10, odd) == 1);
    CHECK(render::choose_art_scale(4, {}) == 1);
}

TEST_CASE("true-colour pixels follow the palette through their anchor", "[render][hd]") {
    const Rgb colour{.r = 120, .g = 90, .b = 60};
    const Rgb ref{.r = 100, .g = 100, .b = 50};
    // Daylight: exactly the art's colour.
    CHECK(render::hd_pixel_colour(colour, ref, ref) == colour);
    // Half as bright (night bank, dimmed map): the anchor and the detail both halve.
    const Rgb half{.r = 50, .g = 50, .b = 25};
    CHECK(render::hd_pixel_colour(colour, ref, half) == Rgb{.r = 60, .g = 45, .b = 30});
    // Faded to black: black.
    CHECK(render::hd_pixel_colour(colour, ref, Rgb{}) == Rgb{});
    // A brighter anchor (winter): the detail is added unscaled, clamped.
    CHECK(render::hd_pixel_colour(colour, ref, Rgb{.r = 250, .g = 250, .b = 250}) == Rgb{.r = 255, .g = 240, .b = 255});
}

TEST_CASE("HD canvas: blocks, upscale and bounds", "[render][hd]") {
    HdCanvas hd;
    CHECK_THROWS_AS(hd.reset({0, 0, 4, 4}, 5), std::invalid_argument);
    CHECK_THROWS_AS(hd.reset({0, 0, 9000, 4}, 2), std::invalid_argument);
    hd.reset({10, 20, 4, 3}, 3, 7);
    CHECK(hd.size() == render::Size{12, 9});
    CHECK(hd.index_at({11, 8}) == 7);
    CHECK_THROWS_AS(hd.index_at({12, 0}), std::out_of_range);

    hd.put({11, 21}, 4);  // logical (11, 21) = HD (3..5, 3..5)
    hd.put({9, 20}, 4);   // outside the area: ignored
    CHECK(hd.index_at({3, 3}) == 4);
    CHECK(hd.index_at({5, 5}) == 4);
    CHECK(hd.index_at({6, 5}) == 7);
    CHECK(hd.index_at({2, 3}) == 7);
    CHECK(hd.colours().empty());

    render::Framebuffer8 fb({20, 30}, 0);
    fb.put({13, 22}, 8);
    hd.upscale(fb, {12, 21, 8, 8});  // clipped to the area: logical x 12..13, y 21..22
    CHECK(hd.index_at({11, 8}) == 8);
    CHECK(hd.index_at({6, 3}) == 0);
    CHECK(hd.index_at({0, 0}) == 7);  // outside the rectangle
}

TEST_CASE("HD canvas: blit with transparency, clip, mirror, row limit and remap", "[render][hd]") {
    HdCanvas hd;
    hd.reset({0, 0, 4, 2}, 2, 1);
    const formats::HdImage img = two_by_one();
    hd.blit(img, {1, 0}, {0, 0, 4, 2}, {});
    CHECK(hd.index_at({2, 0}) == 5);
    CHECK(hd.index_at({3, 1}) == 5);
    CHECK(hd.index_at({4, 0}) == 1);  // index 0: transparent
    CHECK(hd.index_at({5, 0}) == 9);

    hd.reset({0, 0, 4, 2}, 2, 1);
    hd.blit(img, {1, 0}, {0, 0, 4, 2}, {.mirrored = true});
    CHECK(hd.index_at({2, 0}) == 9);
    CHECK(hd.index_at({4, 0}) == 5);

    hd.reset({0, 0, 4, 2}, 2, 1);
    hd.blit(img, {-1, 0}, {0, 0, 4, 2}, {});  // the left half is cut by the canvas
    CHECK(hd.index_at({1, 0}) == 9);
    CHECK(hd.index_at({0, 0}) == 1);

    hd.reset({0, 0, 4, 2}, 2, 1);
    hd.blit(img, {0, 0}, {0, 0, 1, 2}, {});  // clip: logical column 0 only
    CHECK(hd.index_at({1, 0}) == 5);
    CHECK(hd.index_at({3, 0}) == 1);

    hd.reset({0, 0, 4, 2}, 2, 1);
    std::array<std::uint8_t, 256> remap{};
    for (std::size_t i = 0; i < remap.size(); ++i) {
        remap[i] = static_cast<std::uint8_t>(i);
    }
    remap[5] = 6;
    hd.blit(img, {0, 0}, {0, 0, 4, 2}, {.transparent_zero = false, .max_rows = 0, .remap = &remap});
    CHECK(hd.index_at({0, 0}) == 1);  // no rows
    hd.blit(img, {0, 0}, {0, 0, 4, 2}, {.transparent_zero = false, .remap = &remap});
    CHECK(hd.index_at({0, 0}) == 6);
    CHECK(hd.index_at({2, 0}) == 0);  // opaque index 0 (pictures)

    hd.reset({0, 0, 4, 2}, 3, 1);
    hd.blit(img, {0, 0}, {0, 0, 4, 2}, {});  // scale 2 art on a 3x canvas: skipped
    CHECK(hd.index_at({0, 0}) == 1);
}

TEST_CASE("HD canvas: true-colour art converts with the palette shown now", "[render][hd]") {
    const formats::Palette reference = ramp();
    // 1 x 1 original at scale 2: three opaque pixels of one colour and one transparent pixel.
    const std::vector<std::uint8_t> rgba{200, 50, 90, 255, 200, 50, 90, 255, 0, 0, 0, 0, 200, 50, 90, 255};
    const formats::HdImage art = formats::make_hd_image(2, 2, rgba, reference, 2, true);
    REQUIRE(art.true_colour());
    const std::uint8_t anchor = art.indices[0];
    CHECK(anchor != 0);
    CHECK(art.indices[2] == 0);
    CHECK(art.colours[2] == 0);

    HdCanvas hd;
    hd.reset({0, 0, 2, 1}, 2, 3);
    hd.blit(art, {1, 0}, {0, 0, 2, 1}, {});
    CHECK(hd.colour_at({2, 0}) == formats::pack_true_colour({.r = 200, .g = 50, .b = 90}));
    CHECK(hd.colour_at({2, 1}) == 0);  // transparent pixel: the block below stays
    CHECK(hd.index_at({2, 1}) == 3);

    render::Rgba32Image out;
    render::to_rgba32(hd, reference, reference, {}, out);
    REQUIRE(out.size == render::Size{4, 2});
    const auto px = [&](int x, int y) {
        const std::size_t i = (static_cast<std::size_t>(y) * 4 + static_cast<std::size_t>(x)) * 4;
        return Rgb{.r = out.bytes[i], .g = out.bytes[i + 1], .b = out.bytes[i + 2]};
    };
    CHECK(px(2, 0) == Rgb{.r = 200, .g = 50, .b = 90});  // daylight: the art's own colour
    CHECK(px(0, 0) == reference.colors[3]);

    // A later put() over a true-colour pixel makes it indexed again.
    hd.put({1, 0}, 4);
    CHECK(hd.colour_at({2, 0}) == 0);

    // Regions: the right logical column black (fade), the true colour goes black too.
    hd.blit(art, {1, 0}, {0, 0, 2, 1}, {});
    const formats::Palette black{};
    const std::array<render::PaletteRegion, 1> regions{render::PaletteRegion{.rect = {1, 0, 1, 1}, .palette = &black}};
    render::to_rgba32(hd, reference, reference, regions, out);
    CHECK(px(2, 0) == Rgb{});
    CHECK(px(0, 0) == reference.colors[3]);
}

TEST_CASE("HD canvas: a livery remap moves a true-colour pixel with its anchor", "[render][hd]") {
    const formats::Palette reference = ramp();
    // One true-colour pixel 4 above entry 0x10 in red, anchored to 0x10.
    formats::HdImage art{.scale = 2, .width = 2, .height = 2, .indices = {0x10, 0x10, 0x10, 0x10}, .colours = {}};
    const Rgb c{.r = 0x14, .g = 0xEF, .b = 0x08};
    art.colours.assign(4, formats::pack_true_colour(c));
    std::array<std::uint8_t, 256> remap{};
    for (std::size_t i = 0; i < remap.size(); ++i) {
        remap[i] = static_cast<std::uint8_t>(i);
    }
    remap[0x10] = 0x30;

    HdCanvas hd;
    hd.reset({0, 0, 1, 1}, 2);
    hd.blit(art, {0, 0}, {0, 0, 1, 1}, {.remap = &remap, .reference = &reference});
    CHECK(hd.index_at({0, 0}) == 0x30);
    // reference[0x10] = (16, 239, 8), reference[0x30] = (48, 207, 24): the detail (+4, 0, 0) is kept.
    CHECK(hd.colour_at({0, 0}) == formats::pack_true_colour({.r = 0x34, .g = 0xCF, .b = 0x18}));

    hd.blit(art, {0, 0}, {0, 0, 1, 1}, {.remap = &remap});  // no reference: the livery's palette colour
    CHECK(hd.index_at({1, 1}) == 0x30);
    CHECK(hd.colour_at({1, 1}) == 0);
}

TEST_CASE("HD canvas: the conversion gives hd_pixel_colour for every true-colour pixel and palette", "[render][hd]") {
    const formats::Palette reference = ramp();
    // 16 x 16 HD pixels, every anchor and a spread of colours, converted with darker, brighter and tinted palettes.
    formats::HdImage art{.scale = 2, .width = 16, .height = 16, .indices = {}, .colours = {}};
    for (std::uint32_t i = 0; i < 256; ++i) {
        art.indices.push_back(static_cast<std::uint8_t>(i == 0 ? 1 : i));
        art.colours.push_back(formats::pack_true_colour({.r = static_cast<std::uint8_t>(i * 37),
                                                         .g = static_cast<std::uint8_t>(255 - i),
                                                         .b = static_cast<std::uint8_t>(i * 11)}));
    }
    HdCanvas hd;
    hd.reset({0, 0, 8, 8}, 2);
    hd.blit(art, {0, 0}, {0, 0, 8, 8}, {.transparent_zero = false});
    formats::Palette night;
    formats::Palette snow;
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const Rgb r = reference.colors[i];
        night.colors[i] = {.r = static_cast<std::uint8_t>(r.r / 3),
                           .g = static_cast<std::uint8_t>(r.g / 4),
                           .b = static_cast<std::uint8_t>(r.b / 2)};
        snow.colors[i] = {.r = static_cast<std::uint8_t>(std::min(255, r.r + 90)),
                          .g = 250,
                          .b = static_cast<std::uint8_t>(i % 2 == 0 ? 255 : r.b)};
    }
    const std::array<const formats::Palette*, 3> palettes{&reference, &night, &snow};
    for (const formats::Palette* now : palettes) {
        render::Rgba32Image out;
        render::to_rgba32(hd, *now, reference, {}, out);
        for (std::size_t i = 0; i < art.indices.size(); ++i) {
            const Rgb want = render::hd_pixel_colour(formats::unpack_true_colour(art.colours[i]),
                                                     reference.colors[art.indices[i]], now->colors[art.indices[i]]);
            CHECK(Rgb{.r = out.bytes[i * 4], .g = out.bytes[i * 4 + 1], .b = out.bytes[i * 4 + 2]} == want);
        }
    }
}
