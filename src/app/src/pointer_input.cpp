#include "oa4/app/pointer_input.hpp"

#include <cmath>
#include <cstdint>

#include "oa4/app/game_app.hpp"

namespace oa4::app {

render::Point window_to_canvas(const PointerMapping& m, float x, float y) noexcept {
    const render::Point px{static_cast<std::int32_t>(std::floor(x)), static_cast<std::int32_t>(std::floor(y))};
    if (m.focus_view) {
        return render::focus_to_canvas(m.focus, *m.focus_view, px);
    }
    const render::Point canvas = render::clamp_to_logical(m.where, render::window_to_logical(m.where, px));
    return m.dialog_zoom ? render::dialog_zoom_to_source(*m.dialog_zoom, canvas) : canvas;
}

void wheel_event(GameApp& app, const PointerMapping& m, float dx, float dy, float x, float y, bool shift) {
    app.wheel(dx, dy, shift, window_to_canvas(m, x, y));
}

}  // namespace oa4::app
