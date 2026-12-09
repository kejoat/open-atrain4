#pragma once
// Where a map-layer decoration (ghost, red footprint, outline, drag lines) may paint: one clip rectangle minus the
// exact rectangles drawn over it (menus, bars, panels, windows). Exact per pixel: a row that a rectangle covers only
// in part keeps every pixel beside it, so a decoration is never cut as a whole-width band (#396). Every decoration of
// the map layer asks the same region (docs/design/ghost-preview.md "Map layer and UI").
#include <span>
#include <utility>
#include <vector>

#include "oa4/render/geometry.hpp"

namespace oa4::render {

class PaintRegion {
public:
    PaintRegion() = default;
    explicit PaintRegion(Rect clip) : clip_(clip) {}
    PaintRegion(Rect clip, std::span<const Rect> holes) : clip_(clip) { cut(holes); }

    // Takes `hole` out of the region (empty rectangles and those outside the clip are ignored).
    void cut(Rect hole);
    void cut(std::span<const Rect> holes);

    [[nodiscard]] bool contains(Point p) const noexcept;
    // The pixels of row `y` inside the region, as half-open [x0, x1) runs from left to right (none when the row is
    // outside the clip or covered completely).
    [[nodiscard]] std::vector<std::pair<std::int32_t, std::int32_t>> spans(std::int32_t y) const;

    [[nodiscard]] Rect clip() const noexcept { return clip_; }
    [[nodiscard]] std::span<const Rect> holes() const noexcept { return holes_; }

private:
    Rect clip_{};
    std::vector<Rect> holes_;  // clipped to clip_, never empty
};

}  // namespace oa4::render
