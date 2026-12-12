#pragma once
// A part of the canvas shown alone in the window: the Modern view of the original's full-screen 640x480 screens on a
// wider canvas (Börse, news pictures and clips, videos; issues #131, #110, #95). The part fills the window as far as
// its display shape allows (normally the full window height), centred, with black bars; the canvas itself, its size
// and its hit areas stay as they are, only the presentation and the mouse mapping change.
//
// Sharp scaling: the part is enlarged by the largest whole number that fits (nearest neighbour, like the game
// screen) and the presentation stretches that image the rest of the way with linear filtering, so pixels stay even
// and crisp; when the whole number fits exactly no filtering happens at all. Pure functions, no SDL.
#include <cstdint>

#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/scaling.hpp"

namespace oa4::render {

struct FocusView {
    Rect area{};     // canvas pixels shown
    Size display{};  // shape it is shown in: the area's size, or 640x480 for a 640x400 video (the 4:3 of mode 13h)
    friend bool operator==(const FocusView&, const FocusView&) = default;
};

struct FocusPresentation {
    // For Window::present: logical = size of the enlarged image (area x prescale), dest in the window, smooth when
    // the image is stretched further.
    Presentation image{};
    // Window pixel -> area pixel (window_to_logical): logical = the area's size, the same dest.
    Presentation mouse{};
    std::int32_t prescale = 1;  // whole-number enlargement of the area in the image
};

// The presentation of `view` in a window of `output` pixels; empty dests for an empty window, area or display.
// `curvature` (0..1, Window::effect_status().curvature) goes onto both presentations: the picture is drawn with the
// barrel warp and the mouse maps back through it (#442).
[[nodiscard]] FocusPresentation focus_presentation(Size output, const FocusView& view, float curvature = 0.0F) noexcept;

// Window pixel -> canvas pixel, clamped to the area (the bars map to its nearest edge pixel).
[[nodiscard]] Point focus_to_canvas(const FocusPresentation& presentation, const FocusView& view,
                                    Point window_pixel) noexcept;

// `area` (canvas pixels) of `src`, an image of the canvas enlarged by whole-number `src_scale`, enlarged by `k`
// instead (nearest neighbour) into `out`. Parts of the area outside `src` are black.
void crop_scaled(const Rgba32Image& src, std::int32_t src_scale, Rect area, std::int32_t k, Rgba32Image& out);

}  // namespace oa4::render
