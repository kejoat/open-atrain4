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

    // #463: the canvas over the map is uploaded only where it changed: opaque patches that come, move and go (also
    // one that makes many tiles dirty at once, which takes the whole-upload branch) must show exactly the CPU picture.
    const formats::Palette& now = base_palette;
    render::to_rgba32(hd, now, reference, {}, expected);
    const auto fill = [&](render::Rect r, std::uint8_t alpha) {
        for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
            for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                std::uint8_t* px = layers_off.bytes.data() + static_cast<std::size_t>(y) * layers_off.pitch() +
                                   static_cast<std::size_t>(x) * 4;
                px[0] = static_cast<std::uint8_t>(x * 4 + alpha);
                px[1] = static_cast<std::uint8_t>(y * 5);
                px[2] = 77;
                px[3] = alpha;
            }
        }
    };
    const render::Rect steps[][2] = {{{2, 3, 9, 7}, {0, 0, 0, 0}},     {{2, 3, 9, 7}, {40, 30, 12, 10}},
                                     {{50, 40, 14, 8}, {2, 3, 9, 7}},  {{0, 0, kLogical.w, kLogical.h}, {0, 0, 0, 0}},
                                     {{20, 20, 3, 3}, {20, 20, 3, 3}}, {{0, 0, kLogical.w, kLogical.h}, {0, 0, 0, 0}}};
    int step = 0;
    for (const auto& s2 : steps) {
        const bool clear = (step % 3) == 2;
        if (clear) {
            fill({0, 0, kLogical.w, kLogical.h}, 0);
        }
        fill(s2[0], 255);
        if (!s2[1].empty()) {
            fill(s2[1], 255);
        }
        std::vector<std::uint8_t> got;
        gpu.grab_next_frame([&got](const render::Rgba32Image& img) { got = img.bytes; });
        const platform::HdGpuFrame frame{.map = {.canvas = &hd,
                                                 .palette = &now,
                                                 .reference = &reference,
                                                 .version = version,
                                                 .base_version = version,
                                                 .full = false,
                                                 .changed = {},
                                                 .view = all,
                                                 .px = 1},
                                         .canvas = &layers_off,
                                         .scale = kScale,
                                         .fallback = [&]() -> const render::Rgba32Image& {
                                             fell_back = true;
                                             return expected;
                                         }};
        gpu.present_hd(frame, {.logical = picture, .dest = {0, 0, picture.w, picture.h}, .scale = 1});
        REQUIRE(got.size() == expected.bytes.size());
        std::vector<std::uint8_t> want = expected.bytes;
        for (std::int32_t y = 0; y < picture.h; ++y) {
            for (std::int32_t x = 0; x < picture.w; ++x) {
                const std::uint8_t* c = layers_off.bytes.data() +
                                        static_cast<std::size_t>(y / kScale) * layers_off.pitch() +
                                        static_cast<std::size_t>(x / kScale) * 4;
                if (c[3] == 255) {
                    std::uint8_t* o = want.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.w) +
                                                     static_cast<std::size_t>(x)) *
                                                        4;
                    o[0] = c[0];
                    o[1] = c[1];
                    o[2] = c[2];
                }
            }
        }
        INFO("canvas step " << step);
        CHECK(got == want);
        ++step;
    }
    CHECK_FALSE(fell_back);

    // #463: the picture layer as planes (index, true colour, selector byte), recoloured by the GPU with the palettes of
    // the moment: transparent pixels, plain indices, the window palette, true colours against three references, and
    // palette changes (fade, tint) without touching the planes again.
    CHECK(gpu.gpu_hd_pictures_ready());
    if (gpu.gpu_hd_pictures_ready()) {
        const std::size_t n = static_cast<std::size_t>(picture.w) * static_cast<std::size_t>(picture.h);
        std::vector<std::uint8_t> idx(n);
        std::vector<std::uint32_t> col(n);
        for (std::size_t i = 0; i < n; ++i) {
            idx[i] = static_cast<std::uint8_t>(rng() & 255U);
            std::uint32_t sel = 0;
            std::uint32_t rgb = 0;
            switch (rng() % 5) {
                case 0:
                    break;  // transparent
                case 1:
                    sel = 0x80;
                    break;
                case 2:
                    sel = 0xC0;  // window palette
                    break;
                default:
                    sel = 0x80U | 0x20U | static_cast<std::uint32_t>(rng() % 3) | ((rng() % 2) != 0 ? 0x40U : 0U);
                    rgb = formats::pack_true_colour({.r = static_cast<std::uint8_t>(rng() & 255U),
                                                     .g = static_cast<std::uint8_t>(rng() & 255U),
                                                     .b = static_cast<std::uint8_t>(rng() & 255U)}) &
                          0xFFFFFFU;
                    break;
            }
            col[i] = (sel << 24U) | rgb;
        }
        const formats::Palette window = random_palette(rng);
        const formats::Palette refs[3] = {random_palette(rng), random_palette(rng), reference};
        const formats::Palette* ref_ptrs[3] = {&refs[0], &refs[1], &refs[2]};
        std::uint64_t pic_version = 1;
        std::uint64_t pic_base = 0;
        bool pic_full = true;
        render::Rect pic_changed{};
        for (const int percent : {100, 70, 30, 100}) {
            const formats::Palette shown = tinted(base_palette, percent);
            const formats::Palette now_window = tinted(window, percent);
            render::to_rgba32(hd, shown, reference, {}, expected);
            std::vector<std::uint8_t> want = expected.bytes;
            for (std::size_t i = 0; i < n; ++i) {
                const std::uint32_t sel = col[i] >> 24U;
                if (sel == 0) {
                    continue;
                }
                const formats::Palette& pal = (sel & 0x40U) != 0 ? now_window : shown;
                formats::Rgb c = pal.colors[idx[i]];
                if ((sel & 0x20U) != 0) {
                    render::TrueColourLookup lookup(pal, *ref_ptrs[sel & 31U]);
                    c = lookup.colour(idx[i], formats::unpack_true_colour(col[i] & 0xFFFFFFU));
                }
                want[i * 4] = c.r;
                want[i * 4 + 1] = c.g;
                want[i * 4 + 2] = c.b;
            }
            const platform::HdGpuPictures planes{.size = picture,
                                                 .indices = idx,
                                                 .colours = col,
                                                 .version = pic_version,
                                                 .base_version = pic_base,
                                                 .full = pic_full,
                                                 .changed = pic_changed,
                                                 .base = &shown,
                                                 .window = &now_window,
                                                 .references = ref_ptrs};
            std::vector<std::uint8_t> got;
            gpu.grab_next_frame([&got](const render::Rgba32Image& img) { got = img.bytes; });
            const platform::HdGpuFrame frame{.map = {.canvas = &hd,
                                                     .palette = &shown,
                                                     .reference = &reference,
                                                     .version = version,
                                                     .base_version = version,
                                                     .full = false,
                                                     .changed = {},
                                                     .view = all,
                                                     .px = 1},
                                             .picture_planes = &planes,
                                             .picture_px = 1,
                                             .canvas = &layers_off,
                                             .scale = kScale,
                                             .fallback = [&]() -> const render::Rgba32Image& {
                                                 fell_back = true;
                                                 return expected;
                                             }};
            layers_off.bytes.assign(layers_off.bytes.size(), 0);
            gpu.present_hd(frame, {.logical = picture, .dest = {0, 0, picture.w, picture.h}, .scale = 1});
            INFO("picture planes at " << percent << " %");
            REQUIRE(got.size() == want.size());
            CHECK(got == want);
            pic_full = false;  // same version again: the palettes change, the planes stay
            pic_base = pic_version;
        }
        CHECK_FALSE(fell_back);
    }
    platform::set_windows_hidden(false);
}
