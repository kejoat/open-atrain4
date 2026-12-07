#pragma once
// First-start default "monitor best fit" (ADR 0007, owner decision 2026-12-05): the UI keeps about the original's size
// on any monitor through a whole-number zoom; the canvas is the monitor divided by that zoom, so its aspect ratio is
// the monitor's.
#include <algorithm>
#include <cstdint>

#include "oa4/app/display_settings.hpp"
#include "oa4/render/scaling.hpp"

namespace oa4::app {

inline constexpr std::int32_t kBestFitStepHeight = 540;  // canvas height one zoom step aims at (1080p -> zoom 2)
inline constexpr std::int32_t kBestFitMinWidth = 640;    // the UI needs at least the original's 640x480
inline constexpr std::int32_t kBestFitMinHeight = 480;

// Whole-number zoom for a monitor of `width` x `height` pixels: height / 540 rounded to the nearest whole number
// (1080 -> 2, 1440 -> 3, 2160 -> 4), at least 1, and reduced while the canvas would fall below 640x480.
// Invalid sizes give 1.
[[nodiscard]] constexpr std::int32_t best_fit_zoom(std::int32_t width, std::int32_t height) noexcept {
    if (width <= 0 || height <= 0) {
        return 1;
    }
    std::int32_t k = std::max(1, (2 * height + kBestFitStepHeight) / (2 * kBestFitStepHeight));
    while (k > 1 && (width / k < kBestFitMinWidth || height / k < kBestFitMinHeight)) {
        --k;
    }
    return k;
}

// Scaling of the game canvas. The map screen uses the native mode at the player's zoom (0 = automatic), or with a
// FORMAT (Optionen, issue #180) the ratio mode: a canvas of that shape, centred with bars. The title screen is the
// fixed 640x480 canvas, drawn at the map screen's whole-number factor (capped by what fits), so the System menu and its
// windows keep one size on both screens; without this the title took the largest factor that fits (4 on a 2160-pixel
// monitor) while the map screen used the zoom (e.g. 3). The Classic canvas keeps the largest fitting factor for both
// and ignores the format (ADR 0007: it stays 640x480).
[[nodiscard]] inline render::ScalingSettings canvas_scaling(render::Size window, bool title, bool classic_canvas,
                                                            std::int32_t zoom,
                                                            DisplayFormat format = DisplayFormat::automatic) noexcept {
    render::ScalingSettings s;
    if (classic_canvas) {
        s.mode = render::AspectMode::fixed;
        return s;
    }
    s = format_scaling(format, zoom);
    if (title) {
        s.zoom = render::compute_presentation(window, s).scale;
        s.mode = render::AspectMode::fixed;
    }
    return s;
}

}  // namespace oa4::app
