// #25: the GPU palette lookup is byte-equal to the CPU conversion, also at every step of a palette fade (the exit fade
// of #407 dims the base palette; Window::present_indexed must show exactly what render::to_rgba32 computes).
#include <SDL3/SDL.h>

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <vector>

#include "oa4/formats/palette.hpp"
#include "oa4/platform/platform.hpp"
#include "oa4/platform/window.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/scaling.hpp"

namespace {

constexpr oa4::render::Size kSize{64, 48};

oa4::formats::Palette test_palette() {
    oa4::formats::Palette p;
    for (std::size_t i = 0; i < p.colors.size(); ++i) {
        p.colors[i] = {static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(255 - i),
                       static_cast<std::uint8_t>((i * 7) & 0xFF)};
    }
    return p;
}

// Presents one frame and returns what the window drew (empty when nothing was read back).
std::vector<std::uint8_t> shot(oa4::platform::Window& window, const oa4::render::Framebuffer8& fb,
                               const oa4::formats::Palette& base, std::span<const oa4::render::PaletteRegion> regions) {
    std::vector<std::uint8_t> out;
    window.grab_next_frame([&out](const oa4::render::Rgba32Image& img) { out = img.bytes; });
    const oa4::render::Presentation where{.logical = kSize, .dest = {0, 0, kSize.w, kSize.h}, .scale = 1};
    window.present_indexed({.pixels = &fb, .base = &base, .regions = regions}, where);
    return out;
}

}  // namespace

TEST_CASE("the GPU palette lookup equals the CPU conversion at every fade step", "[platform][gpu][palette]") {
    std::unique_ptr<oa4::platform::Platform> platform;
    std::unique_ptr<oa4::platform::Window> gpu_window;
    std::unique_ptr<oa4::platform::Window> cpu_window;
    oa4::platform::set_windows_hidden(true);
    try {
        platform = std::make_unique<oa4::platform::Platform>(
            oa4::platform::InitOptions{.app_name = "oa4-gpu-palette-test", .headless = false});
        gpu_window = std::make_unique<oa4::platform::Window>(
            oa4::platform::WindowOptions{.title = "oa4-gpu-palette",
                                         .size = {kSize.w, kSize.h},
                                         .imgui = false,
                                         .renderer = oa4::platform::RendererChoice::gpu,
                                         .gpu_palette = true,
                                         .hidden = true});
        if (gpu_window->gpu_palette_ready()) {
            cpu_window = std::make_unique<oa4::platform::Window>(
                oa4::platform::WindowOptions{.title = "oa4-cpu-palette",
                                             .size = {kSize.w, kSize.h},
                                             .imgui = false,
                                             .renderer = oa4::platform::RendererChoice::gpu,
                                             .gpu_palette = false,
                                             .hidden = true});
        }
    } catch (const std::exception& e) {
        oa4::platform::set_windows_hidden(false);
        SKIP("no window or renderer here (" << e.what() << ")");
    }
    if (!gpu_window->gpu_palette_ready()) {
        oa4::platform::set_windows_hidden(false);
        SKIP("no GPU renderer with palette shader here (" << gpu_window->renderer_info().name << ")");
    }
    oa4::platform::Window& gpu = *gpu_window;
    oa4::platform::Window& cpu = *cpu_window;
    CHECK_FALSE(cpu.gpu_palette_ready());  // the switch is honoured

    oa4::render::Framebuffer8 fb(kSize);
    for (std::int32_t y = 0; y < kSize.h; ++y) {
        for (std::int32_t x = 0; x < kSize.w; ++x) {
            fb.put({x, y}, static_cast<std::uint8_t>(x * 4 + y));
        }
    }
    const oa4::formats::Palette base = test_palette();
    for (const int percent : {100, 90, 75, 50, 33, 10, 1, 0}) {
        const oa4::formats::Palette faded = oa4::render::dimmed_palette(base, percent);
        const std::vector<std::uint8_t> a = shot(gpu, fb, faded, {});
        const std::vector<std::uint8_t> b = shot(cpu, fb, faded, {});
        INFO("fade " << percent << " %");
        REQUIRE_FALSE(a.empty());
        CHECK(a == b);
        CHECK(gpu.gpu_palette_ready());  // no silent fallback to the CPU
    }
    oa4::platform::set_windows_hidden(false);
}

