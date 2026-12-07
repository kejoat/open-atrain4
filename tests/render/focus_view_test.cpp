// The focus view (render/focus_view.hpp): a 640x480 part of a wider canvas shown alone at the window height (#131,
// #110, #95), with sharp scaling and the mouse mapping back to canvas pixels.
#include "oa4/render/focus_view.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>

namespace {

using oa4::render::FocusView;
using oa4::render::Point;
using oa4::render::Rect;
using oa4::render::Size;

// An RGBA image whose pixel (x, y) is (x, y, 7, 255).
oa4::render::Rgba32Image coordinates(Size size) {
    oa4::render::Rgba32Image img;
    img.size = size;
    img.bytes.resize(img.pitch() * static_cast<std::size_t>(size.h));
    for (std::int32_t y = 0; y < size.h; ++y) {
        for (std::int32_t x = 0; x < size.w; ++x) {
            const std::size_t at = static_cast<std::size_t>(y) * img.pitch() + static_cast<std::size_t>(x) * 4;
            img.bytes[at] = static_cast<std::uint8_t>(x);
            img.bytes[at + 1] = static_cast<std::uint8_t>(y);
            img.bytes[at + 2] = 7;
            img.bytes[at + 3] = 0xFF;
        }
    }
    return img;
}

std::array<int, 2> xy(const oa4::render::Rgba32Image& img, std::int32_t x, std::int32_t y) {
    const std::size_t at = static_cast<std::size_t>(y) * img.pitch() + static_cast<std::size_t>(x) * 4;
    return {img.bytes[at], img.bytes[at + 1]};
}

}  // namespace

TEST_CASE("focus view: the 640x480 area at the full window height, centred, sharp", "[render][focus]") {
    const FocusView view{.area = {640, 300, 640, 480}, .display = {640, 480}};
    // 1080p: 1440 x 1080 with 240-pixel bars; whole-number part x2 (1280 x 960), stretched the rest of the way.
    auto p = oa4::render::focus_presentation({1920, 1080}, view);
    CHECK(p.image.dest == Rect{240, 0, 1440, 1080});
    CHECK(p.prescale == 2);
    CHECK(p.image.logical == Size{1280, 960});
    CHECK(p.image.smooth);
    CHECK(p.mouse.logical == Size{640, 480});
    CHECK(p.mouse.dest == p.image.dest);
    // 1440p: exactly x3, no filtering.
    p = oa4::render::focus_presentation({2560, 1440}, view);
    CHECK(p.image.dest == Rect{320, 0, 1920, 1440});
    CHECK(p.prescale == 3);
    CHECK_FALSE(p.image.smooth);
    CHECK(p.image.scale == 1);
    // Narrower than 4:3: full width, bars above and below; smaller than the area: shrunk (x1, filtered).
    p = oa4::render::focus_presentation({600, 800}, view);
    CHECK(p.image.dest == Rect{0, 175, 600, 450});
    CHECK(p.prescale == 1);
    CHECK(p.image.smooth);
    // A 640x400 video shown at 4:3 (mode 13h): x2 in both axes, then rows stretched by 1.2.
    const FocusView video{.area = {0, 40, 640, 400}, .display = {640, 480}};
    p = oa4::render::focus_presentation({1920, 1080}, video);
    CHECK(p.image.dest == Rect{240, 0, 1440, 1080});
    CHECK(p.prescale == 2);
    CHECK(p.image.logical == Size{1280, 800});
    // Nothing to show.
    CHECK(oa4::render::focus_presentation({0, 0}, view).image.dest.empty());
    CHECK(oa4::render::focus_presentation({800, 600}, FocusView{}).image.dest.empty());
}

TEST_CASE("focus view: window pixels map back to the canvas inside the area, bars clamp", "[render][focus]") {
    const FocusView view{.area = {640, 300, 640, 480}, .display = {640, 480}};
    const auto p = oa4::render::focus_presentation({1920, 1080}, view);
    CHECK(oa4::render::focus_to_canvas(p, view, {240, 0}) == Point{640, 300});
    CHECK(oa4::render::focus_to_canvas(p, view, {1679, 1079}) == Point{1279, 779});
    CHECK(oa4::render::focus_to_canvas(p, view, {960, 540}) == Point{960, 540});  // the middle stays the middle
    CHECK(oa4::render::focus_to_canvas(p, view, {0, 500}) == Point{640, 522});    // left bar: the area's left edge
    CHECK(oa4::render::focus_to_canvas(p, view, {1919, 0}) == Point{1279, 300});
    // 2.25 window pixels per canvas pixel: the first canvas pixel covers window pixels 240..242.
    CHECK(oa4::render::focus_to_canvas(p, view, {242, 2}) == Point{640, 300});
    CHECK(oa4::render::focus_to_canvas(p, view, {243, 3}) == Point{641, 301});
}

TEST_CASE("focus view: crop_scaled enlarges the area by whole numbers, from a plain or an enlarged canvas",
          "[render][focus]") {
    const oa4::render::Rgba32Image canvas = coordinates({6, 5});
    oa4::render::Rgba32Image out;
    oa4::render::crop_scaled(canvas, 1, {2, 1, 3, 2}, 2, out);
    REQUIRE(out.size == Size{6, 4});
    CHECK(xy(out, 0, 0) == std::array<int, 2>{2, 1});
    CHECK(xy(out, 1, 1) == std::array<int, 2>{2, 1});
    CHECK(xy(out, 2, 0) == std::array<int, 2>{3, 1});
    CHECK(xy(out, 5, 3) == std::array<int, 2>{4, 2});
    CHECK(out.bytes[3] == 0xFF);
    // From the canvas enlarged x2 (the HD window picture): the same area x2 is a plain copy, x1 takes every second.
    const oa4::render::Rgba32Image big = coordinates({12, 10});
    oa4::render::crop_scaled(big, 2, {2, 1, 3, 2}, 2, out);
    REQUIRE(out.size == Size{6, 4});
    CHECK(xy(out, 0, 0) == std::array<int, 2>{4, 2});
    CHECK(xy(out, 1, 1) == std::array<int, 2>{5, 3});
    CHECK(xy(out, 5, 3) == std::array<int, 2>{9, 5});
    oa4::render::crop_scaled(big, 2, {2, 1, 3, 2}, 1, out);
    REQUIRE(out.size == Size{3, 2});
    CHECK(xy(out, 2, 1) == std::array<int, 2>{8, 4});
    // An area reaching outside the source: black there.
    oa4::render::crop_scaled(canvas, 1, {4, 3, 3, 3}, 1, out);
    REQUIRE(out.size == Size{3, 3});
    CHECK(xy(out, 1, 1) == std::array<int, 2>{5, 4});
    CHECK(xy(out, 2, 2) == std::array<int, 2>{0, 0});
    CHECK(out.bytes[(2 * 3 + 2) * 4 + 3] == 0xFF);
}
