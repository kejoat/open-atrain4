#include "oa4/render/paint_region.hpp"

#include <algorithm>

namespace oa4::render {

void PaintRegion::cut(Rect hole) {
    const Rect h = intersect(hole, clip_);
    if (!h.empty()) {
        holes_.push_back(h);
    }
}

void PaintRegion::cut(std::span<const Rect> holes) {
    for (const Rect& h : holes) {
        cut(h);
    }
}

bool PaintRegion::contains(Point p) const noexcept {
    return clip_.contains(p) && std::ranges::none_of(holes_, [p](const Rect& h) { return h.contains(p); });
}

std::vector<std::pair<std::int32_t, std::int32_t>> PaintRegion::spans(std::int32_t y) const {
    std::vector<std::pair<std::int32_t, std::int32_t>> out;
    if (clip_.empty() || y < clip_.y || y - clip_.y >= clip_.h) {
        return out;
    }
    // The holes on this row, as [x0, x1) sorted by x0; the region is the clip row minus their union.
    std::vector<std::pair<std::int32_t, std::int32_t>> cuts;
    for (const Rect& h : holes_) {
        if (y >= h.y && y - h.y < h.h) {
            cuts.emplace_back(h.x, h.x + h.w);
        }
    }
    std::ranges::sort(cuts);
    std::int32_t x = clip_.x;
    const std::int32_t end = clip_.x + clip_.w;
    for (const auto& [c0, c1] : cuts) {
        if (c0 > x) {
            out.emplace_back(x, c0);
        }
        x = std::max(x, c1);
    }
    if (x < end) {
        out.emplace_back(x, end);
    }
    return out;
}

}  // namespace oa4::render
