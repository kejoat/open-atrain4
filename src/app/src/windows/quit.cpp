// Beenden: the confirmation window 13, a title bar and <OK> (ui.md 17). Esc or a right click cancels.
// Remake extra: in a running game a strip under the window (same style as the Spielinfo strip) offers HAUPTMENUE,
// which ends the game and shows the title screen. A game changed since the last save asks with a second click.
#include <algorithm>

#include "factories.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/core/log.hpp"
#include "system_widgets.hpp"

namespace oa4::app::factory {
namespace {

constexpr std::uint32_t kQuitWindow = 13;
constexpr render::Size kQuitSize{192, 64};
constexpr std::uint16_t kOk = 1000;
constexpr std::uint16_t kMainMenu = 1001;

constexpr std::int32_t kStripId = 206;  // background-stack key (A4.FMT ids are < 100)
constexpr std::int32_t kStripH = 30;
constexpr render::Rect kButton{8, 6, 175, 18};
constexpr std::uint8_t kBody = 0x0F;
constexpr std::uint8_t kHatchLine = 0x0B;
constexpr std::uint8_t kWhite = 0xBF;
constexpr std::uint8_t kInk = 0xBB;
constexpr std::uint8_t kYellow = 0xB7;

class QuitWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        SystemServices* sys = ctx.system();
        if (sys == nullptr) {
            OA4_LOG_ERROR("app", "quit window: the app offers no System services; the game quits at once");
            return Step::close;
        }
        sys_ = sys;
        render::Point at = sys->menu_window_position(entry_event, kQuitSize);
        const bool strip = ctx.session() != nullptr;
        if (strip) {  // keep the strip on the screen
            at.y = std::min(at.y, ctx.desktop().canvas().framebuffer().height() - kQuitSize.h - kStripH);
        }
        at_ = at;
        sys->cover_system_menu();
        set_hit_offset(at);
        draw_fmt(ctx, kQuitWindow, at);
        if (strip) {
            has_strip_ = true;
            draw_strip(ctx);
            add_hit_table(
                {ui::make_box(ui::kHitOffset, kMainMenu, kButton.x, kQuitSize.h + kButton.y, kButton.x + kButton.w - 1,
                              kQuitSize.h + kButton.y + kButton.h - 1, ui::kFlagHoverGrey),
                 ui::HitEntry{}});
        }
        return Step::keep;
    }
    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        if (code == kOk) {
            OA4_LOG_INFO("app", "quit confirmed");
            sys_->request_quit();
            return Step::close;
        }
        if (code != kMainMenu || !has_strip_) {
            return Step::keep;
        }
        if (!asked_ && sys_->game_unsaved()) {
            asked_ = true;
            OA4_LOG_INFO("app", "main menu: the game is unsaved, asking once more");
            draw_strip(ctx);
            return Step::keep;
        }
        OA4_LOG_INFO("app", "main menu confirmed");
        sys_->return_to_main_menu();
        return Step::close;
    }
    void close(WindowContext& ctx) override {
        close_fmt_windows(ctx);
        if (strip_saved_) {
            ctx.desktop().stack().restore(ctx.desktop().canvas(), kStripId, at_.x, at_.y + kQuitSize.h);
            strip_saved_ = false;
        }
    }

    static constexpr std::uint16_t entry_event = 0xA7;

private:
    void draw_strip(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        ui::Canvas& canvas = desk.canvas();
        const ui::CursorPause pause(desk);
        desk.hover().clear(canvas);
        const std::int32_t x = at_.x;
        const std::int32_t y = at_.y + kQuitSize.h;
        if (!strip_saved_) {
            desk.stack().save(canvas, kStripId, x, y, kQuitSize.w, kStripH);
            strip_saved_ = true;
        }
        canvas.box(x, y, x + kQuitSize.w - 1, y + kStripH - 1, kBody);
        canvas.outline(x, y, x + kQuitSize.w - 1, y + kStripH - 1, kInk);
        const ui::FmtFonts& fonts = desk.resources().fonts;
        if (fonts.asc16l == nullptr) {
            return;
        }
        const std::string label = text(asked_ ? Text::main_menu_unsaved : Text::main_menu, ctx.language());
        const std::int32_t bx = x + kButton.x;
        const std::int32_t by = y + kButton.y;
        canvas.box(bx, by, bx + kButton.w - 1, by + kButton.h - 1, asked_ ? kYellow : kHatchLine);
        canvas.outline(bx, by, bx + kButton.w - 1, by + kButton.h - 1, asked_ ? kYellow : kHatchLine);
        const std::int32_t width = 8 * static_cast<std::int32_t>(label.size());
        ui::draw_text16(canvas, *fonts.asc16l, label, bx + std::max(1, (kButton.w - width) / 2),
                        by + (kButton.h - 16) / 2 + 1, asked_ ? kInk : kWhite);
    }

    SystemServices* sys_ = nullptr;
    render::Point at_{};
    bool has_strip_ = false;
    bool strip_saved_ = false;
    bool asked_ = false;
};

}  // namespace

std::unique_ptr<GameWindow> quit(const WindowEntry& /*entry*/) {
    return std::make_unique<QuitWindow>();
}

}  // namespace oa4::app::factory
