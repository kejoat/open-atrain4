#include "oa4/ui/hover.hpp"

namespace oa4::ui {

void apply_hover(Canvas& canvas, render::Rect rect, std::uint16_t flags, bool restore,
                 const std::vector<render::Rect>& keep) {
    render::Framebuffer8& fb = canvas.framebuffer();
    const unsigned style = hover_style(flags);
    const auto touch = [&](std::int32_t x, std::int32_t y) {
        if (x < 0 || y < 0 || x >= fb.width() || y >= fb.height()) {
            return;
        }
        for (const render::Rect& k : keep) {
            if (k.contains({x, y})) {
                return;
            }
        }
        const std::uint8_t v = fb.at({x, y});
        if (style == 2) {
            // Swapped colours restore: 0x0B <-> 0xB7 only.
            const std::uint8_t from = restore ? std::uint8_t{0xB7} : std::uint8_t{0x0B};
            if (v == from) {
                fb.put({x, y}, restore ? std::uint8_t{0x0B} : std::uint8_t{0xB7});
            }
        } else if (style == 1) {
            fb.put({x, y}, static_cast<std::uint8_t>(v ^ static_cast<std::uint8_t>(flags & 0xFFU)));
        } else {
            fb.put({x, y}, static_cast<std::uint8_t>(255U - v));
        }
    };
    if (style == 1) {  // outline only (self-inverse, so restore is the same operation)
        for (std::int32_t x = rect.x; x < rect.x + rect.w; ++x) {
            touch(x, rect.y);
            if (rect.h > 1) {
                touch(x, rect.y + rect.h - 1);
            }
        }
        for (std::int32_t y = rect.y + 1; y < rect.y + rect.h - 1; ++y) {
            touch(rect.x, y);
            if (rect.w > 1) {
                touch(rect.x + rect.w - 1, y);
            }
        }
        return;
    }
    for (std::int32_t y = rect.y; y < rect.y + rect.h; ++y) {
        for (std::int32_t x = rect.x; x < rect.x + rect.w; ++x) {
            touch(x, y);
        }
    }
}

void HoverHighlight::update(Canvas& canvas, const std::optional<HitResult>& hit, bool cursor_visible) {
    const bool wanted = cursor_visible && hit && hit->flags != 0;
    if (active_ && wanted && rect_ == hit->rect && flags_ == hit->flags) {
        return;
    }
    clear(canvas);
    if (wanted) {
        rect_ = hit->rect;
        flags_ = hit->flags;
        apply_hover(canvas, rect_, flags_, false, keep_);
        active_ = true;
    }
}

bool HoverHighlight::suspend(Canvas& canvas) {
    const bool was = active_;
    clear(canvas);
    return was;
}

void HoverHighlight::resume(Canvas& canvas, bool was_active) {
    if (was_active && !active_) {
        apply_hover(canvas, rect_, flags_, false, keep_);
        active_ = true;
    }
}

void HoverHighlight::clear(Canvas& canvas) {
    if (active_) {
        apply_hover(canvas, rect_, flags_, true, keep_);
        active_ = false;
    }
}

}  // namespace oa4::ui
