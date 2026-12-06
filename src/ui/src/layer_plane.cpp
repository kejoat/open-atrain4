#include "oa4/ui/layer_plane.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"
#include "oa4/ui/map_layout.hpp"

namespace oa4::ui {
namespace {

render::Rect unite(render::Rect a, render::Rect b) noexcept {
    if (a.empty()) {
        return b;
    }
    if (b.empty()) {
        return a;
    }
    const std::int32_t x0 = std::min(a.x, b.x);
    const std::int32_t y0 = std::min(a.y, b.y);
    const std::int32_t x1 = std::max(a.x + a.w, b.x + b.w);
    const std::int32_t y1 = std::max(a.y + a.h, b.y + b.h);
    return {x0, y0, x1 - x0, y1 - y0};
}

}  // namespace

void LayerPlane::reset(render::Size size) {
    size_ = {std::max(size.w, 0), std::max(size.h, 0)};
    tags_.assign(static_cast<std::size_t>(size_.w) * static_cast<std::size_t>(size_.h), kNoTag);
    placements_.clear();
    dirty_ = {0, 0, size_.w, size_.h};
    ++generation_;
}

std::uint16_t LayerPlane::tag_at(render::Point p) const noexcept {
    if (p.x < 0 || p.y < 0 || p.x >= size_.w || p.y >= size_.h) {
        return kNoTag;
    }
    return tags_[static_cast<std::size_t>(p.y) * static_cast<std::size_t>(size_.w) + static_cast<std::size_t>(p.x)];
}

std::uint16_t LayerPlane::tag_for(const PicturePlacement& placement) {
    if (const auto it = std::ranges::find(placements_, placement); it != placements_.end()) {
        return static_cast<std::uint16_t>(it - placements_.begin() + 2);
    }
    if (placements_.size() >= kMaxPlacements) {
        // Only reached by a screen that keeps drawing pictures at new places without a rebuild: start afresh (the
        // old tags would name placements that are gone).
        OA4_LOG_DEBUG("ui", "layer plane: {} picture placements, starting over", placements_.size());
        std::ranges::fill(tags_, kNoTag);
        placements_.clear();
        dirty_ = {0, 0, size_.w, size_.h};
        ++generation_;
    }
    placements_.push_back(placement);
    return static_cast<std::uint16_t>(placements_.size() + 1);
}

const PicturePlacement* LayerPlane::placement(std::uint16_t tag) const noexcept {
    if (tag < 2 || static_cast<std::size_t>(tag - 2) >= placements_.size()) {
        return nullptr;
    }
    return &placements_[tag - 2U];
}

std::optional<render::Point> LayerPlane::source_pixel(std::uint16_t tag, render::Point p) const noexcept {
    const PicturePlacement* pl = placement(tag);
    if (pl == nullptr || pl->image == nullptr) {
        return std::nullopt;
    }
    const auto w = static_cast<std::int32_t>(pl->image->width);
    const auto h = static_cast<std::int32_t>(pl->image->height);
    const std::int32_t sx = extension_source(p.x - pl->at.x, w, pl->extra.w, pl->split.x, pl->source.x);
    const std::int32_t sy = extension_source(p.y - pl->at.y, h, pl->extra.h, pl->split.y, pl->source.y);
    if (sx < 0 || sy < 0) {
        return std::nullopt;
    }
    return render::Point{sx, sy};
}

void LayerPlane::set(render::Point p, std::uint16_t tag) noexcept {
    if (p.x < 0 || p.y < 0 || p.x >= size_.w || p.y >= size_.h) {
        return;
    }
    std::uint16_t& t =
        tags_[static_cast<std::size_t>(p.y) * static_cast<std::size_t>(size_.w) + static_cast<std::size_t>(p.x)];
    if (t != tag) {
        t = tag;
        mark_dirty({p.x, p.y, 1, 1});
    }
}

void LayerPlane::fill(render::Rect rect, std::uint16_t tag) noexcept {
    const std::int32_t x0 = std::max(rect.x, 0);
    const std::int32_t y0 = std::max(rect.y, 0);
    const std::int32_t x1 = std::min(rect.x + rect.w, size_.w);
    const std::int32_t y1 = std::min(rect.y + rect.h, size_.h);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    // Only rows that change count as dirty: the map view claims its rectangle again after every redraw.
    for (std::int32_t y = y0; y < y1; ++y) {
        const auto row = tags_.begin() + static_cast<std::ptrdiff_t>(y) * size_.w;
        if (std::any_of(row + x0, row + x1, [tag](std::uint16_t t) { return t != tag; })) {
            std::fill(row + x0, row + x1, tag);
            mark_dirty({x0, y, x1 - x0, 1});
        }
    }
}

std::span<std::uint16_t> LayerPlane::row_from(std::int32_t x0, std::int32_t y) noexcept {
    if (y < 0 || y >= size_.h || x0 >= size_.w) {
        return {};
    }
    x0 = std::max(x0, 0);
    return std::span<std::uint16_t>(tags_).subspan(
        static_cast<std::size_t>(y) * static_cast<std::size_t>(size_.w) + static_cast<std::size_t>(x0),
        static_cast<std::size_t>(size_.w - x0));
}

void LayerPlane::mark_dirty(render::Rect rect) noexcept {
    dirty_ = unite(dirty_, rect);
}

render::Rect LayerPlane::take_dirty() noexcept {
    const render::Rect d = dirty_;
    dirty_ = {};
    return d;
}

}  // namespace oa4::ui
