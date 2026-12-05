#pragma once
// When the OS mouse cursor is shown. The game draws its own cursor on the canvas (as the original does), so the OS
// cursor must be hidden over the canvas, or the player sees two. It is shown wherever the game's cursor is not
// drawn: window borders and letterbox bars, other windows' focus, and over Dear ImGui overlays (F1, the map editor),
// which use the OS cursor.
#include "oa4/render/geometry.hpp"

namespace oa4::app {

struct CursorSituation {
    bool focused = true;        // the window has the input focus
    bool in_window = false;     // the pointer is inside the window (SDL enter / leave events)
    render::Point pointer{};    // window pixels (last known)
    render::Rect canvas{};      // where the canvas lies in the window (Presentation::dest)
    bool over_overlay = false;  // an ImGui window wants the mouse (WantCaptureMouse)
    bool relative = false;      // relative / raw mouse mode: SDL hides the cursor itself, the game draws its own
};

// True = show the OS cursor.
[[nodiscard]] constexpr bool system_cursor_visible(const CursorSituation& s) noexcept {
    if (s.relative) {
        return false;
    }
    if (!s.focused || !s.in_window || s.over_overlay) {
        return true;
    }
    const bool over_canvas = s.pointer.x >= s.canvas.x && s.pointer.y >= s.canvas.y &&
                             s.pointer.x < s.canvas.x + s.canvas.w && s.pointer.y < s.canvas.y + s.canvas.h;
    return !over_canvas;
}

}  // namespace oa4::app
