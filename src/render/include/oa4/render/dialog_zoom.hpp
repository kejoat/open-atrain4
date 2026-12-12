#pragma once
// Larger text (#286, Modern only): the remake's windows draw with fixed bitmap fonts at pixel positions, so instead of
// laying every window out again the presentation enlarges the dialog as a whole. The window keeps drawing and hit
// testing in its own pixels; the converted frame shows its rectangle enlarged by a whole number, centred on the same
// spot, and the mouse position inside the enlarged picture is mapped back to the window's pixels. A dialog that does
// not fit enlarged on the canvas stays as it is. Pure functions, no SDL.
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::render {

struct DialogZoom {
    Rect source{};  // canvas pixels of the dialog
    Rect dest{};    // where the enlarged dialog is shown (source * k, inside the canvas)
    std::int32_t k = 1;
    friend bool operator==(const DialogZoom&, const DialogZoom&) = default;
};

// The enlargement of `source` (clipped to the canvas) by `k` >= 2, centred on the dialog and moved inside the canvas;
// nullopt when k < 2, the source is empty, or the enlarged dialog is larger than the canvas.
[[nodiscard]] std::optional<DialogZoom> plan_dialog_zoom(Size canvas, Rect source, std::int32_t k) noexcept;

// Canvas pixel under the pointer -> the pixel of the window it stands for: inside `dest` the matching source pixel,
// elsewhere the pixel itself.
[[nodiscard]] Point dialog_zoom_to_source(const DialogZoom& zoom, Point canvas_pixel) noexcept;

// Replaces `zoom.dest` of `image` (the converted canvas, one pixel per canvas pixel) by the enlarged `zoom.source`
// (nearest neighbour). Does nothing when the image is smaller than the destination.
void apply_dialog_zoom(Rgba32Image& image, const DialogZoom& zoom);

// The same on the 8-bit canvas (GPU palette lookup, #461): replaces `zoom.dest` of `fb` by the enlarged `zoom.source`.
void apply_dialog_zoom(Framebuffer8& fb, const DialogZoom& zoom);

// The palette regions for that enlarged canvas, so that converting it gives the picture apply_dialog_zoom makes on the
// converted one: `regions` as they were, then `base` over the destination, then each region's part inside the source
// at its enlarged place (all later regions win). Empty regions are left out.
[[nodiscard]] std::vector<PaletteRegion> zoomed_regions(Size canvas, const formats::Palette* base,
                                                        std::span<const PaletteRegion> regions, const DialogZoom& zoom);

}  // namespace oa4::render
