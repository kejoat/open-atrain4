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
