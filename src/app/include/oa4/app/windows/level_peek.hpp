#pragma once
// The EBENE window as a passive display (#210, Modern): Alt + wheel over the map steps the view level and shows the
// window in its normal place on the right without taking input; GameApp opens it and closes it again after a pause.
#include "oa4/app/windows/game_window.hpp"

namespace oa4::app {

class LevelPeek final : public GameWindow {
public:
    Step open(WindowContext& ctx) override;
    // Draws the title-bar number and the green column for `level` (0..15).
    void set_level(WindowContext& ctx, int level);
    // The map was repainted under the window: draws it again over the new map with a fresh saved background.
    void refresh(WindowContext& ctx);
    [[nodiscard]] bool modal() const noexcept override { return false; }

private:
    render::Point at_{};
    int level_ = 0;
};

}  // namespace oa4::app
