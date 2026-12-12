#include "oa4/render/display_effects.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>

#include "oa4/render/focus_view.hpp"
#include "oa4/render/pointer_overlay.hpp"
#include "oa4/render/scaling.hpp"

using Catch::Approx;
using namespace oa4::render;

TEST_CASE("the default effect is off and off needs no pass", "[render][effects]") {
    const DisplayEffect none;
    CHECK_FALSE(none.enabled());
    CHECK(effect_passes(none) == EffectPasses{});
    std::string error;
    const auto off = resolve_effect(EffectSpec{}, &error);
    REQUIRE(off.has_value());
    CHECK_FALSE(off->enabled());
    CHECK_FALSE(EffectSpec{}.requests_effect());
}

TEST_CASE("presets resolve and the master strength scales them", "[render][effects]") {
    std::string error;
    EffectSpec spec;
    spec.preset = "crt";
    const auto full = resolve_effect(spec, &error);
    REQUIRE(full.has_value());
    CHECK(full->scanlines == Approx(0.5F));
    CHECK(full->mask == Approx(0.5F));
    CHECK_FALSE(full->cheap);
    CHECK(effect_passes(*full) == EffectPasses{.scan = true, .mask = true});

    spec.strength = 50;
    const auto half = resolve_effect(spec, &error);
    REQUIRE(half.has_value());
    CHECK(half->scanlines == Approx(0.25F));

    spec.strength = 0;
    CHECK_FALSE(resolve_effect(spec, &error)->enabled());

    for (const std::string_view name : preset_names()) {
        spec = {};
        spec.preset = std::string{name};
        CHECK(resolve_effect(spec, &error).has_value());
    }
}

TEST_CASE("cheap presets have one pass and no mask", "[render][effects]") {
    std::string error;
    EffectSpec spec;
    spec.preset = "crt-cheap";
    const auto cheap = resolve_effect(spec, &error);
    REQUIRE(cheap.has_value());
    CHECK(cheap->cheap);
    CHECK(effect_passes(*cheap) == EffectPasses{.scan = true, .mask = false});
    // an explicit mask asks for the second pass
    spec.mask = 40;
    const auto asked = resolve_effect(spec, &error);
    CHECK_FALSE(asked->cheap);
    CHECK(effect_passes(*asked).mask);
}

TEST_CASE("a single override switches a part on over the off preset", "[render][effects]") {
    std::string error;
    EffectSpec spec;
    spec.scanlines = 60;
    CHECK(spec.requests_effect());
    const auto e = resolve_effect(spec, &error);
    REQUIRE(e.has_value());
    CHECK(e->scanlines == Approx(0.6F));
    CHECK(e->mask == 0.0F);
    CHECK(effect_passes(*e) == EffectPasses{.scan = true, .mask = false});
}

TEST_CASE("bad effect values give a one-line reason", "[render][effects]") {
    std::string error;
    EffectSpec spec;
    spec.preset = "neon";
    CHECK_FALSE(resolve_effect(spec, &error).has_value());
    CHECK(error.find("neon") != std::string::npos);
    CHECK(error.find("crt-curved") != std::string::npos);
    spec = {};
    spec.strength = 101;
    CHECK_FALSE(resolve_effect(spec, &error).has_value());
    spec = {};
    spec.mask = -1;
    CHECK_FALSE(resolve_effect(spec, &error).has_value());
    spec = {};
    spec.budget_ms = 5000;
    CHECK_FALSE(resolve_effect(spec, &error).has_value());
}

TEST_CASE("density rules keep scanlines visible from 2x up", "[render][effects]") {
    DisplayEffect e;
    e.scanlines = 0.5F;
    e.mask = 0.5F;
    e.vignette = 0.2F;
    // 3x and more: everything stays, smooth beam
    const DisplayEffect full = effect_for_density(e, 3.0F);
    CHECK(full.scanlines == Approx(0.5F));
    CHECK(full.mask == Approx(0.5F));
    CHECK(full.scan_profile == ScanProfile::smooth);
    // 2x: the classic one dark row per source row, full strength, no mask
    const DisplayEffect two = effect_for_density(e, 2.0F);
    CHECK(two.scan_profile == ScanProfile::row);
    CHECK(two.scanlines == Approx(0.5F));
    CHECK(two.mask == 0.0F);
    // 2.25x (1080p): filtered smooth profile at full strength
    const DisplayEffect hd = effect_for_density(e, 2.25F);
    CHECK(hd.scan_profile == ScanProfile::smooth);
    CHECK(hd.scanlines == Approx(0.5F));
    CHECK(hd.mask == 0.0F);
    // below 2x the scanlines go, vignette stays
    const DisplayEffect low = effect_for_density(e, 1.0F);
    CHECK(low.scanlines == 0.0F);
    CHECK(low.vignette == Approx(0.2F));
    CHECK(scanlines_too_dense(1.5F));
    CHECK_FALSE(scanlines_too_dense(2.0F));
}

