// Disabled look (#209): the normal look at 30 % opacity over the background, blended in RGB, nearest palette entry.
#include "oa4/ui/disabled.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cmath>

#include "oa4/render/framebuffer.hpp"
#include "oa4/ui/canvas.hpp"

using namespace oa4;

namespace {
formats::Palette ramp() {  // entry i = (i, i, i): the nearest entry of a blend is its rounded value
    return formats::greyscale_palette();
}
}  // namespace

TEST_CASE("blend_rgb mixes per channel", "[ui][disabled]") {
    const formats::Rgb c = ui::blend_rgb({200, 100, 0}, {0, 100, 200}, 0.30);
    CHECK(c == formats::Rgb{60, 100, 140});
    CHECK(ui::blend_rgb({10, 20, 30}, {90, 80, 70}, 0.0) == formats::Rgb{90, 80, 70});
    CHECK(ui::blend_rgb({10, 20, 30}, {90, 80, 70}, 1.0) == formats::Rgb{10, 20, 30});
    CHECK(ui::kDisabledOpacity == 0.30);
}

TEST_CASE("dim_disabled draws pixels at 30 % over the background, the background stays", "[ui][disabled]") {
    const formats::Palette pal = ramp();
    render::Framebuffer8 fb;
    fb.resize({8, 4});
    ui::Canvas canvas(fb);
    canvas.box(0, 0, 7, 3, 200);                       // the background colour everywhere
    canvas.box(1, 1, 3, 2, 20);                        // ink
    canvas.box(4, 1, 6, 2, 250);                       // a lighter element
    ui::dim_disabled(canvas, {0, 0, 7, 4}, 200, pal);  // x 7 is outside the area
    // 0.3 * 20 + 0.7 * 200 = 146; 0.3 * 250 + 0.7 * 200 = 215
    CHECK(std::abs(fb.at({2, 1}) - 146) <= 1);
    CHECK(std::abs(fb.at({5, 2}) - 215) <= 1);
    CHECK(fb.at({0, 0}) == 200);
    CHECK(fb.at({7, 1}) == 200);
}

TEST_CASE("dim_disabled clips to the framebuffer", "[ui][disabled]") {
    render::Framebuffer8 fb;
    fb.resize({4, 4});
    ui::Canvas canvas(fb);
    canvas.box(0, 0, 3, 3, 10);
    ui::dim_disabled(canvas, {-5, -5, 20, 20}, 200, ramp());
    CHECK(std::abs(fb.at({3, 3}) - (0.3 * 10 + 0.7 * 200)) <= 1);
}
