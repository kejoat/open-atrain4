// UI scale of the editor panels (ui_scale.hpp): automatic value from the display content scale, clamping, the
// Ctrl+Plus/Minus steps, the command-line form, and the stored setting.
#include "oa4/editor_ui/ui_scale.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>

using namespace oa4::editor_ui;
using Catch::Approx;

TEST_CASE("auto scale follows the display content scale", "[editor_ui][ui_scale]") {
    CHECK(auto_ui_scale_percent(1.0F) == 100);
    CHECK(auto_ui_scale_percent(1.25F) == 125);
    CHECK(auto_ui_scale_percent(1.5F) == 150);
    CHECK(auto_ui_scale_percent(1.33F) == 135);  // rounded to 5 %
    CHECK(auto_ui_scale_percent(0.5F) == kUiScaleMin);
    CHECK(auto_ui_scale_percent(8.0F) == kUiScaleMax);
    CHECK(auto_ui_scale_percent(0.0F) == 100);
    CHECK(auto_ui_scale_percent(-2.0F) == 100);
    CHECK(auto_ui_scale_percent(std::numeric_limits<float>::quiet_NaN()) == 100);
    CHECK(auto_ui_scale_percent(std::numeric_limits<float>::infinity()) == 100);
}

TEST_CASE("auto scale also follows the display height", "[editor_ui][ui_scale]") {
    CHECK(height_ui_scale_percent(0) == 0);
    CHECK(height_ui_scale_percent(2160) == 250);  // owner's 5120x2160 and 4K
    CHECK(height_ui_scale_percent(1440) == 175);
    CHECK(height_ui_scale_percent(1080) == 125);
    CHECK(height_ui_scale_percent(720) == 75);
    CHECK(height_ui_scale_percent(4320) == 250);
    CHECK(auto_ui_scale_percent(1.0F, 2160) == 250);
    CHECK(auto_ui_scale_percent(1.0F, 1080) == 125);
    CHECK(auto_ui_scale_percent(1.5F, 1080) == 150);  // a higher OS scale is never undercut
    CHECK(auto_ui_scale_percent(1.0F, 0) == 100);     // unknown height: content scale only
    CHECK(resolve_ui_scale(kUiScaleAuto, 1.0F, 2160) == 250);
    CHECK(resolve_ui_scale(100, 1.0F, 2160) == 100);  // a stored choice wins
}

TEST_CASE("setting is clamped, Auto stays Auto", "[editor_ui][ui_scale]") {
    CHECK(clamp_ui_scale(kUiScaleAuto) == kUiScaleAuto);
    CHECK(clamp_ui_scale(10) == kUiScaleMin);
    CHECK(clamp_ui_scale(-5) == kUiScaleMin);
    CHECK(clamp_ui_scale(9999) == kUiScaleMax);
    CHECK(clamp_ui_scale(150) == 150);
    CHECK(resolve_ui_scale(kUiScaleAuto, 1.5F) == 150);
    CHECK(resolve_ui_scale(200, 1.5F) == 200);
    CHECK(resolve_ui_scale(1000, 1.0F) == kUiScaleMax);
}

TEST_CASE("Ctrl+Plus and Ctrl+Minus walk the presets", "[editor_ui][ui_scale]") {
    CHECK(step_ui_scale(100, +1) == 125);
    CHECK(step_ui_scale(100, -1) == 75);
    CHECK(step_ui_scale(135, +1) == 150);  // from an automatic in-between value
    CHECK(step_ui_scale(135, -1) == 125);
    CHECK(step_ui_scale(250, +1) == 250);
    CHECK(step_ui_scale(75, -1) == 75);
    CHECK(step_ui_scale(100, 0) == 100);
    int p = kUiScalePresets.front();
    for (std::size_t i = 1; i < kUiScalePresets.size(); ++i) {
        p = step_ui_scale(p, +1);
        CHECK(p == kUiScalePresets[i]);
    }
}

TEST_CASE("command-line form", "[editor_ui][ui_scale]") {
    CHECK(parse_ui_scale("auto") == kUiScaleAuto);
    CHECK(parse_ui_scale("200") == 200);
    CHECK(parse_ui_scale("150%") == 150);
    CHECK(parse_ui_scale("5") == kUiScaleMin);
    CHECK(parse_ui_scale("900") == kUiScaleMax);
    CHECK_FALSE(parse_ui_scale("").has_value());
    CHECK_FALSE(parse_ui_scale("abc").has_value());
    CHECK_FALSE(parse_ui_scale("12x").has_value());
    CHECK_FALSE(parse_ui_scale("0").has_value());
    CHECK_FALSE(parse_ui_scale("-10").has_value());
}

TEST_CASE("dock panel widths grow with the panel scale and keep room for the map (#238)", "[editor_ui][ui_scale]") {
    const auto px = [](float work, float share) { return work * share; };
    const DockFractions a = dock_fractions(1920.0F, 1080.0F, 100);
    CHECK(px(1920.0F, a.left) >= kDockLeftPoints - 1.0F);
    CHECK(px(1920.0F, a.right * (1.0F - a.left)) >= kDockRightPoints - 1.0F);

    // The left panel is as wide in points as its text needs: wider with every scale step, until the map limit.
    float last_left = 0.0F;
    for (const int percent : {75, 100, 125, 150}) {
        const DockFractions f = dock_fractions(3840.0F, 2160.0F, percent);
        const float left_pts = px(3840.0F, f.left);
        CHECK(left_pts > last_left);
        CHECK(left_pts == Catch::Approx(kDockLeftPoints * static_cast<float>(percent) / 100.0F).margin(1.0F));
        last_left = left_pts;
    }

    // 250 % on 1920x1080: the sides are capped at 60 % of the width, the bottom at 50 % of the height.
    const DockFractions big = dock_fractions(1920.0F, 1080.0F, 250);
    CHECK(big.left > a.left);
    CHECK(big.left + big.right * (1.0F - big.left) <= 0.6F + 1e-4F);
    CHECK(big.bottom <= 0.5F);
    CHECK(big.bottom > a.bottom);

    // No usable area yet: the old fixed shares.
    CHECK(dock_fractions(0.0F, 0.0F, 100).left == Catch::Approx(0.16F));
}

TEST_CASE("pixel minimums drive the dock split and a window resize rebuilds it (#242)", "[editor_ui][ui_scale]") {
    const DockFractions f = dock_fractions_px(2560.0F, 1440.0F, {.left = 400.0F, .right = 800.0F, .bottom = 300.0F});
    CHECK(2560.0F * f.left == Catch::Approx(400.0F).margin(1.0F));
    CHECK(2560.0F * (1.0F - f.left) * f.right == Catch::Approx(800.0F).margin(1.0F));
    CHECK(1440.0F * f.bottom == Catch::Approx(300.0F).margin(1.0F));
    // Too wide for a small window: capped, the map keeps 40 %.
    const DockFractions c = dock_fractions_px(1280.0F, 720.0F, {.left = 825.0F, .right = 1250.0F, .bottom = 900.0F});
    CHECK(c.left + c.right * (1.0F - c.left) <= 0.6F + 1e-4F);
    CHECK(c.bottom <= 0.5F);
    CHECK_FALSE(dock_size_changed(1280.0F, 720.0F, 1280.5F, 720.0F));
    CHECK(dock_size_changed(1280.0F, 720.0F, 1920.0F, 1080.0F));
}
