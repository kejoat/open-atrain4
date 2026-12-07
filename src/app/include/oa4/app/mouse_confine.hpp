#pragma once
// "Keep the mouse inside the game window" (issue #178; Settings::mouse_confine, openA4.json "mouse_confine"): the
// decision when the pointer is grabbed, behind a thin seam so tests need no window. A host setting: it changes no game
// rule, so Classic honours it too. Released on focus loss, while a native file or system dialog is open and while
// Ctrl+Alt is held; grabbed again when those end. Exclusive fullscreen needs no grab (the OS keeps the pointer there);
// borderless and windowed modes use it.
#include "oa4/core/log.hpp"

namespace oa4::app {

// What the platform does (platform::Window::set_mouse_grab); false = the platform refused.
class MouseGrabber {
public:
    MouseGrabber() = default;
    MouseGrabber(const MouseGrabber&) = delete;
    MouseGrabber& operator=(const MouseGrabber&) = delete;
    MouseGrabber(MouseGrabber&&) = delete;
    MouseGrabber& operator=(MouseGrabber&&) = delete;
    virtual ~MouseGrabber() = default;
    virtual bool set_grab(bool grab) = 0;
};

struct ConfineSituation {
    bool wanted = false;                // the setting
    bool focused = true;                // the window has the input focus
    bool dialog_open = false;           // a native file / system dialog is open
    bool ctrl_alt_held = false;         // the player's way to free the pointer for a moment
    bool exclusive_fullscreen = false;  // the OS confines the pointer already
};

[[nodiscard]] constexpr bool confine_active(const ConfineSituation& s) noexcept {
    return s.wanted && s.focused && !s.dialog_open && !s.ctrl_alt_held && !s.exclusive_fullscreen;
}

class MouseConfine {
public:
    explicit MouseConfine(MouseGrabber& grabber) noexcept : grabber_(grabber) {}
    MouseConfine(const MouseConfine&) = delete;
    MouseConfine& operator=(const MouseConfine&) = delete;
    ~MouseConfine() { update({}); }  // leaves the pointer free

    // Call every frame; talks to the platform only when the wish changes (a refused call is not retried every frame).
    void update(const ConfineSituation& s) {
        const bool want = confine_active(s);
        if (want == wish_) {
            return;
        }
        wish_ = want;
        if (grabber_.set_grab(want)) {
            grabbed_ = want;
            OA4_LOG_DEBUG("app", "mouse confine {} (setting {}, focused {}, dialog {}, Ctrl+Alt {})",
                          want ? "on" : "off", s.wanted, s.focused, s.dialog_open, s.ctrl_alt_held);
        } else {
            OA4_LOG_WARN("app", "mouse confine {} refused by the platform", want ? "on" : "off");
        }
    }
    [[nodiscard]] bool grabbed() const noexcept { return grabbed_; }

private:
    MouseGrabber& grabber_;
    bool wish_ = false;
    bool grabbed_ = false;
};

}  // namespace oa4::app
