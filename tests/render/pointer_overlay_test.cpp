// The game pointer over the bars of the widescreen title (#150): when the overlay takes over and where it lies.
#include "oa4/render/pointer_overlay.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>

#include "oa4/render/scaling.hpp"

namespace {

using oa4::render::Point;
using oa4::render::Presentation;

// 640x480 canvas at scale 2 centred in a 1920x1080 window: bars of 320 px left and right, 60 px above and below.
Presentation widescreen() {
    return {.logical = {640, 480}, .dest = {320, 60, 1280, 960}, .scale = 2, .smooth = false};
}

}  // namespace

TEST_CASE("pointer overlay: takes over only where the canvas cursor cannot draw", "[render][pointer]") {
    const Presentation p = widescreen();
    CHECK_FALSE(oa4::render::pointer_leaves_canvas(p, {320, 240}));
    CHECK_FALSE(oa4::render::pointer_leaves_canvas(p, {1, 1}));
    CHECK_FALSE(oa4::render::pointer_leaves_canvas(p, {625, 465}));  // image ends at 640 / 480
    CHECK(oa4::render::pointer_leaves_canvas(p, {626, 240}));
    CHECK(oa4::render::pointer_leaves_canvas(p, {320, 466}));
    CHECK(oa4::render::pointer_leaves_canvas(p, {0, 240}));
    CHECK(oa4::render::pointer_leaves_canvas(p, {-100, 240}));  // over the left bar
    CHECK(oa4::render::pointer_leaves_canvas(p, {900, -20}));   // over the corner bars
}

TEST_CASE("pointer overlay: window position follows the unclamped canvas point", "[render][pointer]") {
    const Presentation p = widescreen();
    CHECK(oa4::render::pointer_window_pos(p, {10, 20}) == Point{320 + 18, 60 + 38});
    CHECK(oa4::render::pointer_window_pos(p, {-100, -10}) == Point{320 - 202, 60 - 22});  // in the bars
    Presentation fit = p;
    fit.smooth = true;
    CHECK(oa4::render::pointer_window_pos(fit, {10, 20}) == Point{});
}

TEST_CASE("pointer overlay: sprite is the cursor image scaled, masked pixels transparent", "[render][pointer]") {
    std::array<std::uint8_t, 256> mask{};
    std::array<std::uint8_t, 256> colour{};
    mask.fill(0xFF);
    mask[1 * 16 + 1] = 0;  // the first white pixel at image (1, 1)
    colour[1 * 16 + 1] = 7;
    oa4::formats::Palette palette;
    palette.colors[7] = {10, 20, 30};

    const oa4::render::Rgba32Image s = oa4::render::pointer_sprite(mask, colour, palette, 3);
    REQUIRE(s.size == oa4::render::Size{48, 48});
    const auto px = [&](int x, int y) {
        return s.bytes.data() + static_cast<std::size_t>(y) * s.pitch() + static_cast<std::size_t>(x) * 4;
    };
    CHECK(px(3, 3)[0] == 10);
    CHECK(px(5, 5)[2] == 30);
    CHECK(px(5, 5)[3] == 0xFF);  // the whole 3x3 block
    CHECK(px(2, 3)[3] == 0);
    CHECK(px(6, 6)[3] == 0);

    CHECK(oa4::render::pointer_sprite(mask, colour, palette, 0).size == oa4::render::Size{});
    CHECK(oa4::render::pointer_sprite(std::span<const std::uint8_t>(mask).first(10), colour, palette, 1).size ==
          oa4::render::Size{});
}
