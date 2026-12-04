#include "oa4/render/scaling.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using oa4::render::AspectMode;
using oa4::render::compute_presentation;
using oa4::render::Point;
using oa4::render::Presentation;
using oa4::render::Rect;
using oa4::render::ScalingSettings;
using oa4::render::Size;

TEST_CASE("auto zoom follows ADR 0007: max(1, floor(height / 540))", "[render][scaling]") {
    using oa4::render::auto_zoom;
    CHECK(auto_zoom(0) == 1);
    CHECK(auto_zoom(-5) == 1);
    CHECK(auto_zoom(480) == 1);
    CHECK(auto_zoom(768) == 1);
    CHECK(auto_zoom(1079) == 1);
    CHECK(auto_zoom(1080) == 2);
    CHECK(auto_zoom(1440) == 2);
    CHECK(auto_zoom(1620) == 3);
    CHECK(auto_zoom(2160) == 4);
    CHECK(auto_zoom(4320) == 8);
}

TEST_CASE("native mode: canvas = window / k, picture fills the window", "[render][scaling]") {
    const ScalingSettings s{};
    CHECK(compute_presentation({1920, 1080}, s) ==
          Presentation{.logical = {960, 540}, .dest = {0, 0, 1920, 1080}, .scale = 2, .smooth = false});
    CHECK(compute_presentation({2560, 1440}, s) ==
          Presentation{.logical = {1280, 720}, .dest = {0, 0, 2560, 1440}, .scale = 2, .smooth = false});
    CHECK(compute_presentation({3840, 2160}, s) ==
          Presentation{.logical = {960, 540}, .dest = {0, 0, 3840, 2160}, .scale = 4, .smooth = false});
    CHECK(compute_presentation({1366, 768}, s) ==
          Presentation{.logical = {1366, 768}, .dest = {0, 0, 1366, 768}, .scale = 1, .smooth = false});
    CHECK(compute_presentation({640, 480}, s) ==
          Presentation{.logical = {640, 480}, .dest = {0, 0, 640, 480}, .scale = 1, .smooth = false});
    // 4:3 monitor: equals the original layout at k = 2.
    CHECK(compute_presentation({1280, 960}, s).logical == Size{1280, 960});
    CHECK(compute_presentation({1600, 1200}, s) ==
          Presentation{.logical = {800, 600}, .dest = {0, 0, 1600, 1200}, .scale = 2, .smooth = false});
}

TEST_CASE("native mode: odd window sizes leave a centred border below k pixels", "[render][scaling]") {
    const ScalingSettings s{};
    CHECK(compute_presentation({1921, 1081}, s).dest == Rect{0, 0, 1920, 1080});
    const Presentation p = compute_presentation({1925, 1085}, s);
    CHECK(p.logical == Size{962, 542});
    CHECK(p.dest == Rect{0, 0, 1924, 1084});
    const Presentation q = compute_presentation({3843, 2163}, s);  // k = 4, 3 pixels left over
    CHECK(q.logical == Size{960, 540});
    CHECK(q.dest == Rect{1, 1, 3840, 2160});
}

TEST_CASE("native mode: zoom setting and minimum canvas", "[render][scaling]") {
    ScalingSettings s{};
    s.zoom = 1;
    CHECK(compute_presentation({1920, 1080}, s).logical == Size{1920, 1080});
    s.zoom = 3;  // 640x360 would be below 640x480: reduced to k = 2
    CHECK(compute_presentation({1920, 1080}, s).scale == 2);
    s.zoom = 4;
    CHECK(compute_presentation({3840, 2160}, s).scale == 4);
    s.zoom = 0;
    // Narrow window: the automatic k = 2 would give 500 columns, so k drops to 1.
    const Presentation narrow = compute_presentation({1000, 1080}, s);
    CHECK(narrow.scale == 1);
    CHECK(narrow.logical == Size{1000, 1080});
    // Smaller than 640x480: the canvas keeps the minimum, the picture is centred and cut off.
    CHECK(compute_presentation({600, 400}, s) ==
          Presentation{.logical = {640, 480}, .dest = {-20, -40, 640, 480}, .scale = 1, .smooth = false});
    CHECK(compute_presentation({601, 401}, s).dest == Rect{-20, -40, 640, 480});
}

TEST_CASE("ratio mode: chosen aspect ratio with bars", "[render][scaling]") {
    ScalingSettings s{.mode = AspectMode::ratio};
    CHECK(compute_presentation({1920, 1080}, s) ==
          Presentation{.logical = {720, 540}, .dest = {240, 0, 1440, 1080}, .scale = 2, .smooth = false});
    s.ratio_w = 16;
    s.ratio_h = 10;
    CHECK(compute_presentation({1920, 1080}, s) ==
          Presentation{.logical = {864, 540}, .dest = {96, 0, 1728, 1080}, .scale = 2, .smooth = false});
    // Portrait screen: full width instead of full height; k drops until 640x480 fits.
    s.ratio_w = 4;
    s.ratio_h = 3;
    CHECK(compute_presentation({1080, 1920}, s) ==
          Presentation{.logical = {1080, 810}, .dest = {0, 555, 1080, 810}, .scale = 1, .smooth = false});
    // Invalid ratio falls back to native.
    s.ratio_w = 0;
    CHECK(compute_presentation({1920, 1080}, s).logical == Size{960, 540});
}

