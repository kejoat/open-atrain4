// #25: the GPU palette lookup is byte-equal to the CPU conversion, also at every step of a palette fade (the exit fade
// of #407 dims the base palette; Window::present_indexed must show exactly what render::to_rgba32 computes).
#include <SDL3/SDL.h>

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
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
