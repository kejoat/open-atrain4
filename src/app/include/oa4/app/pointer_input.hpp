#pragma once
// How openA4 (main.cpp) hands mouse events to the game: the window pixel of an event (platform/events.hpp, already
// multiplied by the pixel density) becomes the canvas pixel under the pointer, and the wheel goes on to
// GameApp::wheel. Functions of the app library so the tests drive the same path as a real SDL event (#183).
#include <optional>

#include "oa4/render/dialog_zoom.hpp"
#include "oa4/render/focus_view.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/scaling.hpp"

namespace oa4::app {

class GameApp;

// Where the canvas is in the window this frame.
struct PointerMapping {
    render::Presentation where{};                   // the canvas in the window
    std::optional<render::FocusView> focus_view;    // a part of the canvas shown alone (GameApp::focus_view)
    render::FocusPresentation focus{};              // its presentation; used only with focus_view
    std::optional<render::DialogZoom> dialog_zoom;  // an enlarged dialog (larger text, #286): its pixels map back
};

// Window pixel -> canvas pixel, clamped to the canvas (to the shown part with a focus view; bars map to the edge).
[[nodiscard]] render::Point window_to_canvas(const PointerMapping& m, float x, float y) noexcept;

// SDL_EVENT_MOUSE_WHEEL: dx / dy in notches (dy > 0 = away from the user), x / y the pointer in window pixels.
void wheel_event(GameApp& app, const PointerMapping& m, float dx, float dy, float x, float y, bool shift);

}  // namespace oa4::app
