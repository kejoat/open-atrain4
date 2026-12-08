#include "oa4/ui/window_stack.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"

namespace oa4::ui {

bool BackgroundStack::save(const Canvas& canvas, std::int32_t id, std::int32_t x, std::int32_t y, std::int32_t w,
                           std::int32_t h) {
    const auto free_slot = std::ranges::find_if(slots_, [](const Slot& s) { return !s.used; });
    if (free_slot == slots_.end() || w <= 0 || h <= 0) {
        OA4_LOG_ERROR("ui", "background save failed: id={} rect={},{} {}x{} slots_used={}", id, x, y, w, h, used());
        return false;
    }
    const auto index = static_cast<std::size_t>(free_slot - slots_.begin());
    Slot& slot = *free_slot;
    slot.used = true;
    slot.id = id;
    slot.w = w;
    slot.h = h;
    slot.sequence = next_sequence_++;
    origin_x_[index] = x;
    origin_y_[index] = y;
    slot.pixels.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
    const render::Framebuffer8& fb = canvas.framebuffer();
    for (std::int32_t row = 0; row < h; ++row) {
        for (std::int32_t col = 0; col < w; ++col) {
            const render::Point p{x + col, y + row};
            if (p.x >= 0 && p.y >= 0 && p.x < fb.width() && p.y < fb.height()) {
                slot.pixels[static_cast<std::size_t>(row) * static_cast<std::size_t>(w) +
                            static_cast<std::size_t>(col)] = fb.at(p);
            }
        }
    }
    slot.tags.clear();
    if (const LayerPlane* plane = canvas.layers()) {
        slot.tags.assign(slot.pixels.size(), kNoTag);
        for (std::int32_t row = 0; row < h; ++row) {
            for (std::int32_t col = 0; col < w; ++col) {
                slot.tags[static_cast<std::size_t>(row) * static_cast<std::size_t>(w) + static_cast<std::size_t>(col)] =
                    plane->tag_at({x + col, y + row});
            }
        }
    }
    OA4_LOG_TRACE("ui", "background saved: id={} rect={},{} {}x{} slot={}", id, x, y, w, h, index);
    return true;
}

BackgroundStack::Slot* BackgroundStack::find(std::int32_t id) noexcept {
    const auto it = std::ranges::find_if(slots_, [id](const Slot& s) { return s.used && s.id == id; });
    return it == slots_.end() ? nullptr : &*it;
}

void BackgroundStack::paint(Canvas& canvas, const Slot& slot, std::int32_t x, std::int32_t y) {
    render::Framebuffer8& fb = canvas.framebuffer();
    for (std::int32_t row = 0; row < slot.h; ++row) {
        for (std::int32_t col = 0; col < slot.w; ++col) {
            fb.put({x + col, y + row}, slot.pixels[static_cast<std::size_t>(row) * static_cast<std::size_t>(slot.w) +
                                                   static_cast<std::size_t>(col)]);
        }
    }
    // The tags go back with the pixels (a window closed over the map shows the HD map again).
    if (LayerPlane* plane = canvas.layers(); plane != nullptr) {
        const bool saved = slot.tags.size() == slot.pixels.size();
        const std::int32_t c0 = std::max(0, -x);
        for (std::int32_t row = 0; row < slot.h; ++row) {
            const auto tags = plane->row_from(x + c0, y + row);
            for (std::int32_t col = c0; col < slot.w && static_cast<std::size_t>(col - c0) < tags.size(); ++col) {
                const std::size_t i =
                    static_cast<std::size_t>(row) * static_cast<std::size_t>(slot.w) + static_cast<std::size_t>(col);
                tags[static_cast<std::size_t>(col - c0)] = saved ? slot.tags[i] : kNoTag;
            }
        }
        plane->mark_dirty({x, y, slot.w, slot.h});
    }
}

bool BackgroundStack::restore(Canvas& canvas, std::int32_t id, std::int32_t x, std::int32_t y) {
    Slot* slot = find(id);
    if (slot == nullptr) {
        OA4_LOG_WARN("ui", "background restore: no slot with id={} (position {},{})", id, x, y);
        return false;
    }
    paint(canvas, *slot, x, y);
    slot->used = false;
    slot->pixels.clear();
    slot->tags.clear();
    return true;
}

bool BackgroundStack::discard(std::int32_t id) noexcept {
    Slot* slot = find(id);
    if (slot == nullptr) {
        return false;
    }
    slot->used = false;
    slot->pixels.clear();
    return true;
}

void BackgroundStack::restore_all(Canvas& canvas) {
    while (true) {
        std::size_t newest = kSlots;
        for (std::size_t i = 0; i < kSlots; ++i) {
            if (slots_[i].used && (newest == kSlots || slots_[i].sequence > slots_[newest].sequence)) {
                newest = i;
            }
        }
        if (newest == kSlots) {
            return;
        }
        paint(canvas, slots_[newest], origin_x_[newest], origin_y_[newest]);
        slots_[newest].used = false;
        slots_[newest].pixels.clear();
    }
}

std::size_t BackgroundStack::used() const noexcept {
    return static_cast<std::size_t>(std::ranges::count_if(slots_, [](const Slot& s) { return s.used; }));
}

render::Rect BackgroundStack::footprint_since(std::uint64_t sequence) const noexcept {
    std::int32_t x0 = 0;
    std::int32_t y0 = 0;
    std::int32_t x1 = 0;
    std::int32_t y1 = 0;
    bool any = false;
    for (std::size_t i = 0; i < kSlots; ++i) {
        const Slot& s = slots_[i];
        if (!s.used || s.sequence < sequence) {
            continue;
        }
        const std::int32_t sx = origin_x_[i];
        const std::int32_t sy = origin_y_[i];
        x0 = any ? std::min(x0, sx) : sx;
        y0 = any ? std::min(y0, sy) : sy;
        x1 = any ? std::max(x1, sx + s.w) : sx + s.w;
        y1 = any ? std::max(y1, sy + s.h) : sy + s.h;
        any = true;
    }
    return any ? render::Rect{x0, y0, x1 - x0, y1 - y0} : render::Rect{};
}

bool BackgroundStack::has(std::int32_t id) const noexcept {
    return std::ranges::any_of(slots_, [id](const Slot& s) { return s.used && s.id == id; });
}

}  // namespace oa4::ui
