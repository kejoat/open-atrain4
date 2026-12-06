// UI scale of the editor panels (ui_scale.hpp): automatic value from the display content scale, clamping, the
// Ctrl+Plus/Minus steps, the command-line form, and the stored setting.
#include "oa4/editor_ui/ui_scale.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>

using namespace oa4::editor_ui;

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
