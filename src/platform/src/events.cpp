#include "oa4/platform/events.hpp"

#include <SDL3/SDL_keyboard.h>

#include <format>
#include <string>
#include <type_traits>
#include <variant>

namespace oa4::platform {
namespace {

std::string_view kind_name(WindowEvent::Kind kind) {
    switch (kind) {
        case WindowEvent::Kind::resized:
            return "resized";
        case WindowEvent::Kind::focus_gained:
            return "focus gained";
        case WindowEvent::Kind::focus_lost:
            return "focus lost";
        case WindowEvent::Kind::minimized:
            return "minimized";
        case WindowEvent::Kind::restored:
            return "restored";
        case WindowEvent::Kind::mouse_entered:
            return "mouse entered";
        case WindowEvent::Kind::mouse_left:
            return "mouse left";
    }
    return "?";
}

}  // namespace

std::string describe(const Event& event) {
    return std::visit(
        [](const auto& e) -> std::string {
            using T = std::decay_t<decltype(e)>;
            if constexpr (std::is_same_v<T, QuitEvent>) {
                return "quit";
            } else if constexpr (std::is_same_v<T, KeyEvent>) {
                const char* name = SDL_GetKeyName(static_cast<SDL_Keycode>(e.keycode));
                return std::format("key {}{} sc={} key=0x{:x} '{}' mods=0x{:x}", e.down ? "down" : "up",
                                   e.repeat ? " (repeat)" : "", e.scancode, e.keycode, name != nullptr ? name : "",
                                   e.mods);
            } else if constexpr (std::is_same_v<T, TextInputEvent>) {
                return std::format("text '{}'", e.text);
            } else if constexpr (std::is_same_v<T, MouseMotionEvent>) {
                return std::format("mouse move ({:.1f}, {:.1f}) delta ({:.2f}, {:.2f})", e.x, e.y, e.dx, e.dy);
            } else if constexpr (std::is_same_v<T, MouseButtonEvent>) {
                return std::format("mouse button {} {} clicks={} at ({:.1f}, {:.1f})", static_cast<int>(e.button),
                                   e.down ? "down" : "up", e.clicks, e.x, e.y);
            } else if constexpr (std::is_same_v<T, MouseWheelEvent>) {
                return std::format("mouse wheel ({:.2f}, {:.2f}) at ({:.1f}, {:.1f})", e.dx, e.dy, e.x, e.y);
            } else {
                static_assert(std::is_same_v<T, WindowEvent>);
                if (e.kind == WindowEvent::Kind::resized) {
                    return std::format("window resized {}x{}", e.w, e.h);
                }
                return std::format("window {}", kind_name(e.kind));
            }
        },
        event);
}

}  // namespace oa4::platform
