#pragma once
// Magnified map view (remake extra, ADR 0007): beyond full size the map is drawn at its native size into a smaller
// source picture that covers the map view divided by a whole factor, then scaled up with nearest neighbour into the
// map view rectangle. Only whole factors: 1.5x would make every other pixel row and column twice as wide. The game UI
// (frame, panels, bars, windows) is not scaled. Pure functions, no SDL.
//
// Everything that works in map-view pixels (picking, the tool cursor, camera limits) uses the source picture:
//
//   const Magnifier m{layout.map_view, 2};
//   const MapViewport vp = make_viewport(camera, m.source_rect());           // what the renderer draws
//   const auto hit = pick_cell(vp, map.mh, m.to_source(mouse));              // mouse in canvas pixels
//   const Rect on_canvas = m.to_canvas(Rect{...});                           // a source rectangle on the canvas
#include <cstdint>

#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::render {

inline constexpr std::int32_t kMaxMagnify = 3;

struct Magnifier {
    Rect view{};              // the map view rectangle on the canvas
    std::int32_t factor = 1;  // 1..kMaxMagnify (clamped by every function)

    [[nodiscard]] std::int32_t scale() const noexcept {
        return factor < 1 ? 1 : (factor > kMaxMagnify ? kMaxMagnify : factor);
    }
    // The source picture: view / factor, rounded up (the view cuts the last partial pixel).
    [[nodiscard]] Size source_size() const noexcept;
    // The renderer's view rectangle in the source picture: origin (0, 0).
    [[nodiscard]] Rect source_rect() const noexcept { return {0, 0, source_size().w, source_size().h}; }
    // Canvas pixel -> source pixel (floor division, so points left of / above the view stay outside the source).
    [[nodiscard]] Point to_source(Point canvas) const noexcept;
    // Source pixel -> its top-left canvas pixel.
    [[nodiscard]] Point to_canvas(Point source) const noexcept;
    // Source rectangle -> the canvas rectangle it covers (not clipped to the view).
    [[nodiscard]] Rect to_canvas(Rect source) const noexcept;
    friend bool operator==(const Magnifier&, const Magnifier&) = default;
};

// Scales `src` (normally of m.source_size()) by m.factor with nearest neighbour into `dst` at m.view, clipped to the
// view and to `dst`. Pixels of the view that `src` does not cover are left alone.
void blit_magnified(const Framebuffer8& src, Framebuffer8& dst, const Magnifier& m) noexcept;

}  // namespace oa4::render
