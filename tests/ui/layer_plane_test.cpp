// Layer tags for HD art (D6 (b), ui/layer_plane.hpp): which picture drew which canvas pixel, kept through the
// background stack; synthetic pictures only.
#include "oa4/ui/layer_plane.hpp"

#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "oa4/render/framebuffer.hpp"
#include "oa4/ui/canvas.hpp"
#include "oa4/ui/map_layout.hpp"
#include "oa4/ui/window_stack.hpp"

namespace {

using namespace oa4;

formats::IndexedImage gradient_picture(std::uint32_t w, std::uint32_t h) {
    formats::IndexedImage img{w, h, std::vector<std::uint8_t>(static_cast<std::size_t>(w) * h)};
    for (std::size_t i = 0; i < img.pixels.size(); ++i) {
        img.pixels[i] = static_cast<std::uint8_t>(1 + i % 200);
    }
    return img;
}

}  // namespace

TEST_CASE("layer plane: pictures tag their pixels, primitives clear them", "[ui][hd]") {
    render::Framebuffer8 fb({64, 48});
    ui::LayerPlane plane;
    plane.reset(fb.size());
    ui::Canvas canvas(fb);
    canvas.set_layers(&plane);
    const formats::IndexedImage pic = gradient_picture(16, 8);

    canvas.picture(pic, 10, 5);
    const std::uint16_t tag = plane.tag_at({10, 5});
    CHECK(tag >= 2);
    CHECK(plane.tag_at({25, 12}) == tag);
    CHECK(plane.tag_at({26, 12}) == ui::kNoTag);
    REQUIRE(plane.placement(tag) != nullptr);
    CHECK(plane.placement(tag)->image == &pic);
    CHECK(plane.source_pixel(tag, {13, 7}) == render::Point{3, 2});
    // The same picture at the same place keeps its tag.
    canvas.picture(pic, 10, 5);
    CHECK(plane.tag_at({10, 5}) == tag);
    CHECK(plane.placement_count() == 1);

    // A box over part of it: those pixels are plain canvas again; the dirty rectangle covers both draws.
    static_cast<void>(plane.take_dirty());
    canvas.box(12, 6, 14, 7, 3);
    CHECK(plane.tag_at({12, 6}) == ui::kNoTag);
    CHECK(plane.tag_at({15, 6}) == tag);
    CHECK(plane.take_dirty() == render::Rect{12, 6, 3, 2});

    // Keyed pictures tag only the pixels they draw.
    formats::IndexedImage keyed{4, 1, {0, 7, 0, 7}};
    canvas.picture_keyed(keyed, 40, 40);
    CHECK(plane.tag_at({40, 40}) == ui::kNoTag);
    CHECK(plane.tag_at({41, 40}) >= 2);
    CHECK(canvas.tag() == ui::kNoTag);  // restored after the picture

    // Without a plane nothing is tagged and the pixels are the same.
    render::Framebuffer8 plain({64, 48});
    ui::Canvas c2(plain);
    c2.picture(pic, 10, 5);
    c2.box(12, 6, 14, 7, 3);
    c2.picture_keyed(keyed, 40, 40);
    CHECK(std::vector<std::uint8_t>(plain.pixels().begin(), plain.pixels().end()) ==
          std::vector<std::uint8_t>(fb.pixels().begin(), fb.pixels().end()));
}

TEST_CASE("layer plane: lengthened pictures map canvas pixels to picture pixels", "[ui][hd]") {
    render::Framebuffer8 fb({100, 20});
    ui::LayerPlane plane;
    plane.reset(fb.size());
    ui::Canvas canvas(fb);
    canvas.set_layers(&plane);
    const formats::IndexedImage pic = gradient_picture(10, 4);
    const ui::Extension ext{.at = {5, 2}, .extra = {20, 0}, .split = {8, 0}, .source = {7, 0}};
    ui::draw_picture_extended(canvas, pic, ext);
    const std::uint16_t tag = plane.tag_at({5, 2});
    REQUIRE(tag >= 2);
    for (std::int32_t x = 5; x < 5 + 30; ++x) {
        const auto s = plane.source_pixel(tag, {x, 3});
        REQUIRE(s);
        CHECK(fb.at({x, 3}) == pic.pixels[static_cast<std::size_t>(s->y) * pic.width + static_cast<std::size_t>(s->x)]);
    }
    CHECK(plane.source_pixel(tag, {5 + 30, 3}) == std::nullopt);
    CHECK(canvas.tag() == ui::kNoTag);
}

TEST_CASE("layer plane: the background stack restores the tags with the pixels", "[ui][hd]") {
    render::Framebuffer8 fb({64, 48});
    ui::LayerPlane plane;
    plane.reset(fb.size());
    ui::Canvas canvas(fb);
    canvas.set_layers(&plane);
    plane.fill({0, 0, 64, 48}, ui::kMapTag);  // the map view claimed the screen
    ui::BackgroundStack stack;
    REQUIRE(stack.save(canvas, 7, 8, 8, 20, 10));
    canvas.box(8, 8, 27, 17, 5);  // a window over the map
    CHECK(plane.tag_at({10, 10}) == ui::kNoTag);
    REQUIRE(stack.restore(canvas, 7, 8, 8));
    CHECK(plane.tag_at({10, 10}) == ui::kMapTag);
    CHECK(plane.tag_at({27, 17}) == ui::kMapTag);
}

TEST_CASE("layer plane: placements run out and start over", "[ui][hd]") {
    render::Framebuffer8 fb({8, 8});
    ui::LayerPlane plane;
    plane.reset(fb.size());
    formats::IndexedImage pic{1, 1, {9}};
    std::uint16_t last = 0;
    for (std::size_t i = 0; i <= ui::LayerPlane::kMaxPlacements; ++i) {
        last = plane.tag_for({.image = &pic, .at = {static_cast<std::int32_t>(i), 0}});
    }
    CHECK(plane.placement_count() == 1);
    CHECK(last == 2);
}
