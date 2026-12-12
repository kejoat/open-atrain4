// #453: automated runs never show a window on the desktop: windows are created hidden while hidden mode is on.
#include <SDL3/SDL.h>

#include <catch2/catch_test_macros.hpp>

#include "oa4/platform/platform.hpp"
#include "oa4/platform/window.hpp"

TEST_CASE("a headless Platform creates hidden windows", "[platform][window]") {
    {
        const oa4::platform::Platform platform({.app_name = "oa4-window-test", .headless = true});
        CHECK(oa4::platform::windows_hidden());
        oa4::platform::Window window({.title = "oa4-hidden-test", .size = {320, 240}, .imgui = false});
        CHECK(window.hidden());
    }
    CHECK(oa4::platform::windows_hidden() == (SDL_getenv("OA4_HIDE_WINDOWS") != nullptr));
}

TEST_CASE("hidden mode and WindowOptions::hidden hide a window of a non-headless Platform", "[platform][window]") {
    // The dummy video driver keeps even a mistake from reaching the desktop (offscreen leaks EGL memory under LSan).
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    const oa4::platform::Platform platform({.app_name = "oa4-window-test", .headless = false});
    {
        oa4::platform::set_windows_hidden(true);
        oa4::platform::Window window({.title = "oa4-hidden-mode",
                                      .size = {320, 240},
                                      .imgui = false,
                                      .renderer = oa4::platform::RendererChoice::software});
        CHECK(window.hidden());
    }
    {
        oa4::platform::set_windows_hidden(false);
        oa4::platform::Window window({.title = "oa4-hidden-option",
                                      .size = {320, 240},
                                      .imgui = false,
                                      .renderer = oa4::platform::RendererChoice::software,
                                      .hidden = true});
        CHECK(window.hidden());
    }
    oa4::platform::set_windows_hidden(false);
}
