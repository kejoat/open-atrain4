#include "oa4/app/game_input.hpp"

#include <cmath>
#include <utility>

#include "game_ui.hpp"
#include "oa4/app/game_app.hpp"
#include "oa4/app/keymap.hpp"
#include "oa4/render/scaling.hpp"

namespace oa4::app {

namespace {

constexpr platform::Scancode kScancodeLeftAlt = 226;
constexpr platform::Scancode kScancodeRightAlt = 230;

std::optional<render::ScrollDir> arrow_direction(ui::Key key) {
    using render::ScrollDir;
    switch (key) {
        case ui::Key::up:
            return ScrollDir::up;
        case ui::Key::down:
            return ScrollDir::down;
        case ui::Key::left:
            return ScrollDir::left;
        case ui::Key::right:
            return ScrollDir::right;
        case ui::Key::home:
            return ScrollDir::up_left;
        case ui::Key::page_up:
            return ScrollDir::up_right;
        case ui::Key::end:
            return ScrollDir::down_left;
        case ui::Key::page_down:
            return ScrollDir::down_right;
        default:
            return std::nullopt;
    }
}

}  // namespace

InputEffects GameInput::handle(const platform::Event& event, const PointerMapping& mapping, InputGates gates) {
    using namespace platform;
    InputEffects out;
    if (std::holds_alternative<QuitEvent>(event)) {
        out.quit = true;
    } else if (const auto* k = std::get_if<KeyEvent>(&event)) {
        key(*k, gates, out);
    } else if (const auto* m = std::get_if<MouseMotionEvent>(&event)) {
        mouse_inside_ = true;
        raw_pointer_ = render::window_to_logical(
            mapping.where, {static_cast<std::int32_t>(std::floor(m->x)), static_cast<std::int32_t>(std::floor(m->y))});
        const render::Point p = window_to_canvas(mapping, m->x, m->y);
        app_.input().mouse_move(p);
        app_.drag_move(p);
    } else if (const auto* b = std::get_if<MouseButtonEvent>(&event)) {
        if (gates.ui_wants_mouse && b->down) {
            return out;
        }
        const render::Point p = window_to_canvas(mapping, b->x, b->y);
        if (b->button == MouseButton::middle) {
            if (b->down) {
                app_.drag_begin(p);
            } else {
                app_.drag_end();
            }
        } else if (b->button == MouseButton::left || b->button == MouseButton::right) {
            app_.input().mouse_move(p);
            app_.input().mouse_button(b->button == MouseButton::left ? ui::Button::left : ui::Button::right, b->down);
        }
    } else if (const auto* w = std::get_if<MouseWheelEvent>(&event)) {
        if (!gates.ui_wants_mouse) {
            wheel_event(app_, mapping, w->dx, w->dy, w->x, w->y, shift_left_ || shift_right_);
        }
    } else if (const auto* we = std::get_if<WindowEvent>(&event)) {
        if (we->kind == WindowEvent::Kind::focus_lost) {
            focused_ = false;
            // The key-up of a Shift released in another window never arrives.
            shift_left_ = shift_right_ = false;
            app_.set_shift_held(false);
            ctrl_left_ = ctrl_right_ = false;
            app_.set_ctrl_held(false);
            alt_left_ = alt_right_ = false;
            app_.set_alt_held(false);
        } else if (we->kind == WindowEvent::Kind::focus_gained) {
            focused_ = true;
        }
        if (we->kind == WindowEvent::Kind::mouse_left || we->kind == WindowEvent::Kind::focus_lost) {
            mouse_inside_ = false;
            app_.release_scroll_keys();
        } else if (we->kind == WindowEvent::Kind::mouse_entered) {
            mouse_inside_ = true;
        }
    }
    return out;
}

void GameInput::key(const platform::KeyEvent& key, InputGates gates, InputEffects& out) {
    if (key.scancode == viewer::kScancodeLeftCtrl || key.scancode == viewer::kScancodeRightCtrl) {
        // Only the held state is new (#120); the key goes on to the game as before (Ctrl-S and the like).
        (key.scancode == viewer::kScancodeLeftCtrl ? ctrl_left_ : ctrl_right_) = key.down;
        app_.set_ctrl_held(ctrl_left_ || ctrl_right_);
    }
    if (key.scancode == kScancodeLeftAlt || key.scancode == kScancodeRightAlt) {
        (key.scancode == kScancodeLeftAlt ? alt_left_ : alt_right_) = key.down;  // #210: Alt + wheel = level
        app_.set_alt_held(alt_left_ || alt_right_);
    }
    if (key.scancode == viewer::kScancodeLeftShift) {
        shift_left_ = key.down;
        app_.set_shift_held(shift_left_ || shift_right_);
        return;
    }
    if (key.scancode == viewer::kScancodeRightShift) {
        shift_right_ = key.down;
        app_.set_shift_held(shift_left_ || shift_right_);
        if (!key.down) {
            app_.release_scroll_keys();
        }
        return;
    }
    const ui::KeyInput input = viewer::translate_key(key, shift_left_, shift_right_);
    // #256 (Modern): the table's map arrows scroll the map; the keys are the player's own (#244). The original's
    // plain arrows move the pointer, so a Classic run (no ready map) passes them on as before.
    using render::ScrollDir;
    bool arrow_scroll = false;
    for (const auto& [action, dir] :
         {std::pair{KeyAction::map_arrow_up, ScrollDir::up}, std::pair{KeyAction::map_arrow_down, ScrollDir::down},
          std::pair{KeyAction::map_arrow_left, ScrollDir::left},
          std::pair{KeyAction::map_arrow_right, ScrollDir::right}}) {
        if (key_matches(action, input)) {
            arrow_scroll = app_.arrow_scroll(dir, key.down, key.repeat) || arrow_scroll;
        }
    }
    if (arrow_scroll) {
        return;  // the arrow scrolls the map instead of moving the pointer
    }
    if (const auto dir = arrow_direction(input.key); dir && !key.repeat) {
        app_.scroll_key_held(*dir, key.down && shift_right_);
    }
    if (!key.down) {
        return;
    }
    // The executable's own keys come from the key table too (keymap.hpp); F1 and H go on to the app (the help).
    const bool capturing = app_.key_capture_active();  // the keybindings window takes F11 and Ctrl+F1 as a key
    if (!capturing && key_matches(KeyAction::fullscreen, input)) {
        app_.toggle_fullscreen();  // stored; sync_display switches the window in the next frame
        return;
    }
    if (!capturing && key_matches(KeyAction::diagnostics, input)) {
        out.toggle_overlay = true;
        return;
    }
    if (!gates.ui_wants_keyboard) {
        app_.key(input);
    }
}

}  // namespace oa4::app
