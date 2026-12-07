#pragma once
// Remake extra "fill title edges" (Optionen: TITELRAND FUELLEN; owner decision 2026-12-06, approach A2 "edge
// stretch"): the bars around a full-screen 640x480 picture are filled from the picture itself instead of black. The
// canvas stays as it is (integer-scaled, byte-identical, same place, same hit areas); only the window pixels outside
// it are drawn here. Per axis every window position maps to one source column / row: inside the picture the normal
// scaling, in a bar the outer `band` source pixels (a strip that never holds the logo) mirrored at the picture edge,
// at the canvas's pixel size at the seam and stretched more and more toward the window edge (quadratic), so the band
// ends exactly there. A bar no wider than the band is a plain mirror. The fill goes through the palette of the canvas,
// so palette changes (fades) change it in step. Pure functions, no SDL; Window::set_backdrop shows the result.
#include <cstdint>
#include <vector>

#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/scaling.hpp"

namespace oa4::render {

// Width of the outer strip of the picture (source pixels) that may be mirrored into the left / right and top /
// bottom bars.
struct EdgeBand {
    std::int32_t x = 0;
    std::int32_t y = 0;
    friend bool operator==(const EdgeBand&, const EdgeBand&) = default;
};

// Source coordinate (0 .. source - 1) of each of the `output` window positions along one axis. The picture covers
// [start, start + source * scale); a position there maps to (pos - start) / scale. Before and after it the outer
// `band` source pixels are mirrored: with d = distance from the picture edge (pixel centres, d = k + 1/2) and D the
// largest d of that bar, t = d / scale when D / scale <= band (plain mirror), else
// t = d / scale + (band - D / scale) * d^2 / D^2 (slope 1/scale at the seam, t(D) = band), floored and capped at
// band - 1. Exact integer arithmetic (identical on every platform). `scale` >= 1, 1 <= band <= source.
[[nodiscard]] std::vector<std::int32_t> edge_fill_axis(std::int32_t output, std::int32_t source, std::int32_t start,
                                                       std::int32_t scale, std::int32_t band);

// A scale that is not a whole number: num / den window pixels per source pixel (both > 0).
struct ScaleRatio {
    std::int32_t num = 1;
    std::int32_t den = 1;
};
// The same for a picture stretched to `source` * num / den window pixels (the focus view's full window height): the
// formula above with scale = num / den, still exact integer arithmetic.
[[nodiscard]] std::vector<std::int32_t> edge_fill_axis(std::int32_t output, std::int32_t source, std::int32_t start,
                                                       ScaleRatio scale, std::int32_t band);

// The window rectangles outside `dest` (top and bottom full width, left and right between them), empty ones left out.
[[nodiscard]] std::vector<Rect> bar_rects(Size output, Rect dest);

// Draws the fill of `picture` through `palette` into the bars of `out` (resized to `output`; pixels under the canvas
// are left as they are). A whole-number presentation scales by where.scale, a stretched one (smooth or scale < 1, the
// focus view) by where.dest / picture size per axis. Returns false and draws nothing when the fill does not apply: no
// bars, a picture of another size than where.logical or broken, an empty dest or band.
bool draw_edge_fill(const formats::IndexedImage& picture, const formats::Palette& palette, Size output,
                    const Presentation& where, EdgeBand band, Rgba32Image& out);

// The same fill inside an 8-bit canvas: every pixel of `canvas` outside `area` (where `picture` was drawn) shows the
// edge fill at 1:1 (one canvas pixel = one source pixel at the seam); `picture` null = a plain `black_index` fill. Used
// while a 640x480 picture covers a wider map screen (game start). Returns false and draws nothing for a picture that
// is not `area` sized, an area outside the canvas or an empty band.
bool fill_canvas_outside(const formats::IndexedImage* picture, Framebuffer8& canvas, Rect area, EdgeBand band,
                         std::uint8_t black_index);

// The window as Window::present shows it: `backdrop` where it is given (else black), the canvas scaled to where.dest
// (nearest neighbour) on top. For screenshots (--window-shot) and tests; exact for whole-number scales (a stretched,
// linearly filtered presentation is shown unfiltered).
void compose_window(const Rgba32Image* backdrop, const Rgba32Image& canvas, Size output, const Presentation& where,
                    Rgba32Image& out);

// Keeps the fill picture of the last inputs: drawn again only when the window size, the presentation, the band, the
// picture or the palette changed (every step of a palette fade), and counted, so the presentation uploads it only
// then.
class EdgeFill {
public:
    // The fill picture (window sized; only the bars are meaningful), or null when the fill does not apply.
    [[nodiscard]] const Rgba32Image* update(const formats::IndexedImage& picture, const formats::Palette& palette,
                                            Size output, const Presentation& where, EdgeBand band);
    // Frees the picture (the screen no longer shows one); the next update draws anew.
    void clear();
    // Increases with every redraw.
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }

private:
    bool valid_ = false;
    bool applies_ = false;
    Size output_{};
    Presentation where_{};
    EdgeBand band_{};
    formats::Palette palette_{};
    std::uint32_t picture_w_ = 0;
    std::uint32_t picture_h_ = 0;
    std::vector<std::uint8_t> picture_;  // copy of the source pixels (a replaced picture is noticed)
    Rgba32Image image_;
    std::uint64_t generation_ = 0;
};

}  // namespace oa4::render