TEST_CASE("the barrel warp and its inverse agree", "[render][effects]") {
    for (const float amount : {0.0F, 0.3F, 1.0F}) {
        for (float y = -1.0F; y <= 1.0F; y += 0.25F) {
            for (float x = -1.0F; x <= 1.0F; x += 0.25F) {
                const Vec2 back = warp_inverse(warp_forward({x, y}, amount), amount);
                CHECK(back.x == Approx(x).margin(1e-4));
                CHECK(back.y == Approx(y).margin(1e-4));
            }
        }
    }
    CHECK(warp_forward({0.0F, 0.0F}, 1.0F).x == 0.0F);
    // the middle of an edge stays on the edge, the corner leaves the picture (it is drawn black)
    CHECK(warp_forward({1.0F, 0.0F}, 1.0F).x == Approx(1.0F));
    CHECK(warp_forward({1.0F, 1.0F}, 1.0F).x > 1.0F);
}

TEST_CASE("mouse mapping follows the curvature within one source pixel", "[render][effects][scaling]") {
    Presentation p{.logical = {640, 480}, .dest = {0, 0, 1920, 1440}, .scale = 3, .smooth = false, .curvature = 0.5F};
    for (const Point logical : {Point{0, 0}, Point{100, 80}, Point{320, 240}, Point{600, 20}, Point{639, 479}}) {
        const Point w = logical_to_window(p, logical);
        const Point back = window_to_logical(p, {w.x + 1, w.y + 1});
        CHECK(std::abs(back.x - logical.x) <= 1);
        CHECK(std::abs(back.y - logical.y) <= 1);
    }
    // curvature 0 keeps the exact integer mapping
    Presentation flat{.logical = {640, 480}, .dest = {10, 20, 1920, 1440}, .scale = 3};
    CHECK(window_to_logical(flat, {10 + 3 * 7 + 2, 20 + 3 * 9}) == Point{7, 9});
}

TEST_CASE("the watchdog escalates from cheap to off and ignores pauses", "[render][effects][watchdog]") {
    EffectWatchdog dog(40.0F, 10, 5);
    dog.reset(false);
    // warm-up and healthy frames
    for (int i = 0; i < 35; ++i) {
        CHECK(dog.feed(16.7F) == EffectWatchdog::Action::none);
    }
    // a pause (minimised) is not counted
    CHECK(dog.feed(900.0F) == EffectWatchdog::Action::none);
    auto action = EffectWatchdog::Action::none;
    for (int i = 0; i < 10; ++i) {
        action = dog.feed(55.0F);
    }
    CHECK(action == EffectWatchdog::Action::go_cheap);
    CHECK(dog.last_mean_ms() == Approx(55.0F));
    dog.reset(true);
    for (int i = 0; i < 5; ++i) {
        CHECK(dog.feed(55.0F) == EffectWatchdog::Action::none);  // warm-up again
    }
    for (int i = 0; i < 9; ++i) {
        CHECK(dog.feed(55.0F) == EffectWatchdog::Action::none);
    }
    CHECK(dog.feed(55.0F) == EffectWatchdog::Action::switch_off);
}

TEST_CASE("a budget of zero turns the watchdog off", "[render][effects][watchdog]") {
    EffectWatchdog dog(0.0F, 5, 0);
    for (int i = 0; i < 50; ++i) {
        CHECK(dog.feed(500.0F * 0.1F) == EffectWatchdog::Action::none);
    }
}

TEST_CASE("any single effect part activates the chain, curvature alone too", "[render][effects][i445]") {
    std::string error;
    for (int part = 0; part < 4; ++part) {
        EffectSpec spec;
        (part == 0 ? spec.scanlines : part == 1 ? spec.mask : part == 2 ? spec.curvature : spec.vignette) = 40;
        CHECK(spec.requests_effect());
        const auto e = resolve_effect(spec, &error);
        REQUIRE(e.has_value());
        CHECK(e->enabled());
        const EffectPasses passes = effect_passes(*e);
        CHECK(passes.scan);
        CHECK(passes.mask == (part == 1));
        // a window at density 1 still keeps curvature and vignette
        CHECK(effect_for_density(*e, 1.0F).enabled() == (part >= 2));
    }
    EffectSpec spec;
    spec.curvature = 60;
    const auto e = resolve_effect(spec, &error);
    REQUIRE(e.has_value());
    // the mouse warp is seeded from the request while nothing is drawn yet
    CHECK(mouse_curvature(*e, true, false) == Approx(0.6F));
    CHECK(mouse_curvature(*e, false, false) == 0.0F);
    CHECK(mouse_curvature(*e, true, true) == 0.0F);
    CHECK(mouse_curvature(DisplayEffect{}, true, false) == 0.0F);
}

