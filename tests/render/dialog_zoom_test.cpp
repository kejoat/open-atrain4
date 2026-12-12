// The enlarged dialog of larger text (render/dialog_zoom.hpp, #286): where it goes, that it never leaves the canvas,
// and the pointer mapping back to the dialog's own pixels.
#include "oa4/render/dialog_zoom.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

namespace {

using oa4::render::Point;
using oa4::render::Rect;
using oa4::render::Size;

TEST_CASE("dialog zoom: centred on the dialog, inside the canvas", "[render][dialog_zoom][i286]") {
    const auto z = oa4::render::plan_dialog_zoom({960, 540}, {400, 200, 100, 50}, 2);
    REQUIRE(z);
    CHECK(z->dest == Rect{350, 175, 200, 100});
    CHECK(z->source == Rect{400, 200, 100, 50});
    // Near an edge the enlarged picture is moved in rather than cut off.
    const auto corner = oa4::render::plan_dialog_zoom({960, 540}, {900, 500, 60, 40}, 2);
    REQUIRE(corner);
    CHECK(corner->dest == Rect{840, 460, 120, 80});
    const auto top = oa4::render::plan_dialog_zoom({960, 540}, {0, 0, 60, 40}, 2);
    REQUIRE(top);
    CHECK(top->dest == Rect{0, 0, 120, 80});
}

TEST_CASE("dialog zoom: a dialog that does not fit enlarged stays as it is", "[render][dialog_zoom][i286]") {
    CHECK_FALSE(oa4::render::plan_dialog_zoom({640, 480}, {100, 100, 321, 100}, 2));  // 642 wide
    CHECK_FALSE(oa4::render::plan_dialog_zoom({640, 480}, {100, 100, 100, 241}, 2));  // 482 high
    CHECK(oa4::render::plan_dialog_zoom({640, 480}, {100, 100, 320, 240}, 2));        // exactly the canvas
    CHECK_FALSE(oa4::render::plan_dialog_zoom({960, 540}, {10, 10, 100, 50}, 1));     // no enlargement asked
    CHECK_FALSE(oa4::render::plan_dialog_zoom({960, 540}, {}, 2));                    // empty
    CHECK_FALSE(oa4::render::plan_dialog_zoom({960, 540}, {2000, 10, 50, 50}, 2));    // outside the canvas
}

TEST_CASE("dialog zoom: the pointer maps back to the dialog's pixels", "[render][dialog_zoom][i286]") {
    const auto z = oa4::render::plan_dialog_zoom({960, 540}, {400, 200, 100, 50}, 2);
    REQUIRE(z);
    // Every pixel of the enlarged picture belongs to one dialog pixel; the corners map to the corners.
    CHECK(oa4::render::dialog_zoom_to_source(*z, {350, 175}) == Point{400, 200});
    CHECK(oa4::render::dialog_zoom_to_source(*z, {351, 176}) == Point{400, 200});
    CHECK(oa4::render::dialog_zoom_to_source(*z, {352, 177}) == Point{401, 201});
    CHECK(oa4::render::dialog_zoom_to_source(*z, {549, 274}) == Point{499, 249});
    // Outside the enlarged picture the pixel is its own.
    CHECK(oa4::render::dialog_zoom_to_source(*z, {349, 175}) == Point{349, 175});
    CHECK(oa4::render::dialog_zoom_to_source(*z, {550, 275}) == Point{550, 275});
    for (std::int32_t y = z->dest.y; y < z->dest.y + z->dest.h; ++y) {
        for (std::int32_t x = z->dest.x; x < z->dest.x + z->dest.w; ++x) {
            CHECK(z->source.contains(oa4::render::dialog_zoom_to_source(*z, {x, y})));
        }
    }
}

TEST_CASE("dialog zoom: apply enlarges the rectangle and leaves the rest", "[render][dialog_zoom][i286]") {
    oa4::render::Rgba32Image img;
    img.size = {20, 10};
    img.bytes.assign(img.pitch() * 10, 0);
    const auto put = [&](std::int32_t x, std::int32_t y, std::uint8_t v) {
        img.bytes[static_cast<std::size_t>(y) * img.pitch() + static_cast<std::size_t>(x) * 4] = v;
    };
    const auto get = [&](std::int32_t x, std::int32_t y) {
        return img.bytes[static_cast<std::size_t>(y) * img.pitch() + static_cast<std::size_t>(x) * 4];
    };
    put(9, 4, 1);
    put(10, 4, 2);
    put(9, 5, 3);
    put(10, 5, 4);
    put(0, 0, 9);
    const auto z = oa4::render::plan_dialog_zoom(img.size, {9, 4, 2, 2}, 2);
    REQUIRE(z);
    REQUIRE(z->dest == Rect{8, 3, 4, 4});
    oa4::render::apply_dialog_zoom(img, *z);
    CHECK(get(8, 3) == 1);
    CHECK(get(9, 4) == 1);
    CHECK(get(10, 3) == 2);
    CHECK(get(11, 4) == 2);
    CHECK(get(8, 5) == 3);
    CHECK(get(11, 6) == 4);
    CHECK(get(0, 0) == 9);
    CHECK(get(12, 3) == 0);
}

TEST_CASE("dialog zoom: enlarging the indices with adjusted regions equals enlarging the converted frame",
          "[render][dialog_zoom][i461]") {
    using namespace oa4::render;
    Framebuffer8 fb({40, 30});
    for (std::size_t i = 0; i < fb.pixels().size(); ++i) {
        fb.pixels()[i] = static_cast<std::uint8_t>((i * 37 + i / 7) % 251);
    }
    oa4::formats::Palette base;
    oa4::formats::Palette a;
    oa4::formats::Palette b;
    for (std::size_t i = 0; i < 256; ++i) {
        base.colors[i] = {static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(255 - i), 7};
        a.colors[i] = {static_cast<std::uint8_t>(i / 2), 90, static_cast<std::uint8_t>(i)};
        b.colors[i] = {1, static_cast<std::uint8_t>(i * 3), static_cast<std::uint8_t>(i / 3)};
    }
    // Regions that overlap the dialog, lie inside it, outside it, and one that is cut by the canvas edge.
    const PaletteRegion regions[] = {{.rect = {2, 2, 20, 12}, .palette = &a},
                                     {.rect = {10, 8, 8, 6}, .palette = &b},
                                     {.rect = {30, 20, 30, 30}, .palette = &b},
                                     {.rect = {0, 0, 5, 5}, .palette = nullptr}};
    const auto zoom = plan_dialog_zoom(fb.size(), {8, 6, 12, 8}, 2);
    REQUIRE(zoom);
    Rgba32Image expected;
    to_rgba32(fb, base, regions, expected);
    apply_dialog_zoom(expected, *zoom);
    Framebuffer8 zoomed = fb;
    apply_dialog_zoom(zoomed, *zoom);
    const std::vector<PaletteRegion> adjusted = zoomed_regions(fb.size(), &base, regions, *zoom);
    Rgba32Image actual;
    to_rgba32(zoomed, base, adjusted, actual);
    CHECK(actual.bytes == expected.bytes);
}

}  // namespace
