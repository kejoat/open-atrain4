#include "oa4/render/framebuffer.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>

using oa4::render::Framebuffer8;
using oa4::render::Point;
using oa4::render::Rect;
using oa4::render::Size;

TEST_CASE("framebuffer size, fill and bounds", "[render][framebuffer]") {
    Framebuffer8 fb({4, 3}, 7);
    CHECK(fb.size() == Size{4, 3});
    CHECK(fb.pixels().size() == 12);
    CHECK(fb.at({3, 2}) == 7);
    CHECK_THROWS_AS(fb.at({4, 0}), std::out_of_range);
    CHECK_THROWS_AS(fb.at({0, -1}), std::out_of_range);
    CHECK_THROWS_AS(fb.row(3), std::out_of_range);
    CHECK_THROWS_AS(Framebuffer8({-1, 5}), std::invalid_argument);
    CHECK_THROWS_AS(Framebuffer8({oa4::render::kMaxFramebufferSide + 1, 1}), std::invalid_argument);

    fb.resize({2, 2}, 1);
    CHECK(fb.pixels().size() == 4);
    CHECK(fb.at({1, 1}) == 1);
    fb.fill(9);
    CHECK(fb.at({0, 0}) == 9);
}

TEST_CASE("clipped drawing ignores pixels outside", "[render][framebuffer]") {
    Framebuffer8 fb({4, 4}, 0);
    fb.put({-1, 0}, 5);
    fb.put({4, 4}, 5);
    fb.put({2, 1}, 5);
    CHECK(fb.at({2, 1}) == 5);
    fb.fill_rect({-2, -2, 4, 4}, 3);  // covers (0,0)..(1,1)
    CHECK(fb.at({0, 0}) == 3);
    CHECK(fb.at({1, 1}) == 3);
    CHECK(fb.at({2, 2}) == 0);
    fb.fill_rect({3, 3, 100, 100}, 4);
    CHECK(fb.at({3, 3}) == 4);
    fb.fill_rect({1, 1, 0, 5}, 8);  // empty
    CHECK(fb.at({1, 2}) == 0);
    const auto row = fb.row(0);
    CHECK(row.size() == 4);
    CHECK(row[0] == 3);
}

TEST_CASE("indexed to RGBA conversion uses the palette", "[render][framebuffer]") {
    oa4::formats::Palette palette = oa4::formats::greyscale_palette();
    palette.colors[1] = {10, 20, 30};
    palette.colors[255] = {255, 0, 128};
    Framebuffer8 fb({3, 2}, 0);
    fb.put({1, 0}, 1);
    fb.put({2, 1}, 255);
    oa4::render::Rgba32Image img;
    oa4::render::to_rgba32(fb, palette, img);
    REQUIRE(img.size == Size{3, 2});
    REQUIRE(img.bytes.size() == 24);
    CHECK(img.pitch() == 12);
    const auto px = [&](int x, int y) {
        const auto* p = &img.bytes[static_cast<std::size_t>(y) * img.pitch() + static_cast<std::size_t>(x) * 4];
        return std::array<int, 4>{p[0], p[1], p[2], p[3]};
    };
    CHECK(px(0, 0) == std::array<int, 4>{0, 0, 0, 255});
    CHECK(px(1, 0) == std::array<int, 4>{10, 20, 30, 255});
    CHECK(px(2, 1) == std::array<int, 4>{255, 0, 128, 255});
    // Reuse shrinks the buffer.
    fb.resize({1, 1}, 1);
    oa4::render::to_rgba32(fb, palette, img);
    CHECK(img.bytes.size() == 4);
}

TEST_CASE("rect helpers", "[render][framebuffer]") {
    constexpr Rect r{10, 20, 3, 2};
    CHECK(r.contains(Point{10, 20}));
    CHECK(r.contains(Point{12, 21}));
    CHECK_FALSE(r.contains(Point{13, 21}));
    CHECK_FALSE(r.contains(Point{9, 20}));
    CHECK(Rect{0, 0, 0, 5}.empty());
}

TEST_CASE("palette regions: one palette inside a rectangle, the dimmed base outside", "[render][framebuffer]") {
    // Synthetic 6x4 canvas of index 1 everywhere; base palette red, region palette green.
    Framebuffer8 fb({6, 4}, 1);
    oa4::formats::Palette base;
    base.colors[1] = {200, 100, 51};
    oa4::formats::Palette inside;
    inside.colors[1] = {0, 255, 0};
    const oa4::formats::Palette dim = oa4::render::dimmed_palette(base, 50);
    CHECK(dim.colors[1] == oa4::formats::Rgb{100, 50, 25});
    CHECK(oa4::render::dimmed_palette(base, 100) == base);
    CHECK(oa4::render::dimmed_palette(base, 150) == base);
    CHECK(oa4::render::dimmed_palette(base, -3).colors[1] == oa4::formats::Rgb{0, 0, 0});

    const std::array<oa4::render::PaletteRegion, 2> regions{
        oa4::render::PaletteRegion{.rect = {2, 1, 3, 2}, .palette = &inside},
        oa4::render::PaletteRegion{.rect = {5, 3, 10, 10}, .palette = &inside}};  // clipped to the last pixel
    oa4::render::Rgba32Image img;
    oa4::render::to_rgba32(fb, dim, regions, img);
    REQUIRE(img.size == Size{6, 4});
    const auto px = [&](int x, int y) {
        const std::size_t i = (static_cast<std::size_t>(y) * 6 + static_cast<std::size_t>(x)) * 4;
        return std::array<std::uint8_t, 4>{img.bytes[i], img.bytes[i + 1], img.bytes[i + 2], img.bytes[i + 3]};
    };
    using Px = std::array<std::uint8_t, 4>;
    CHECK(px(0, 0) == Px{100, 50, 25, 255});
    CHECK(px(1, 1) == Px{100, 50, 25, 255});
    CHECK(px(2, 1) == Px{0, 255, 0, 255});
    CHECK(px(4, 2) == Px{0, 255, 0, 255});
    CHECK(px(5, 2) == Px{100, 50, 25, 255});
    CHECK(px(2, 3) == Px{100, 50, 25, 255});
    CHECK(px(5, 3) == Px{0, 255, 0, 255});

    // A region over the whole canvas (Classic Börse) gives exactly the single-palette conversion.
    const std::array<oa4::render::PaletteRegion, 1> all{
        oa4::render::PaletteRegion{.rect = {0, 0, 6, 4}, .palette = &inside}};
    oa4::render::Rgba32Image a;
    oa4::render::Rgba32Image b;
    oa4::render::to_rgba32(fb, dim, all, a);
    oa4::render::to_rgba32(fb, inside, b);
    CHECK(a.bytes == b.bytes);
    // No regions or a null palette: the base everywhere.
    const std::array<oa4::render::PaletteRegion, 1> none{oa4::render::PaletteRegion{.rect = {0, 0, 6, 4}}};
    oa4::render::to_rgba32(fb, base, none, a);
    oa4::render::to_rgba32(fb, base, b);
    CHECK(a.bytes == b.bytes);
}