// #442: every view that goes through the presenter maps the mouse through the curve it is drawn with. The views differ
// only in the Presentation they build; what is checked here is that a click on the window position where a canvas pixel
// is *shown* returns exactly that pixel, and that the mapping really differs from the straight one.
namespace {

void check_round_trip(const Presentation& p, std::initializer_list<Point> canvas_points) {
    for (const Point logical : canvas_points) {
        const Point w = logical_to_window(p, logical);
        // the window pixel after the shown corner still lies in the pixel (or its neighbour at a rounding edge)
        const Point back = window_to_logical(p, {w.x + 1, w.y + 1});
        CHECK(std::abs(back.x - logical.x) <= 1);
        CHECK(std::abs(back.y - logical.y) <= 1);
    }
}

}  // namespace

TEST_CASE("input mapping through the curve: focus view", "[render][effects][focus][i442]") {
    const FocusView view{.area = {640, 300, 640, 480}, .display = {640, 480}};
    const FocusPresentation flat = focus_presentation({1920, 1080}, view);
    const FocusPresentation bent = focus_presentation({1920, 1080}, view, 0.8F);
    CHECK(flat.image.curvature == 0.0F);
    CHECK(bent.image.curvature == Approx(0.8F));
    CHECK(bent.mouse.curvature == Approx(0.8F));  // the picture and the mouse use one curve
    CHECK(bent.image.dest == flat.image.dest);
    // the window centre is the area centre either way
    const Point centre{960, 540};
    CHECK(focus_to_canvas(bent, view, centre) == focus_to_canvas(flat, view, centre));
    // near the corner the curve shows a different canvas pixel than the straight mapping
    const Point near_corner{bent.mouse.dest.x + 20, bent.mouse.dest.y + 20};
    CHECK_FALSE(focus_to_canvas(bent, view, near_corner) == focus_to_canvas(flat, view, near_corner));
    // and every result stays inside the area (the bars map to the nearest edge pixel)
    for (const Point w : {Point{0, 0}, Point{1919, 1079}, Point{240, 0}, Point{960, 1079}}) {
        const Point c = focus_to_canvas(bent, view, w);
        CHECK(c.x >= view.area.x);
        CHECK(c.x < view.area.x + view.area.w);
        CHECK(c.y >= view.area.y);
        CHECK(c.y < view.area.y + view.area.h);
    }
    check_round_trip(bent.mouse, {{0, 0}, {10, 400}, {320, 240}, {630, 20}, {639, 479}});
}

TEST_CASE("input mapping through the curve: editor and viewer presentations", "[render][effects][i442]") {
    // editor: native canvas of the whole window
    ScalingSettings native;
    native.mode = AspectMode::native;
    for (const Size window : {Size{1920, 1080}, Size{2560, 1080}, Size{1280, 720}}) {
        Presentation editor = compute_presentation(window, native);
        editor.curvature = 0.6F;
        const Size c = editor.logical;
        check_round_trip(editor, {{0, 0}, {c.w / 2, c.h / 2}, {c.w - 1, c.h - 1}, {c.w / 5, c.h * 4 / 5}});
        // the window centre maps to the canvas centre; an off-centre point differs from the straight mapping
        Presentation straight = editor;
        straight.curvature = 0.0F;
        const Point centre{window.w / 2, window.h / 2};
        CHECK(std::abs(window_to_logical(editor, centre).x - window_to_logical(straight, centre).x) <= 1);
        const Point off{window.w / 10, window.h / 10};
        CHECK_FALSE(window_to_logical(editor, off) == window_to_logical(straight, off));
    }
    // viewer browser: a 640x480 canvas at k=2 right of a panel
    const Presentation viewer{
        .logical = {640, 480}, .dest = {420, 20, 1280, 960}, .scale = 2, .smooth = false, .curvature = 0.5F};
    check_round_trip(viewer, {{0, 0}, {320, 240}, {639, 479}, {50, 400}});
    // the cursor sprite of the Modern title follows the curve too
    CHECK(pointer_window_pos(viewer, {100, 100}) ==
          logical_to_window(viewer, {100 - kPointerHotspot, 100 - kPointerHotspot}));
}

TEST_CASE("drag delta follows the curve (#450)", "[render][effects][i450]") {
    Presentation p{.logical = {640, 480}, .dest = {0, 0, 1280, 960}, .scale = 2, .smooth = false};
    // off: the plain scaled delta
    CHECK(drag_delta_logical(p, {100, 100}, {140, 120}) == Point{20, 10});
    p.curvature = 0.6F;
    // a drag across the curved edge moves more canvas pixels than the plain scaled delta
    const Point edge = drag_delta_logical(p, {20, 100}, {220, 100});
    CHECK(edge.x != 100);
    CHECK(edge.y != 0);  // a horizontal drag also moves vertically on the curve
    // exact: the difference of the mapped positions, and the per-frame steps add up to the whole drag
    const Point a = window_to_logical(p, {20, 100});
    const Point b = window_to_logical(p, {220, 100});
    CHECK(edge == Point{b.x - a.x, b.y - a.y});
    Point sum{};
    for (int x = 20; x < 220; x += 4) {
        const Point d = drag_delta_logical(p, {x, 100}, {x + 4, 100});
        sum = {sum.x + d.x, sum.y + d.y};
    }
    CHECK(sum == edge);
}
