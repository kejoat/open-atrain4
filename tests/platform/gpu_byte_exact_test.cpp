// #438: the GPU renderer without a display effect draws the canvas exactly as the CPU does (nearest neighbour, whole
// number scale): the condition for "renderer auto = GPU first". Runs wherever a GPU or a software Vulkan driver (Mesa
// lavapipe) exists; elsewhere the test case logs why and passes without checking (no game data needed).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <exception>
#include <memory>

#include "oa4/core/log.hpp"
#include "oa4/platform/platform.hpp"
#include "oa4/platform/window.hpp"
#include "oa4/render/framebuffer.hpp"

namespace {

using oa4::render::Rgba32Image;

Rgba32Image pattern(std::int32_t w, std::int32_t h) {
    Rgba32Image img;
    img.size = {w, h};
    img.bytes.resize(img.pitch() * static_cast<std::size_t>(h));
    for (std::int32_t y = 0; y < h; ++y) {
        for (std::int32_t x = 0; x < w; ++x) {
            std::uint8_t* p =
                img.bytes.data() + static_cast<std::size_t>(y) * img.pitch() + static_cast<std::size_t>(x) * 4;
            p[0] = static_cast<std::uint8_t>((x * 7 + y * 3) & 0xFF);
            p[1] = static_cast<std::uint8_t>((x * 13) ^ (y * 5));
            p[2] = static_cast<std::uint8_t>((x * y) & 0xFF);
            p[3] = 255;
        }
    }
    return img;
}

}  // namespace

TEST_CASE("the GPU renderer without an effect equals the CPU picture", "[platform][window][gpu]") {
    std::unique_ptr<oa4::platform::Platform> platform;
    std::unique_ptr<oa4::platform::Window> window;
    try {
        platform = std::make_unique<oa4::platform::Platform>(
            oa4::platform::InitOptions{.app_name = "oa4-gpu-test", .headless = false});
        window = std::make_unique<oa4::platform::Window>(
            oa4::platform::WindowOptions{.title = "oa4-gpu-test",
                                         .size = {640, 480},
                                         .resizable = false,
                                         .vsync = false,
                                         .imgui = false,
                                         .renderer = oa4::platform::RendererChoice::gpu,
                                         .hidden = true});
    } catch (const std::exception& e) {
        OA4_LOG_INFO("test", "gpu byte-exact test skipped: no window or renderer ({})", e.what());
        SUCCEED("skipped: no window");
        return;
    }
    if (window->renderer_info().name != "gpu") {
        OA4_LOG_INFO("test", "gpu byte-exact test skipped: renderer is '{}', not 'gpu' (no GPU or Vulkan driver)",
                     window->renderer_info().name);
        SUCCEED("skipped: no GPU renderer");
        return;
    }
    const oa4::render::Size px = window->pixel_size();
    for (const std::int32_t scale : {1, 2}) {
        const std::int32_t w = std::min<std::int32_t>(160, px.w / scale);
        const std::int32_t h = std::min<std::int32_t>(120, px.h / scale);
        const Rgba32Image src = pattern(w, h);
        Rgba32Image got;
        window->grab_next_frame([&got](const Rgba32Image& img) { got = img; });
        window->present(src, {.logical = src.size, .dest = {0, 0, w * scale, h * scale}, .scale = scale});
        REQUIRE_FALSE(got.bytes.empty());
        REQUIRE(got.size.w >= w * scale);
        std::int64_t bad = 0;
        for (std::int32_t y = 0; y < h * scale; ++y) {
            for (std::int32_t x = 0; x < w * scale; ++x) {
                const std::uint8_t* a =
                    got.bytes.data() + static_cast<std::size_t>(y) * got.pitch() + static_cast<std::size_t>(x) * 4;
                const std::uint8_t* b = src.bytes.data() + static_cast<std::size_t>(y / scale) * src.pitch() +
                                        static_cast<std::size_t>(x / scale) * 4;
                bad += (a[0] != b[0] || a[1] != b[1] || a[2] != b[2]) ? 1 : 0;
            }
        }
        OA4_LOG_INFO("test", "gpu byte-exact: scale {}, {}x{} source, {} differing pixels", scale, w, h, bad);
        CHECK(bad == 0);
    }
}

TEST_CASE("automatic renderer never picks the GPU driver in automated (hidden) runs", "[platform][window][gpu]") {
    std::unique_ptr<oa4::platform::Platform> platform;
    std::unique_ptr<oa4::platform::Window> window;
    try {
        platform = std::make_unique<oa4::platform::Platform>(
            oa4::platform::InitOptions{.app_name = "oa4-gpu-test", .headless = false});
        window = std::make_unique<oa4::platform::Window>(
            oa4::platform::WindowOptions{.title = "oa4-auto-test", .size = {320, 240}, .imgui = false, .hidden = true});
    } catch (const std::exception& e) {
        OA4_LOG_INFO("test", "automated-run renderer test skipped: no window ({})", e.what());
        SUCCEED("skipped: no window");
        return;
    }
    CHECK(window->renderer_info().name != "gpu");
}