TEST_CASE("fixed mode: Classic 640x480 at the largest whole factor, centred", "[render][scaling]") {
    ScalingSettings s{.mode = AspectMode::fixed};
    CHECK(compute_presentation({1920, 1080}, s) ==
          Presentation{.logical = {640, 480}, .dest = {320, 60, 1280, 960}, .scale = 2, .smooth = false});
    CHECK(compute_presentation({3840, 2160}, s) ==
          Presentation{.logical = {640, 480}, .dest = {640, 120, 2560, 1920}, .scale = 4, .smooth = false});
    CHECK(compute_presentation({640, 480}, s).dest == Rect{0, 0, 640, 480});
    CHECK(compute_presentation({600, 400}, s).dest == Rect{-20, -40, 640, 480});
    s.zoom = 1;
    CHECK(compute_presentation({1920, 1080}, s).dest == Rect{640, 300, 640, 480});
    s.zoom = 5;  // more than fits: capped
    CHECK(compute_presentation({1920, 1080}, s).scale == 2);
    s.zoom = 0;
    s.fixed_size = {0, 10};  // invalid: Classic
    CHECK(compute_presentation({1920, 1080}, s).logical == Size{640, 480});
}

TEST_CASE("fit mode: aspect-preserving stretch with smooth filtering", "[render][scaling]") {
    const ScalingSettings s{.mode = AspectMode::fit};
    CHECK(compute_presentation({1920, 1080}, s) ==
          Presentation{.logical = {640, 480}, .dest = {240, 0, 1440, 1080}, .scale = 0, .smooth = true});
    CHECK(compute_presentation({1000, 1000}, s).dest == Rect{0, 125, 1000, 750});
    CHECK(compute_presentation({1280, 960}, s).dest == Rect{0, 0, 1280, 960});
}

TEST_CASE("empty window: no destination, sensible canvas", "[render][scaling]") {
    CHECK(compute_presentation({0, 0}, {}).dest.empty());
    CHECK(compute_presentation({0, 0}, {}).logical == Size{640, 480});
    CHECK(compute_presentation({-1, 600}, {.mode = AspectMode::fixed}).dest.empty());
}

TEST_CASE("window to canvas mapping", "[render][scaling]") {
    using oa4::render::window_to_logical;
    SECTION("native k = 2") {
        const Presentation p = compute_presentation({1920, 1080}, {});
        CHECK(window_to_logical(p, {0, 0}) == Point{0, 0});
        CHECK(window_to_logical(p, {1, 1}) == Point{0, 0});
        CHECK(window_to_logical(p, {2, 3}) == Point{1, 1});
        CHECK(window_to_logical(p, {1919, 1079}) == Point{959, 539});
    }
    SECTION("fixed with bars: outside maps outside, floor for negatives") {
        const Presentation p = compute_presentation({1920, 1080}, {.mode = AspectMode::fixed});
        CHECK(window_to_logical(p, {319, 59}) == Point{-1, -1});
        CHECK(window_to_logical(p, {318, 58}) == Point{-1, -1});
        CHECK(window_to_logical(p, {317, 57}) == Point{-2, -2});
        CHECK(window_to_logical(p, {320, 60}) == Point{0, 0});
        CHECK(window_to_logical(p, {1599, 1019}) == Point{639, 479});
        CHECK(window_to_logical(p, {1600, 1020}) == Point{640, 480});
    }
    SECTION("fit") {
        const Presentation p = compute_presentation({1920, 1080}, {.mode = AspectMode::fit});
        CHECK(window_to_logical(p, {240, 0}) == Point{0, 0});
        CHECK(window_to_logical(p, {240 + 1439, 1079}) == Point{639, 479});
        CHECK(window_to_logical(p, {239, 0}).x == -1);
    }
    SECTION("cropped canvas (window smaller than 640x480)") {
        const Presentation p = compute_presentation({600, 400}, {});
        CHECK(window_to_logical(p, {0, 0}) == Point{20, 40});
        CHECK(window_to_logical(p, {599, 399}) == Point{619, 439});
    }
    SECTION("empty destination") {
        CHECK(window_to_logical(Presentation{}, {5, 5}) == Point{0, 0});
    }
}

TEST_CASE("every window pixel of a block maps back to its canvas pixel", "[render][scaling]") {
    using oa4::render::logical_to_window;
    using oa4::render::window_to_logical;
    const Size output = GENERATE(Size{1920, 1080}, Size{3843, 2163}, Size{1280, 1024}, Size{2560, 1440});
    const AspectMode mode = GENERATE(AspectMode::native, AspectMode::ratio, AspectMode::fixed);
    const Presentation p = compute_presentation(output, {.mode = mode});
    REQUIRE(p.scale >= 1);
    for (const std::int32_t lx : {0, 1, p.logical.w / 2, p.logical.w - 1}) {
        for (const std::int32_t ly : {0, 1, p.logical.h / 3, p.logical.h - 1}) {
            const Point top_left = logical_to_window(p, {lx, ly});
            CHECK(top_left == Point{p.dest.x + lx * p.scale, p.dest.y + ly * p.scale});
            for (std::int32_t d = 0; d < p.scale; ++d) {
                CHECK(window_to_logical(p, {top_left.x + d, top_left.y + d}) == Point{lx, ly});
            }
        }
    }
}

TEST_CASE("clamp to canvas", "[render][scaling]") {
    using oa4::render::clamp_to_logical;
    const Presentation p = compute_presentation({1920, 1080}, {});
    CHECK(clamp_to_logical(p, {-5, -1}) == Point{0, 0});
    CHECK(clamp_to_logical(p, {960, 540}) == Point{959, 539});
    CHECK(clamp_to_logical(p, {100, 200}) == Point{100, 200});
}

TEST_CASE("aspect mode names", "[render][scaling]") {
    CHECK(oa4::render::to_string(AspectMode::native) == "native");
    CHECK(oa4::render::to_string(AspectMode::fit) == "fit");
}
