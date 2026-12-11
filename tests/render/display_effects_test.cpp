#include "oa4/render/display_effects.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>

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
