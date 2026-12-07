#pragma once
// When the OS mouse cursor is shown. The game draws its own cursor on the canvas (as the original does), so the OS
// cursor must be hidden while the pointer is in the game window, or the player sees two. That includes the bars next
// to a 4:3 canvas (the title on a widescreen window): in Modern the game pointer moves over the bars too (#150,
// render/pointer_overlay.hpp), and a second, system pointer there looked like a bug (#94). It is shown wherever the
// game's cursor is not drawn: outside the window, other windows' focus, and over Dear ImGui overlays (Ctrl+F1, the map
// editor), which use the OS cursor.
namespace oa4::app {

struct CursorSituation {
    bool focused = true;        // the window has the input focus
    bool in_window = false;     // the pointer is inside the window (SDL enter / leave events)
    bool over_overlay = false;  // an ImGui window wants the mouse (WantCaptureMouse)
    bool relative = false;      // relative / raw mouse mode: SDL hides the cursor itself, the game draws its own
};

// True = show the OS cursor.
[[nodiscard]] constexpr bool system_cursor_visible(const CursorSituation& s) noexcept {
    if (s.relative) {
        return false;
    }
    return !s.focused || !s.in_window || s.over_overlay;
}

}  // namespace oa4::app
