#pragma once
// Hover highlight of the box under the cursor (docs/spec/ui.md 2.6).
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "oa4/render/geometry.hpp"
#include "oa4/ui/canvas.hpp"
#include "oa4/ui/hit.hpp"

namespace oa4::ui {

// Style = (flags >> 12) & 3: 2 grey -> yellow, 1 XOR outline with the low flag byte, 0 and 3 index inversion.
[[nodiscard]] constexpr unsigned hover_style(std::uint16_t flags) noexcept {
    return (static_cast<unsigned>(flags) >> 12U) & 3U;
}

// Applies (or, applied a second time, removes) the effect of `flags` on `rect`. Pixels inside a `keep` rectangle stay
// as they are (#392: a drawn icon must not be inverted into the face colour).
void apply_hover(Canvas& canvas, render::Rect rect, std::uint16_t flags, bool restore,
                 const std::vector<render::Rect>& keep = {});

class HoverHighlight {
public:
    // Call with the entry under the cursor (or nullopt). Highlights entries with non-zero flags while the cursor is
    // visible; removes the old highlight when the cursor left the rectangle. The caller hides the software cursor
    // around this call.
    void update(Canvas& canvas, const std::optional<HitResult>& hit, bool cursor_visible);
    // Removes the highlight (before an event is reported and before any window is drawn).
    void clear(Canvas& canvas);
    // For code that repaints under a resting cursor: suspend() removes the highlight and returns whether there was
    // one; after repainting, resume(canvas, that) applies it again to the new pixels. Without this the highlight is
    // missing from the frame until the next poll (flicker).
    [[nodiscard]] bool suspend(Canvas& canvas);
    void resume(Canvas& canvas, bool was_active);
    // Rectangles the highlight leaves untouched. Change only between suspend() and resume() so apply and restore agree.
    void set_keep(std::vector<render::Rect> keep) { keep_ = std::move(keep); }
    [[nodiscard]] bool active() const noexcept { return active_; }
    [[nodiscard]] render::Rect rect() const noexcept { return rect_; }

private:
    bool active_ = false;
    render::Rect rect_{};
    std::uint16_t flags_ = 0;
    std::vector<render::Rect> keep_;
};

}  // namespace oa4::ui
