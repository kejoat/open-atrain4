// Beenden: the confirmation window 13, a title bar and <OK> (ui.md 17). Esc or a right click cancels.
#include "factories.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/core/log.hpp"

namespace oa4::app::factory {
namespace {

constexpr std::uint32_t kQuitWindow = 13;
constexpr render::Size kQuitSize{192, 64};
constexpr std::uint16_t kOk = 1000;

class QuitWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        SystemServices* sys = ctx.system();
        if (sys == nullptr) {
            OA4_LOG_ERROR("app", "quit window: the app offers no System services; the game quits at once");
            return Step::close;
        }
        sys_ = sys;
        const render::Point at = sys->menu_window_position(entry_event, kQuitSize);
        sys->close_system_menu();
        set_hit_offset(at);
        draw_fmt(ctx, kQuitWindow, at);
        return Step::keep;
    }
    Step on_event(WindowContext& /*ctx*/, std::uint16_t code) override {
        if (code != kOk) {
            return Step::keep;
        }
        OA4_LOG_INFO("app", "quit confirmed");
        sys_->request_quit();
        return Step::close;
    }

    static constexpr std::uint16_t entry_event = 0xA7;

private:
    SystemServices* sys_ = nullptr;
};

}  // namespace

std::unique_ptr<GameWindow> quit(const WindowEntry& /*entry*/) {
    return std::make_unique<QuitWindow>();
}

}  // namespace oa4::app::factory
