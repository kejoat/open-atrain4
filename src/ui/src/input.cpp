#include "oa4/ui/input.hpp"

#include <algorithm>
#include <array>

#include "oa4/core/log.hpp"

namespace oa4::ui {
namespace {

bool is_arrow(Key k) noexcept {
    switch (k) {
        case Key::up:
        case Key::down:
        case Key::left:
        case Key::right:
        case Key::home:
        case Key::end:
        case Key::page_up:
        case Key::page_down:
            return true;
        default:
            return false;
    }
}

std::uint16_t scroll_code(Key k) noexcept {
    switch (k) {
        case Key::end:
            return event::scroll_end;
        case Key::down:
            return event::scroll_down;
        case Key::page_down:
            return event::scroll_page_down;
        case Key::left:
            return event::scroll_left;
        case Key::right:
            return event::scroll_right;
        case Key::home:
            return event::scroll_home;
        case Key::up:
            return event::scroll_up;
        default:
            return event::scroll_page_up;  // page_up
    }
}

// Alt-1..Alt-9, Alt-S and Ctrl-S (spec 4.2 item 6); 0 = none.
std::uint16_t shortcut_code(const KeyInput& k) noexcept {
    if (k.key != Key::character) {
        return 0;
    }
    if (k.alt && !k.ctrl) {
        switch (k.ch) {
            case '1':
                return event::trains;
            case '2':
                return event::build;
            case '3':
                return event::project;
            case '4':
            case '5':
            case '6':
            case '7':
            case '8':
            case '9':
                return static_cast<std::uint16_t>(0x89 + (k.ch - '4'));
            case 's':
                return event::system;
            default:
                return 0;
        }
    }
    if (k.ctrl && !k.alt && k.ch == 's') {
        return event::save_quick;
    }
    return 0;
}

}  // namespace

render::Point InputRouter::clamp(render::Point p) const noexcept {
    return {std::clamp(p.x, range_.x, range_.w), std::clamp(p.y, range_.y, range_.h)};
}

void InputRouter::key(const KeyInput& input) {
    keys_.push_back(input);
}

void InputRouter::mouse_move(render::Point position) {
    position_ = clamp(position);
}

void InputRouter::mouse_button(Button button, bool down) {
    if (button == Button::left) {
        left_down_ = down;
        if (down) {
            ++left_presses_;
        }
    } else {
        right_down_ = down;
        if (down) {
            ++right_presses_;
        }
    }
}

bool InputRouter::take_input_flag() noexcept {
    const bool v = input_flag_;
    input_flag_ = false;
    return v;
}

void InputRouter::arrow_step(Key key) noexcept {
    // Spec 4.2 item 4: up while y > 3, down while y < 469, left while x > 3; the right step tests y < 629 (a bug of
    // the original, kept) and the driver range clamps the result.
    render::Point p = position_;
    const bool up = key == Key::up || key == Key::home || key == Key::page_up;
    const bool down = key == Key::down || key == Key::end || key == Key::page_down;
    const bool left = key == Key::left || key == Key::home || key == Key::end;
    const bool right = key == Key::right || key == Key::page_up || key == Key::page_down;
    if (up && p.y > 3) {
        p.y -= 8;
    }
    if (down && p.y < 469) {
        p.y += 8;
    }
    if (left && p.x > 3) {
        p.x -= 8;
    }
    if (right && p.y < 629) {
        p.x += 8;
    }
    position_ = clamp(p);
}

std::optional<KeyInput> InputRouter::take_key() {
    if (keys_.empty()) {
        return std::nullopt;
    }
    const KeyInput k = keys_.front();
    keys_.pop_front();
    return k;
}

PollResult InputRouter::poll(const PollArgs& args) {
    PollResult result;
    bool key_click = false;

    if (!keys_.empty()) {
        const KeyInput k = keys_.front();
        keys_.pop_front();
        const bool plain = !k.shift_left && !k.shift_right && !k.ctrl && !k.alt;
        if (const std::uint16_t code = args.fast_forward ? std::uint16_t{0} : shortcut_code(k); code != 0) {
            result.code = code;
            return result;
        }
        if (is_arrow(k.key)) {
            if (plain) {
                arrow_step(k.key);
            } else if (k.shift_right && !k.shift_left && !k.ctrl && !k.alt) {
                result.map_scroll = scroll_code(k.key);
                return result;
            }
        } else if (plain && k.key == Key::enter) {
            input_flag_ = true;
            key_click = true;
            result.enter = true;
        } else if (plain && k.key == Key::insert) {
            input_flag_ = true;
            key_click = true;
        } else if (plain && (k.key == Key::escape || k.key == Key::del)) {
            input_flag_ = true;
            result.code = event::escape;
            return result;
        } else if (plain && k.key == Key::backspace) {
            result.code = event::backspace;
            return result;
        } else if (k.key == Key::character && k.ch == 'r' && (k.shift_left || k.shift_right) && !k.ctrl && !k.alt) {
            result.code = 'R';  // Shift+R: the tools' variant key backwards (#115); text input upper-cases anyway
            return result;
        } else if (plain && k.key == Key::character) {
            const auto c = static_cast<std::uint8_t>(k.ch);
            if (c >= 0x20 && c <= 0x7A) {
                if (c == 0x20) {
                    input_flag_ = true;
                }
                result.code = c;
                return result;
            }
        }
    }

    const bool left_pressed = left_presses_ > 0 || key_click;
    const bool right_pressed = right_presses_ > 0;
    left_presses_ = 0;
    right_presses_ = 0;

    const std::array<const HitTable*, 1> none{nullptr};
    const std::span<const HitTable* const> tables =
        args.tables.empty() ? std::span<const HitTable* const>{none} : args.tables;
    result.hover = hit_test(tables, position_, {args.dx, args.dy});

    // Right click is cancel, unless the caller asked for it as a normal button; the left button wins when both
    // were pressed.
    const bool right_is_esc = !args.right_click_is_not_esc;
    if (right_pressed && !left_pressed && right_is_esc) {
        result.code = event::escape;
        return result;
    }
    // Flag bit 6 of the entry flips the report mode for that entry.
    const bool invert = result.hover && (result.hover->flags & kFlagReportInverted) != 0;
    const bool on_press = args.report_on_press != invert;
    const bool pressed = left_pressed || right_pressed;
    const bool held = left_down_ || right_down_ || key_click;
    if (on_press ? pressed : held) {
        if (right_down_ && !left_down_ && !left_pressed && !on_press && right_is_esc) {
            result.code = event::escape;
        } else {
            result.code = result.hover ? static_cast<std::uint16_t>(result.hover->id) : std::uint16_t{0};
            result.entry_report_inverted = invert;
        }
    }
    if (result.code == 0 && args.any_left_click && left_pressed) {
        result.code = 0xFFFF;  // no box hit: still a click, wherever the (hidden) pointer is
    }
    if (result.code != 0) {
        OA4_LOG_TRACE("ui", "event {:#x} at {},{} (press mode {})", result.code, position_.x, position_.y, on_press);
    }
    return result;
}

}  // namespace oa4::ui
