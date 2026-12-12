// #454: the GPU recolouring of the HD map layer (Window::present_hd) is byte-equal to render::to_rgba32 of the HD
// canvas (indices, true colours, anchor formula in integers): across palette sweeps (fade to black, night tint,
// brighter) with no re-upload, and after partial updates of the planes. Synthetic art only; skipped without a GPU
// renderer.
#include <SDL3/SDL.h>

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <random>
#include <vector>

#include "oa4/formats/hd_image.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/platform/platform.hpp"
#include "oa4/platform/window.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/hd_canvas.hpp"
#include "oa4/render/scaling.hpp"

namespace {

using namespace oa4;

constexpr render::Size kLogical{64, 48};
constexpr std::int32_t kScale = 2;

formats::Palette random_palette(std::mt19937& rng) {
    formats::Palette p;
    for (formats::Rgb& c : p.colors) {
        c = {.r = static_cast<std::uint8_t>(rng() & 255U),
             .g = static_cast<std::uint8_t>(rng() & 255U),
             .b = static_cast<std::uint8_t>(rng() & 255U)};
    }
    return p;
}

// A night-like tint: darker, blue shifted, some entries brighter (the "not darker" branch of the formula).
formats::Palette tinted(const formats::Palette& p, int percent) {
    formats::Palette out = render::dimmed_palette(p, percent);
    for (std::size_t i = 0; i < out.colors.size(); i += 5) {
        out.colors[i].b = static_cast<std::uint8_t>(std::min(255, out.colors[i].b + 60));
    }
    return out;
}

// HD art over the rectangle `at` (logical) of the canvas: random indices, about 60 % true colours.
void blit_random(render::HdCanvas& hd, std::mt19937& rng, render::Rect at) {
    formats::HdImage img;
    img.scale = kScale;
    img.width = static_cast<std::uint32_t>(at.w * kScale);
    img.height = static_cast<std::uint32_t>(at.h * kScale);
    const std::size_t n = static_cast<std::size_t>(img.width) * img.height;
    img.indices.resize(n);
    img.colours.assign(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        img.indices[i] = static_cast<std::uint8_t>(rng() & 255U);
        if (rng() % 10 < 6) {
            img.colours[i] = formats::pack_true_colour({.r = static_cast<std::uint8_t>(rng() & 255U),
                                                        .g = static_cast<std::uint8_t>(rng() & 255U),
                                                        .b = static_cast<std::uint8_t>(rng() & 255U)});
        }
    }
    hd.blit(img, {at.x, at.y}, at, {.transparent_zero = false});
}

}  // namespace

TEST_CASE("the GPU HD recolouring equals render::to_rgba32 of the HD canvas", "[platform][gpu][hd][i454]") {
    try {  // no video device (headless CI runner): skip instead of failing
        const oa4::platform::Platform probe({.app_name = "oa4-gpu-hd-test", .headless = false});
    } catch (const std::exception& e) {
        SKIP("no window or renderer here (" << e.what() << ")");
    }
    const platform::Platform platform({.app_name = "oa4-gpu-hd-test", .headless = false});
    platform::set_windows_hidden(true);
    const render::Size picture{kLogical.w * kScale, kLogical.h * kScale};
    platform::Window gpu({.title = "oa4-gpu-hd",
                          .size = {picture.w, picture.h},
                          .imgui = false,
                          .renderer = platform::RendererChoice::gpu,
                          .gpu_palette = true,
                          .hidden = true});
    if (!gpu.gpu_hd_ready()) {
        platform::set_windows_hidden(false);
        SKIP("no GPU renderer with the HD shader here (" << gpu.renderer_info().name << ")");
    }
    std::mt19937 rng(454);
    render::HdCanvas hd;
    hd.reset({0, 0, kLogical.w, kLogical.h}, kScale, 0);
    const render::Rect all{0, 0, kLogical.w, kLogical.h};
    blit_random(hd, rng, all);
    const formats::Palette reference = random_palette(rng);
    render::Rgba32Image layers_off;  // the canvas: transparent everywhere, so the map layer shows
    layers_off.size = kLogical;
    layers_off.bytes.assign(layers_off.pitch() * static_cast<std::size_t>(kLogical.h), 0);

    std::uint64_t version = 1;
    std::uint64_t base = 0;
    bool full = true;
    std::vector<render::Rect> changed;
    bool fell_back = false;
    render::Rgba32Image expected;
    const auto present = [&](const formats::Palette& now) {
        std::vector<std::uint8_t> out;
        gpu.grab_next_frame([&out](const render::Rgba32Image& img) { out = img.bytes; });
        render::to_rgba32(hd, now, reference, {}, expected);
        const platform::HdGpuFrame frame{.map = {.canvas = &hd,
                                                 .palette = &now,
                                                 .reference = &reference,
                                                 .version = version,
                                                 .base_version = base,
                                                 .full = full,
                                                 .changed = changed,
                                                 .view = all,
                                                 .px = 1},
                                         .canvas = &layers_off,
                                         .scale = kScale,
                                         .fallback = [&]() -> const render::Rgba32Image& {
                                             fell_back = true;
                                             return expected;
                                         }};
        gpu.present_hd(frame, {.logical = picture, .dest = {0, 0, picture.w, picture.h}, .scale = 1});
        return out;
    };
    const formats::Palette base_palette = random_palette(rng);
    const auto sweep = [&](const char* what) {
        // Fade to black, night tint and the reference itself (now == reference: colours unchanged).
        std::vector<formats::Palette> palettes;
        for (const int percent : {100, 90, 60, 25, 5, 0}) {
            palettes.push_back(render::dimmed_palette(reference, percent));
            palettes.push_back(tinted(base_palette, percent));
        }
        palettes.push_back(reference);
        for (const formats::Palette& now : palettes) {
            const std::vector<std::uint8_t> got = present(now);
            INFO(what);
            REQUIRE(got.size() == expected.bytes.size());
            CHECK(got == expected.bytes);
            full = false;  // the same version again: nothing to upload
            base = version;
        }
    };
    sweep("first upload");
    // Partial update: new art in a corner, the changed HD rectangle only (a new version relative to the old one).
    base = version;
    ++version;
    full = false;
    blit_random(hd, rng, {10, 8, 20, 12});
    changed = {{10 * kScale, 8 * kScale, 20 * kScale, 12 * kScale}};
    sweep("partial update");
    CHECK_FALSE(fell_back);
    CHECK(gpu.gpu_hd_ready());
    platform::set_windows_hidden(false);
}
