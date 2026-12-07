#pragma once
// Input and window events, translated from SDL events (Window::poll_event()). Coordinates are window pixels (already
// multiplied by the pixel density on high-DPI screens), so they can go straight into render::window_to_logical().
#include <cstdint>
#include <string>
#include <variant>

namespace oa4::platform {

// SDL keycodes (layout-dependent: what the key types) and scancodes (physical position, USB HID usage ids). The
// values are SDL's; a few named ones are below (checked against SDL at compile time in the platform module).
using Keycode = std::uint32_t;
using Scancode = std::uint32_t;

namespace keys {
inline constexpr Keycode escape = 0x1B;
inline constexpr Keycode enter = 0x0D;
inline constexpr Keycode space = 0x20;
inline constexpr Keycode f1 = 0x4000003A;
inline constexpr Keycode f11 = 0x40000044;
inline constexpr Keycode f_first = 0x4000003A;  // F1 .. F12 are consecutive
inline constexpr Keycode f_last = 0x40000045;
inline constexpr Keycode plus = 0x2B;    // '+' (own key on e.g. German layouts)
inline constexpr Keycode equals = 0x3D;  // '=' (Ctrl+'=' is Ctrl+Plus on US layouts)
inline constexpr Keycode minus = 0x2D;
inline constexpr Keycode keypad_plus = 0x40000057;
inline constexpr Keycode keypad_minus = 0x40000056;
inline constexpr Keycode keypad_0 = 0x40000062;
// Letters and digits are their lower-case ASCII code.
[[nodiscard]] constexpr Keycode ascii(char c) noexcept {
    return static_cast<Keycode>(static_cast<unsigned char>(c));
}
}  // namespace keys

// Modifier bits of KeyEvent::mods.
namespace mods {
inline constexpr std::uint16_t shift = 1U << 0U;
inline constexpr std::uint16_t ctrl = 1U << 1U;
inline constexpr std::uint16_t alt = 1U << 2U;
inline constexpr std::uint16_t gui = 1U << 3U;  // Windows / Command key
}  // namespace mods

enum class MouseButton : std::uint8_t { left = 1, middle = 2, right = 3, x1 = 4, x2 = 5 };

// Window closed or the OS asked the app to quit.
struct QuitEvent {};

struct KeyEvent {
    bool down = false;
    bool repeat = false;  // auto-repeat while held
    Scancode scancode = 0;
    Keycode keycode = 0;
    std::uint16_t mods = 0;
};

// Typed text (UTF-8); only while text input is enabled (Window::set_text_input).
struct TextInputEvent {
    std::string text;
};

struct MouseMotionEvent {
    float x = 0;  // absolute position, window pixels
    float y = 0;
    // Movement since the last event. In relative mode these are raw device counts without OS acceleration
    // (ADR 0007); otherwise window pixels.
    float dx = 0;
    float dy = 0;
};

struct MouseButtonEvent {
    bool down = false;
    MouseButton button = MouseButton::left;
    std::uint8_t clicks = 1;  // 2 = double click
    float x = 0;
    float y = 0;
};

struct MouseWheelEvent {
    float dx = 0;  // positive = right
    float dy = 0;  // positive = away from the user, independent of "natural scrolling"
    float x = 0;   // mouse position, window pixels
    float y = 0;
};

struct WindowEvent {
    enum class Kind : std::uint8_t {
        resized,
        focus_gained,
        focus_lost,
        minimized,
        restored,
        mouse_entered,
        mouse_left
    };
    Kind kind = Kind::resized;
    std::int32_t w = 0;  // resized: new drawable size in pixels
    std::int32_t h = 0;
};

using Event =
    std::variant<QuitEvent, KeyEvent, TextInputEvent, MouseMotionEvent, MouseButtonEvent, MouseWheelEvent, WindowEvent>;

// One-line description for TRACE logs, e.g. "key down sc=23 key=0x74 't' mods=0x0".
[[nodiscard]] std::string describe(const Event& event);

}  // namespace oa4::platform
