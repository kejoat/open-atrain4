#pragma once
// Scaling rules of ADR 0007: how big the logical canvas (the 8-bit framebuffer) is for a given window, by which
// factor it is enlarged and where it sits in the window; plus the mapping of window pixels back to canvas pixels for
// the mouse. Pure integer functions, so every rule is unit-tested and identical on all platforms.
//
// Modes:
//   native  canvas = window / k with whole-number k = max(1, floor(window height / 540)) unless a zoom is set: the
//           monitor's own aspect ratio, widescreen shows more of the map (the default).
//   ratio   like native, but the canvas has a chosen aspect ratio (e.g. 4:3) and is centred with bars.
//   fixed   a fixed canvas (Classic 640x480, the reference mode of the comparison tests) at the largest whole-number
//           factor that fits, centred with bars.
//   fit     a fixed canvas stretched to the largest size that keeps its aspect ratio (not a whole number; smooth
//           filtering like a DOSBox window).
// Too-small windows never shrink the canvas below min_logical (native/ratio) or the fixed size: the picture is then
// larger than the window and centred, so the edges are cut off.
#include <cstdint>
#include <string_view>

#include "oa4/render/geometry.hpp"

namespace oa4::render {

inline constexpr Size kClassicSize{640, 480};
// Window height per zoom step in the automatic rule (1080p -> 2, 1440p -> 2, 2160p -> 4).
inline constexpr std::int32_t kAutoZoomStep = 540;

enum class AspectMode : std::uint8_t { native, ratio, fixed, fit };

[[nodiscard]] std::string_view to_string(AspectMode mode) noexcept;

struct ScalingSettings {
    AspectMode mode = AspectMode::native;
    std::int32_t zoom = 0;     // whole-number zoom; 0 (or negative) = automatic rule
    std::int32_t ratio_w = 4;  // mode ratio; non-positive values fall back to native
    std::int32_t ratio_h = 3;
    Size fixed_size = kClassicSize;   // modes fixed and fit; non-positive sides fall back to kClassicSize
    Size min_logical = kClassicSize;  // modes native and ratio: smallest canvas the UI needs
};

struct Presentation {
    Size logical{};          // canvas (framebuffer) size
    Rect dest{};             // canvas position and size in window pixels; empty when the window has no area
    std::int32_t scale = 1;  // whole-number factor (dest = logical * scale); 0 in fit mode
    bool smooth = false;     // linear filtering (fit mode only); nearest neighbour otherwise
    // Display effects (#406, render/display_effects.hpp): barrel distortion amount 0..1 of the effect on screen (the
    // mouse mapping below follows it), and the grid of source pixels the scanlines follow ({} = logical; differs when
    // the texture is a prescaled picture of the canvas).
    float curvature = 0.0F;
    Size effect_grid{};
    friend bool operator==(const Presentation&, const Presentation&) = default;
};

// ADR 0007 automatic zoom: max(1, floor(height / 540)).
[[nodiscard]] std::int32_t auto_zoom(std::int32_t output_height) noexcept;

// output = drawable size of the window in pixels (not points; high-DPI aware).
[[nodiscard]] Presentation compute_presentation(Size output, const ScalingSettings& settings) noexcept;

// Window pixel -> canvas pixel (floor, so every window pixel maps to exactly one canvas pixel). Not clamped: the
// result lies outside the canvas when the window pixel is on a bar. Returns {0, 0} for an empty dest.
[[nodiscard]] Point window_to_logical(const Presentation& presentation, Point window_pixel) noexcept;

// Canvas-pixel movement between two window pixels (a drag): the difference of the two window_to_logical results, so it
// follows the curvature (#450) and the per-frame steps add up exactly. Without curvature it equals the plain scaled
// delta.
[[nodiscard]] Point drag_delta_logical(const Presentation& presentation, Point from_window, Point to_window) noexcept;

// Clamps a canvas point to the canvas (for a game-drawn mouse cursor).
[[nodiscard]] Point clamp_to_logical(const Presentation& presentation, Point logical) noexcept;

// Top-left window pixel of a canvas pixel (inverse of window_to_logical for the first pixel of each block).
[[nodiscard]] Point logical_to_window(const Presentation& presentation, Point logical) noexcept;

}  // namespace oa4::render
