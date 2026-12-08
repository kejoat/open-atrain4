#pragma once
// The game's reaction to one platform event (key, mouse, wheel, focus): what openA4 (main.cpp) does with every event
// SDL delivers, and what `--game-script` (game_script.hpp) injects, so a script tests the real input handling (#252).
// The held modifier keys, the focus and the pointer state live here; the window decides only what it keeps for
// itself (the F1 overlay's mouse and keyboard, InputGates).
#include <optional>

#include "oa4/app/pointer_input.hpp"
#include "oa4/platform/events.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::app {

class GameApp;

struct InputGates {
    bool ui_wants_mouse = false;     // the debug overlay has the mouse
    bool ui_wants_keyboard = false;  // ... and the keyboard
};

// What the caller has to do after an event.
struct InputEffects {
    bool quit = false;            // the window was closed
    bool toggle_overlay = false;  // Ctrl+F1 (the key table's diagnostics key)
};

class GameInput {
public:
    explicit GameInput(GameApp& app) noexcept : app_(app) {}

    InputEffects handle(const platform::Event& event, const PointerMapping& mapping, InputGates gates);

    [[nodiscard]] bool focused() const noexcept { return focused_; }
    // The pointer is over the canvas (edge scrolling, the system cursor).
    [[nodiscard]] bool mouse_inside() const noexcept { return mouse_inside_; }
    // Canvas point of the last mouse move, not clamped (the title's free pointer).
    [[nodiscard]] const std::optional<render::Point>& raw_pointer() const noexcept { return raw_pointer_; }
    [[nodiscard]] bool ctrl_alt_held() const noexcept {
        return (ctrl_left_ || ctrl_right_) && (alt_left_ || alt_right_);
    }

private:
    void key(const platform::KeyEvent& key, InputGates gates, InputEffects& out);

    GameApp& app_;
    std::optional<render::Point> raw_pointer_;
    bool mouse_inside_ = false;
    bool focused_ = true;
    bool shift_left_ = false;
    bool shift_right_ = false;
    bool ctrl_left_ = false;
    bool ctrl_right_ = false;
    bool alt_left_ = false;
    bool alt_right_ = false;
};

}  // namespace oa4::app
