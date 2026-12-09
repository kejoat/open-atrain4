// Spieltakt, window 10: GESCHWINDIGKEIT with the slider LANGSAM ... SCHNELL (ui.md 17). The records draw the frame,
// the two arrow buttons and the labels; the slider is drawn by code like in the original: 41 cells of 3 x 17 pixels
// 4 apart between the arrows, tick marks below, the chosen cell black. Cell c sets the speed 2 c (main-loop.md "Game
// speed"; the grid events are 0x100 + c). Modern (#216): a click between two cells takes the nearer one and a held
// left button drags the value (sysui::DotSlider / SliderDrag, shared with the Optionen volumes).
#include <algorithm>
#include <optional>

#include "factories.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/core/log.hpp"
#include "system_widgets.hpp"

namespace oa4::app::factory {
namespace {

constexpr std::uint32_t kSpeedWindow = 10;
constexpr render::Size kSpeedSize{240, 64};
constexpr std::uint16_t kSlower = 1000;
constexpr std::uint16_t kFaster = 1001;
constexpr std::uint16_t kCellFirst = 0x100;
constexpr int kCells = 41;
constexpr std::int32_t kCellX = 38;
constexpr std::int32_t kCellY = 28;
constexpr std::int32_t kCellW = 3;
constexpr std::int32_t kCellPitch = 4;
constexpr std::int32_t kCellH = 17;
constexpr std::uint8_t kCellFill = 0x0B;
constexpr std::uint8_t kKnob = 0xBB;
constexpr std::uint8_t kKnobStopped = 0xCC;  // the capture at speed 0 shows the chosen cell in 0xCC (hypothesis)

constexpr sysui::DotSlider kSlider{
    .x = kCellX, .y = kCellY, .cells = kCells, .cell_w = kCellW, .pitch = kCellPitch, .cell_h = kCellH};

class SpeedWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        sys_ = ctx.system();
        if (sys_ == nullptr) {
            OA4_LOG_ERROR("app", "speed window: the app offers no System services");
            return Step::close;
        }
        at_ = sys_->menu_window_position(0xA5, kSpeedSize);
        sys_->cover_system_menu();
        set_hit_offset(at_);
        draw_fmt(ctx, kSpeedWindow, at_);
        modern_ = !sys_->settings().extras.classic_canvas;
        add_hit_table({kSlider.grid(ui::kHitGridMin, modern_), ui::HitEntry{}});
        draw_slider(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        int speed = sys_->settings().speed;
        if (code == kSlower || code == kFaster) {
            speed += code == kFaster ? 2 : -2;
        } else if (code >= kCellFirst && code < kCellFirst + kCells) {
            speed = 2 * (code - kCellFirst);
            if (modern_) {
                drag_.start(0);  // on_poll follows the held button
            }
        } else {
            return Step::keep;
        }
        set_speed(ctx, speed);
        return Step::keep;
    }

    // Remake extra (#183): the wheel over the window steps the slider one cell per notch (> 0 = up = faster), like
    // the arrows. The DOS original has no wheel, so Classic ignores it.
    Step on_wheel(WindowContext& ctx, int notches, render::Point at) override {
        const bool over = at.x >= at_.x && at.x < at_.x + kSpeedSize.w && at.y >= at_.y && at.y < at_.y + kSpeedSize.h;
        if (notches == 0 || !over || sys_->settings().extras.classic_canvas) {
            return Step::keep;
        }
        set_speed(ctx, sys_->settings().speed + 2 * notches);  // the app clamps to 0..80
        return Step::keep;
    }

    // Modern (#216): while the button stays down after a press on the slider, the speed follows the mouse's column.
    void on_poll(WindowContext& ctx) override {
        update_hot(ctx);
        if (const std::optional<int> cell = drag_.follow(ctx.desktop().input(), kSlider, at_.x)) {
            if (2 * *cell != sys_->settings().speed) {
                OA4_LOG_TRACE("app", "speed window: drag to cell {}", *cell);
                set_speed(ctx, 2 * *cell);
            }
        }
    }

private:
    // #405: like the original, the cell under the pointer is drawn yellow; the chosen cell stays black (also while
    // hovered or dragged). Classic: the cell's own pixels only; Modern: the nearest cell (the same as the click).
    void update_hot(WindowContext& ctx) {
        const ui::InputRouter& in = ctx.desktop().input();
        const std::int32_t px = in.position().x - at_.x;
        const std::int32_t py = in.position().y - at_.y;
        int hot = -1;
        if (modern_ ? kSlider.contains(px, py) : px >= kCellX && py >= kCellY && py < kCellY + kCellH &&
                                                     (px - kCellX) % kCellPitch < kCellW) {
            hot = modern_ ? kSlider.cell_at(px) : (px - kCellX) / kCellPitch;
        }
        if (hot >= kCells) {
            hot = -1;
        }
        if (hot != hot_) {
            hot_ = hot;
            redraw(ctx);
        }
    }

    void set_speed(WindowContext& ctx, int speed) {
        sys_->set_speed(speed);
        sys_->settings_changed();
        redraw(ctx);
    }

    void redraw(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        desk.fmt().draw(desk.canvas(), kSpeedWindow, at_.x, at_.y, sysui::window_options(ctx));
        draw_slider(ctx);
    }

    void draw_slider(WindowContext& ctx) {
        ui::Canvas& c = ctx.desktop().canvas();
        const int speed = std::clamp(sys_->settings().speed, 0, 2 * (kCells - 1));
        const int chosen = speed / 2;
        const std::uint8_t knob = speed == 0 ? kKnobStopped : kKnob;
        for (int i = 0; i < kCells; ++i) {
            const std::int32_t x = at_.x + kCellX + kCellPitch * i;
            const bool on = i == chosen;
            const std::uint8_t fill = on ? knob : i == hot_ ? sysui::kSliderHot : kCellFill;
            c.box(x, at_.y + kCellY, x + kCellW - 1, at_.y + kCellY + kCellH - 1, fill);
            // Tick under the middle of the cell: 2 px, 3 px every fifth; the chosen one is a black pole.
            const std::int32_t tick_rows = on || i % 5 == 0 ? 3 : 2;
            c.box(x + 1, at_.y + 47, x + 1, at_.y + 46 + tick_rows, on ? knob : kCellFill);
        }
    }

    SystemServices* sys_ = nullptr;
    render::Point at_{};
    bool modern_ = false;  // not the Classic canvas: the nearest-cell grid and the drag (#216)
    int hot_ = -1;         // the cell under the pointer, -1 none (#405)
    sysui::SliderDrag drag_;
};

}  // namespace

std::unique_ptr<GameWindow> speed(const WindowEntry& /*entry*/) {
    return std::make_unique<SpeedWindow>();
}

}  // namespace oa4::app::factory
