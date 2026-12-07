// BMP export: window 29 (file name, BESTAETIGEN, ABBRECHEN) and the error banners 59 and 92 (ui.md 8.1, 17.4). The name
// field is a button that opens the text input (window 19); the file is the original's (4ccc:0040).
#include "oa4/app/windows/bmp_export.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <optional>
#include <system_error>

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
        at_ = request_.at ? *request_.at
                          : (sys != nullptr ? sys->menu_window_position(0, kExportSize) : render::Point{244, 200});
        set_hit_offset(at_);
        draw_fmt(ctx, kExportWindow, at_);
        draw_name(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        switch (code) {
            case kNameField: {
                // 4ccc:0324 opens the text input at (x - 88, y + 80) of window 29 when it has a fixed place.
                SystemServices* sys = ctx.system();
                const render::Point where =
                    request_.at ? render::Point{at_.x - 88, at_.y + 80}
                                : (sys != nullptr ? sys->menu_window_position(0, {240, 136}) : render::Point{200, 172});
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
                    return failed_ ? Step::keep : Step::close;
                }
                // 4ccc:0324 draws window 29 again after the write and waits for the next button: only ABBRECHEN
                // or Esc close it (#124).
                renamed_ = true;
                refresh(ctx);
                return Step::keep;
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

// The 6-bit DAC value behind an 8-bit palette component (inverse of formats::expand_6bit).
std::uint8_t dac6(std::uint8_t c) {
    for (std::uint8_t v = 0; v < 64; ++v) {
        if (formats::expand_6bit(v) == c) {
            return v;
        }
    }
    return static_cast<std::uint8_t>(c >> 2U);
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFFU));
    }
}

void put16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(v >> 8U));
}

}  // namespace

std::vector<std::uint8_t> encode_bmp(const render::Framebuffer8& fb, const render::Rect& r,
                                     const formats::Palette& palette) {
    constexpr std::uint32_t kDataOffset = 0x436;  // 14 + 40 + 1024
    const auto w = static_cast<std::uint32_t>(std::max(0, r.w));
    const auto h = static_cast<std::uint32_t>(std::max(0, r.h));
    const std::uint32_t data = w * h;
    std::vector<std::uint8_t> out;
    out.reserve(kDataOffset + data);
    out.push_back('B');
    out.push_back('M');
    put32(out, data + kDataOffset);
    put32(out, 0);
    put32(out, kDataOffset);
    put32(out, 40);
    put32(out, w);
    put32(out, h);
    put16(out, 1);
    put16(out, 8);
    put32(out, 0);
    put32(out, data);
    for (int i = 0; i < 4; ++i) {
        put32(out, 0);  // resolution x / y, colours used / important
    }
    for (const formats::Rgb& c : palette.colors) {
        out.push_back(static_cast<std::uint8_t>(dac6(c.b) * 4 + 2));
        out.push_back(static_cast<std::uint8_t>(dac6(c.g) * 4 + 2));
        out.push_back(static_cast<std::uint8_t>(dac6(c.r) * 4 + 2));
        out.push_back(0);
    }
    for (std::int32_t y = r.y + r.h - 1; y >= r.y; --y) {
        for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
            const bool inside = x >= 0 && y >= 0 && x < fb.width() && y < fb.height();
            out.push_back(inside ? fb.at({x, y}) : std::uint8_t{0});
        }
    }
    return out;
}

std::string bmp_file_stem(std::string name) {
    for (char& c : name) {
        if (c == ' ' || c == '.' || c == '/') {
            c = '@';
        }
    }
    if (name.size() > 9) {
        name.resize(9);
    }
    return name;
}

bool write_bmp(const std::filesystem::path& file, const render::Framebuffer8& fb, const render::Rect& r,
               const formats::Palette& palette) {
    std::error_code ec;
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path(), ec);
    }
    const std::vector<std::uint8_t> bytes = encode_bmp(fb, r, palette);
    std::ofstream out(file, std::ios::binary);
    if (out) {
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    if (!out) {
        OA4_LOG_WARN("app", "BMP export: cannot write {} ({} bytes, {}x{} at ({}, {}))", file.string(), bytes.size(),
                     r.w, r.h, r.x, r.y);
        return false;
    }
    OA4_LOG_INFO("app", "BMP export: {} written, {}x{} at ({}, {})", file.string(), r.w, r.h, r.x, r.y);
    return true;
}

void request_bmp_export(BmpExportRequest request) {
    pending() = std::move(request);
}

namespace factory {

void reset_bmp_export_request() noexcept {
    pending().reset();
}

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
