// BMP export: window 29 (file name, BESTAETIGEN, ABBRECHEN) and the error banners 59 and 92 (ui.md 8.1, 17). The name
// field is a button that opens the text input (window 19). What the original writes into the file is package G11's.
#include "oa4/app/windows/bmp_export.hpp"

#include <optional>

#include "factories.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/app/windows/text_input.hpp"
#include "oa4/core/log.hpp"
#include "system_widgets.hpp"

namespace oa4::app {
namespace {

constexpr std::uint32_t kExportWindow = 29;
constexpr render::Size kExportSize{153, 80};
constexpr render::Size kBannerSize59{520, 40};
constexpr render::Size kBannerSize92{432, 40};
constexpr std::uint16_t kNameField = 1000;
constexpr std::uint16_t kConfirm = 1001;
constexpr std::uint16_t kCancel = 1002;
constexpr std::size_t kMaxName = 8;  // DOS file name

std::optional<BmpExportRequest>& pending() {
    static std::optional<BmpExportRequest> request;
    return request;
}

class ExportWindow final : public GameWindow {
public:
    explicit ExportWindow(BmpExportRequest request) : request_(std::move(request)), name_(request_.name) {}

    Step open(WindowContext& ctx) override {
        SystemServices* sys = ctx.system();
        at_ = sys != nullptr ? sys->menu_window_position(0, kExportSize) : render::Point{244, 200};
        set_hit_offset(at_);
        draw_fmt(ctx, kExportWindow, at_);
        draw_name(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        switch (code) {
            case kNameField: {
                SystemServices* sys = ctx.system();
                const render::Point where =
                    sys != nullptr ? sys->menu_window_position(0, {240, 136}) : render::Point{200, 172};
                request_text_input(
                    {.at = where, .text = name_, .max_length = kMaxName, .on_accept = [this](const std::string& s) {
                         name_ = s;
                         renamed_ = true;
                     }});
                ctx.open_window("text_input");
                return Step::keep;
            }
            case kConfirm: {
                OA4_LOG_INFO("app", "BMP export to '{}.BMP'", name_);
                const bool ok = request_.write && request_.write(name_);
                if (!ok) {
                    OA4_LOG_WARN("app", "BMP export to '{}.BMP' failed", name_);
                    failed_ = ctx.open_window("bmp_write_error");
                }
                return failed_ ? Step::keep : Step::close;
            }
            case kCancel:
                return Step::close;
            default:
                return Step::keep;
        }
    }

    Step on_resume(WindowContext& ctx) override {
        refresh(ctx);
        return failed_ ? Step::close : Step::keep;  // the error banner was read: done
    }

private:
    // The text input closed over us: show the new name.
    void refresh(WindowContext& ctx) {
        if (renamed_) {
            renamed_ = false;
            ui::Desktop& desk = ctx.desktop();
            const ui::CursorPause pause(desk);
            desk.hover().clear(desk.canvas());
            desk.fmt().draw(desk.canvas(), kExportWindow, at_.x, at_.y, sysui::window_options(ctx));
            draw_name(ctx);
        }
    }

    void draw_name(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::FmtFonts& fonts = desk.resources().fonts;
        if (fonts.asc16l != nullptr) {
            ui::draw_text16(desk.canvas(), *fonts.asc16l, name_, at_.x + 60 + 4, at_.y + 10 + 3, ui::colour::black);
        }
    }

    BmpExportRequest request_;
    std::string name_;
    bool renamed_ = false;
    bool failed_ = false;
    render::Point at_{};
};

// An error banner: any key or click closes it.
class ErrorBanner final : public GameWindow {
public:
    ErrorBanner(std::uint32_t id, render::Size size) : id_(id), size_(size) {}
    Step open(WindowContext& ctx) override {
        SystemServices* sys = ctx.system();
        const render::Point at = sys != nullptr ? sys->menu_window_position(0, size_) : render::Point{0, 220};
        set_hit_offset(at);
        draw_fmt(ctx, id_, at);
        add_hit_table(sysui::whole_screen(ctx));
        return Step::keep;
    }
    [[nodiscard]] CloseRule close_rule() const noexcept override { return CloseRule::any_event; }

private:
    std::uint32_t id_;
    render::Size size_;
};

}  // namespace

void request_bmp_export(BmpExportRequest request) {
    pending() = std::move(request);
}

namespace factory {

std::unique_ptr<GameWindow> bmp_export(const WindowEntry& entry) {
    if (entry.fmt_id == 59) {
        return std::make_unique<ErrorBanner>(59, kBannerSize59);
    }
    if (entry.fmt_id == 92) {
        return std::make_unique<ErrorBanner>(92, kBannerSize92);
    }
    if (!pending()) {
        OA4_LOG_WARN("app", "window '{}' opened without a request_bmp_export(); nothing to write", entry.name);
        return make_silent_window(entry);
    }
    BmpExportRequest request = std::move(*pending());
    pending().reset();
    return std::make_unique<ExportWindow>(std::move(request));
}

}  // namespace factory
}  // namespace oa4::app
