#pragma once
// Input of the original's event poll (docs/spec/ui.md 4.2) on platform-independent events: the platform layer
// translates SDL events into KeyInput / mouse calls, this class turns them into the game's event codes.
#include <cstdint>
#include <deque>
#include <optional>
#include <span>

#include "oa4/render/geometry.hpp"
#include "oa4/ui/hit.hpp"

namespace oa4::ui {

// Event codes (spec 4.2, 4.3).
namespace event {
inline constexpr std::uint16_t escape = 0x1B;
inline constexpr std::uint16_t backspace = 8;
inline constexpr std::uint16_t trains = 0x80;      // Alt-1
inline constexpr std::uint16_t build = 0x82;       // Alt-2
inline constexpr std::uint16_t project = 0x83;     // Alt-3
inline constexpr std::uint16_t system = 0x88;      // Alt-S
inline constexpr std::uint16_t save_quick = 0x94;  // Ctrl-S
// Right Shift + arrow keys scroll the map.
inline constexpr std::uint16_t scroll_end = 0xD3;
inline constexpr std::uint16_t scroll_down = 0xD4;
inline constexpr std::uint16_t scroll_page_down = 0xD5;
inline constexpr std::uint16_t scroll_left = 0xD6;
inline constexpr std::uint16_t scroll_right = 0xD8;
inline constexpr std::uint16_t scroll_home = 0xD9;
inline constexpr std::uint16_t scroll_up = 0xDA;
inline constexpr std::uint16_t scroll_page_up = 0xDB;
}  // namespace event

enum class Key : std::uint8_t {
    character,  // `ch` holds the character
    enter,
    escape,
    backspace,
    insert,
    del,
    up,
    down,
    left,
    right,
    home,
    end,
    page_up,
    page_down,
    f1,        // remake keys (the in-game help, the diagnostics overlay; app/keymap.hpp): no effect in the poll
    f11,       // full screen (handled by the executable)
    function,  // F2..F10 and F12: `ch` holds the number (remake keys, rebindable; no effect in the poll)
    other,     // other keys: no effect
};

struct KeyInput {
    Key key = Key::other;
    char ch =
        0;  // Key::character: the base character (letters in lower case, as the key is labelled); Key::function: n
    bool shift_left = false;
    bool shift_right = false;
    bool ctrl = false;
    bool alt = false;
};

enum class Button : std::uint8_t { left, right };

struct PollArgs {
    std::int32_t dx = 0;  // offset added to kind-2 boxes and grids
    std::int32_t dy = 0;
    bool report_on_press = true;          // false: report while a button is held
    bool right_click_is_not_esc = false;  // bit 7 of the original's flags
    bool fast_forward = false;            // Alt/Ctrl shortcuts are off
    bool any_left_click = false;          // Modern turbo (#337): a left click outside every box reports 0xFFFF
    std::span<const HitTable* const> tables{};
};

struct PollResult {
    std::uint16_t code = 0;                   // event code, 0 = none
    std::optional<std::uint16_t> map_scroll;  // Right Shift + arrow: handled at once, the call returns 0
    std::optional<HitResult> hover;           // entry under the cursor (for the hover highlight)
    bool entry_report_inverted = false;       // the reported entry had flag bit 6
    bool enter = false;  // the event comes from the Enter key (a click at the mouse position; code may be 0)
};

// Mouse range for a canvas. Classic 640x480 keeps the original driver range (x 1..638, y 1..462, spec 4.1); larger
// canvases (widescreen) let the pointer's tip reach every pixel up to the last row and column (owner decisions
// 2026-12-05). The cursor picture is clipped at the canvas edge (SoftwareCursor). Rect fields: min x, min y, max x, max
// y.
[[nodiscard]] constexpr render::Rect mouse_range(render::Size canvas) noexcept {
    if (canvas.w <= 640 && canvas.h <= 480) {
        return {1, 1, 638, 462};
    }
    return {0, 0, canvas.w > 0 ? canvas.w - 1 : 0, canvas.h > 0 ? canvas.h - 1 : 0};
}

class InputRouter {
public:
    // The driver range of the original (spec 4.1): x 1..638, y 1..462.
    static constexpr render::Rect kDefaultRange{1, 1, 638, 462};

    void key(const KeyInput& input);
    // Absolute position in canvas pixels (clamped to the range).
    void mouse_move(render::Point position);
    void mouse_button(Button button, bool down);

    [[nodiscard]] render::Point position() const noexcept { return position_; }
    void set_position(render::Point position) noexcept { position_ = clamp(position); }
    void set_range(render::Rect range) noexcept { range_ = range; }
    [[nodiscard]] bool button_down() const noexcept { return left_down_ || right_down_; }
    // Left button state for widgets hit tables cannot express (slider drag): held now / pressed since the last poll.
    [[nodiscard]] bool left_down() const noexcept { return left_down_; }
    [[nodiscard]] bool left_pressed_pending() const noexcept { return left_presses_ > 0; }
    // Right button pressed since the last poll (tells a right click from the Esc key, which both report Esc).
    [[nodiscard]] bool right_pressed_pending() const noexcept { return right_presses_ > 0; }
    // A window used the pending right click itself (the build tools' removal, #117): it neither reports Esc at the
    // next poll nor while the button stays down.
    void consume_right_click() noexcept {
        right_presses_ = 0;
        right_down_ = false;
    }
    // Set by Enter, Esc, Space, Insert and Delete (the original's input flag); reading clears it.
    [[nodiscard]] bool take_input_flag() noexcept;

    // A key or button press is waiting (not consumed); discard_pending() drops them (a skippable animation, #407).
    [[nodiscard]] bool has_pending() const noexcept {
        return !keys_.empty() || left_presses_ > 0 || right_presses_ > 0;
    }
    void discard_pending() noexcept {
        keys_.clear();
        left_presses_ = 0;
        right_presses_ = 0;
    }

    // One poll like `ui_get_event`: at most one key is consumed per call.
    [[nodiscard]] PollResult poll(const PollArgs& args);
    // The oldest key not yet polled, unfiltered (the ACCRED form reads the keys itself); nullopt when there is none.
    [[nodiscard]] std::optional<KeyInput> take_key();
    // The oldest key not yet polled without taking it (a window that reads some keys itself, e.g. the arrows of a
    // drop-down list, leaves the others to poll); null when there is none.
    [[nodiscard]] const KeyInput* peek_key() const noexcept { return keys_.empty() ? nullptr : &keys_.front(); }
    // Forgets the button presses since the last poll (they were read with left_pressed_pending()).
    void clear_presses() noexcept {
        left_presses_ = 0;
        right_presses_ = 0;
    }

private:
    [[nodiscard]] render::Point clamp(render::Point p) const noexcept;
    void arrow_step(Key key) noexcept;

    std::deque<KeyInput> keys_;
    render::Point position_{420, 300};
    render::Rect range_ = kDefaultRange;
    std::uint32_t left_presses_ = 0;
    std::uint32_t right_presses_ = 0;
    bool left_down_ = false;
    bool right_down_ = false;
    bool input_flag_ = false;
};

}  // namespace oa4::ui