// #461: the focus view shows a part of the canvas enlarged by a whole number, sharp (dest = the enlarged size) or
// stretched further with linear filtering; the GPU does the crop and enlargement, the CPU path is crop_scaled.
TEST_CASE("the GPU palette lookup crops and enlarges like crop_scaled", "[platform][gpu][palette][i461]") {
    try {  // no video device (headless CI runner): skip instead of failing
        const oa4::platform::Platform probe({.app_name = "oa4-gpu-palette-test", .headless = false});
    } catch (const std::exception& e) {
        SKIP("no window or renderer here (" << e.what() << ")");
    }
    const oa4::platform::Platform platform({.app_name = "oa4-gpu-palette-test", .headless = false});
    oa4::platform::set_windows_hidden(true);
    const oa4::render::Size window_size{200, 150};
    oa4::platform::Window gpu({.title = "oa4-gpu-crop",
                               .size = {window_size.w, window_size.h},
                               .imgui = false,
                               .renderer = oa4::platform::RendererChoice::gpu,
                               .gpu_palette = true,
                               .hidden = true});
    if (!gpu.gpu_palette_ready()) {
        oa4::platform::set_windows_hidden(false);
        SKIP("no GPU renderer with palette shader here (" << gpu.renderer_info().name << ")");
    }
    oa4::platform::Window cpu({.title = "oa4-cpu-crop",
                               .size = {window_size.w, window_size.h},
                               .imgui = false,
                               .renderer = oa4::platform::RendererChoice::gpu,
                               .gpu_palette = false,
                               .hidden = true});
    oa4::render::Framebuffer8 fb(kSize);
    for (std::int32_t y = 0; y < kSize.h; ++y) {
        for (std::int32_t x = 0; x < kSize.w; ++x) {
            fb.put({x, y}, static_cast<std::uint8_t>(x * 5 + y * 3));
        }
    }
    const oa4::formats::Palette base = test_palette();
    oa4::formats::Palette other = test_palette();
    for (auto& c : other.colors) {
        c = {c.b, c.r, c.g};
    }
    const oa4::render::PaletteRegion regions[] = {{.rect = {20, 10, 18, 14}, .palette = &other}};
    const oa4::render::Rect crop{12, 6, 40, 30};
    struct Case {
        std::int32_t prescale;
        oa4::render::Presentation where;
    };
    const Case cases[] = {
        {4, {.logical = {160, 120}, .dest = {20, 15, 160, 120}, .scale = 1}},                // sharp
        {3, {.logical = {120, 90}, .dest = {0, 0, 200, 150}, .scale = 0, .smooth = true}},   // stretched, linear
        {1, {.logical = {40, 30}, .dest = {10, 10, 160, 120}, .scale = 0, .smooth = true}},  // no prescale
    };
    for (const Case& c : cases) {
        const auto run = [&](oa4::platform::Window& w) {
            std::vector<std::uint8_t> out;
            w.grab_next_frame([&out](const oa4::render::Rgba32Image& img) { out = img.bytes; });
            w.present_indexed({.pixels = &fb, .base = &base, .regions = regions, .crop = crop, .prescale = c.prescale},
                              c.where);
            return out;
        };
        const std::vector<std::uint8_t> a = run(gpu);
        const std::vector<std::uint8_t> b = run(cpu);
        INFO("prescale " << c.prescale);
        REQUIRE_FALSE(a.empty());
        CHECK(a == b);
        CHECK(gpu.gpu_palette_ready());
    }
    oa4::platform::set_windows_hidden(false);
}

// #463: the palettes are rows of a texture, so a frame may have up to 64 regions (it was 8); a palette that changes
// between frames (only some rows) is re-uploaded.
TEST_CASE("the GPU palette lookup handles many regions and changing palettes", "[platform][gpu][palette][i463]") {
    try {  // no video device (headless CI runner): skip instead of failing
        const oa4::platform::Platform probe({.app_name = "oa4-gpu-palette-test", .headless = false});
    } catch (const std::exception& e) {
        SKIP("no window or renderer here (" << e.what() << ")");
    }
    const oa4::platform::Platform platform({.app_name = "oa4-gpu-palette-test", .headless = false});
    oa4::platform::set_windows_hidden(true);
    oa4::platform::Window gpu({.title = "oa4-gpu-regions",
                               .size = {kSize.w, kSize.h},
                               .imgui = false,
                               .renderer = oa4::platform::RendererChoice::gpu,
                               .gpu_palette = true,
                               .hidden = true});
    if (!gpu.gpu_palette_ready()) {
        oa4::platform::set_windows_hidden(false);
        SKIP("no GPU renderer with palette shader here (" << gpu.renderer_info().name << ")");
    }
    oa4::platform::Window cpu({.title = "oa4-cpu-regions",
                               .size = {kSize.w, kSize.h},
                               .imgui = false,
                               .renderer = oa4::platform::RendererChoice::gpu,
                               .gpu_palette = false,
                               .hidden = true});
    oa4::render::Framebuffer8 fb(kSize);
    for (std::int32_t y = 0; y < kSize.h; ++y) {
        for (std::int32_t x = 0; x < kSize.w; ++x) {
            fb.put({x, y}, static_cast<std::uint8_t>(x * 3 + y * 5));
        }
    }
    const oa4::formats::Palette base = test_palette();
    std::vector<oa4::formats::Palette> palettes(64, base);
    for (std::size_t i = 0; i < palettes.size(); ++i) {
        for (std::size_t c = 0; c < palettes[i].colors.size(); ++c) {
            palettes[i].colors[c] = {static_cast<std::uint8_t>(c + i * 3), static_cast<std::uint8_t>(i * 4),
                                     static_cast<std::uint8_t>(255 - c)};
        }
    }
    for (const std::size_t count : {std::size_t{20}, std::size_t{64}, std::size_t{3}, std::size_t{65}}) {
        std::vector<oa4::render::PaletteRegion> regions;
        for (std::size_t i = 0; i < count; ++i) {
            const auto x = static_cast<std::int32_t>((i % 8) * 8);
            const auto y = static_cast<std::int32_t>((i / 8) * 6);
            regions.push_back({.rect = {x, y, 8, 6}, .palette = &palettes[i % palettes.size()]});
        }
        palettes[1].colors[7] = {static_cast<std::uint8_t>(count), 9, 99};  // one row changes between frames
        const std::vector<std::uint8_t> a = shot(gpu, fb, base, regions);
        const std::vector<std::uint8_t> b = shot(cpu, fb, base, regions);
        INFO(count << " regions");
        REQUIRE_FALSE(a.empty());
        CHECK(a == b);
    }
    CHECK(gpu.gpu_palette_ready());
    oa4::platform::set_windows_hidden(false);
}
