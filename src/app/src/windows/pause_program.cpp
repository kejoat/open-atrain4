// Pause Prog., window 11 PROGRAMMIERUNG PAUSE, and the banner 15 ZEITGEBER-PAUSE AKTIVIERT when the programmed date is
// reached (ui.md 17). The records draw the frame, AUS / EIN, the four arrow buttons and the labels; the date
// "TT MMM J JJJ" (English builds: "Y JJJ MMM TT", date_draw 28ab:0764, #280) with its yellow cursor mark is drawn by
// code like in the original. How the original's arrows act is
// not in the spec (hypothesis, from the labels T/M/J and + / -): left / right choose day, month or year, up / down
// change it by one.
#include <algorithm>
#include <array>
#include <cstdio>

#include "factories.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/game_state.hpp"
#include "system_widgets.hpp"

namespace oa4::app {

bool PauseProgram::due(int game_year, int game_month, int game_day) const noexcept {
    if (!on) {
        return false;
    }
    if (game_year != year) {
        return game_year > year;
    }
    if (game_month != month) {
        return game_month > month;
    }
    return game_day >= day;
}

void PauseProgram::clamp_day() noexcept {
    const int last = static_cast<int>(sim::days_in_month(static_cast<unsigned>(year), static_cast<unsigned>(month)));
    day = std::clamp(day, 1, last);
}

namespace factory {
namespace {

constexpr std::uint32_t kPauseWindow = 11;
constexpr std::uint32_t kBannerWindow = 15;
constexpr render::Size kPauseSize{200, 120};
constexpr render::Size kBannerSize{448, 40};
constexpr std::uint16_t kOff = 1000;
constexpr std::uint16_t kOn = 1001;
constexpr std::uint16_t kLeft = 1002;
constexpr std::uint16_t kRight = 1003;
constexpr std::uint16_t kUp = 1004;
constexpr std::uint16_t kDown = 1005;
constexpr std::int32_t kDateX = 24;  // first glyph of "TT MMM J JJJ" (box x 8 + 16)
constexpr std::int32_t kDateBoxY = 89;
constexpr std::int32_t kTextY = 92;      // glyph row of the date: 2 px lower than the old 90 (#257, capture system/08)
constexpr std::int32_t kFieldW = 96;     // 12 glyphs of 8 pixels
constexpr std::int32_t kFieldRows = 14;  // the dark field: rows 92..105

enum class Field : std::uint8_t { day, month, year };

// Month names of the date field, by language (the original's calendar strings come from its own tables).
constexpr std::array<const char*, 12> kMonthsDe{"JAN", "FEB", "MAR", "APR", "MAI", "JUN",
                                                "JUL", "AUG", "SEP", "OKT", "NOV", "DEZ"};
constexpr std::array<const char*, 12> kMonthsEn{"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                                "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};

class PauseWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        sys_ = ctx.system();
        english_ = ctx.window_language(kPauseWindow) != Language::de;
        // The cursor starts on the rightmost digit: the year in the German build, the day in the English ones.
        field_ = english_ ? Field::day : Field::year;
        GameSession* session = ctx.session();
        if (sys_ == nullptr || session == nullptr) {
            OA4_LOG_WARN("app", "pause program: needs a running game");
            return Step::close;
        }
        PauseProgram& p = sys_->ui_state().pause;
        if (!p.set) {  // the first time the window starts with the current date (capture: 01 APR J 001)
            const sim::GameState& s = session->state();
            p.year = s.year;
            p.month = s.month;
            p.day = s.day;
        }
        at_ = sys_->menu_window_position(0xA6, kPauseSize);
        sys_->cover_system_menu();
        set_hit_offset(at_);
        draw_fmt(ctx, kPauseWindow, at_);
        draw_content(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        PauseProgram& p = sys_->ui_state().pause;
        switch (code) {
            case kOff:
            case kOn:
                p.on = code == kOn;
                p.set = true;
                break;
            case kLeft:  // the part to the left on screen
                field_ = field_ == right_part() ? Field::month : left_part();
                break;
            case kRight:
                field_ = field_ == left_part() ? Field::month : right_part();
                break;
            case kUp:
            case kDown:
                step(p, code == kUp ? 1 : -1);
                p.set = true;
                break;
            default:
                return Step::keep;
        }
        OA4_LOG_DEBUG("app", "pause program: {} {:03}-{:02}-{:02}", p.on ? "on" : "off", p.year, p.month, p.day);
        redraw(ctx);
        return Step::keep;
    }

private:
    [[nodiscard]] Field left_part() const noexcept { return english_ ? Field::year : Field::day; }
    [[nodiscard]] Field right_part() const noexcept { return english_ ? Field::day : Field::year; }

    void step(PauseProgram& p, int delta) const {
        switch (field_) {
            case Field::day: {
                const int last =
                    static_cast<int>(sim::days_in_month(static_cast<unsigned>(p.year), static_cast<unsigned>(p.month)));
                p.day = (p.day - 1 + delta + last) % last + 1;
                break;
            }
            case Field::month:
                p.month = (p.month - 1 + delta + 12) % 12 + 1;
                p.clamp_day();
                break;
            case Field::year:
                p.year = std::clamp(p.year + delta, 1, 999);
                p.clamp_day();
                break;
        }
    }

    void redraw(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        desk.fmt().draw(desk.canvas(), kPauseWindow, at_.x, at_.y, sysui::window_options(ctx));
        draw_content(ctx);
    }

    // Chosen state of AUS / EIN and the date field.
    void draw_content(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        ui::Canvas& c = desk.canvas();
        const ui::FmtFonts& fonts = desk.resources().fonts;
        const PauseProgram& p = sys_->ui_state().pause;
        const formats::A4Fmt* fmt = desk.resources().fmt;
        if (fmt != nullptr) {
            sysui::paint_chosen(c, fonts, fmt->window(kPauseWindow), at_, p.on ? 1 : 0);
        }
        if (fonts.asc16l == nullptr) {
            return;
        }
        char text[32];
        const char* month = (english_ ? kMonthsEn : kMonthsDe).at(static_cast<std::size_t>(p.month - 1));
        if (english_) {
            std::snprintf(text, sizeof text, "Y %03d %s %02d", p.year, month, p.day);
        } else {
            std::snprintf(text, sizeof text, "%02d %s J %03d", p.day, month, p.year);
        }
        const std::int32_t x = at_.x + kDateX;
        c.box(x, at_.y + 92, x + kFieldW - 1, at_.y + 92 + kFieldRows - 1, sysui::kFieldFill);
        ui::draw_text16(c, *fonts.asc16l, text, x, at_.y + kTextY, sysui::kTextBlack);
        // Cursor mark on the last glyph of the chosen part: two rows above and one below the field.
        const int last_glyph = english_ ? (field_ == Field::year    ? 4
                                           : field_ == Field::month ? 8
                                                                    : 11)
                                        : (field_ == Field::day     ? 1
                                           : field_ == Field::month ? 5
                                                                    : 11);
        const std::int32_t mx = x + 8 * last_glyph;
        c.box(mx, at_.y + 90, mx + 6, at_.y + 91, sysui::kMarker);
        c.box(mx, at_.y + kDateBoxY + 17, mx + 6, at_.y + kDateBoxY + 17, sysui::kMarker);
    }

    SystemServices* sys_ = nullptr;
    render::Point at_{};
    Field field_ = Field::year;  // the capture marks the last digit of the year (German build)
    bool english_ = false;       // English window: the English builds' date order (#169, #280)
};

// Banner 15: the programmed pause fired; any key or click goes on.
class PauseBanner final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        SystemServices* sys = ctx.system();
        const render::Point at = sys != nullptr ? sys->menu_window_position(0, kBannerSize) : render::Point{96, 220};
        set_hit_offset(at);
        draw_fmt(ctx, kBannerWindow, at);
        add_hit_table(sysui::whole_screen(ctx));  // any click closes it, wherever it lands
        return Step::keep;
    }
    [[nodiscard]] CloseRule close_rule() const noexcept override { return CloseRule::any_event; }
};

}  // namespace

std::unique_ptr<GameWindow> pause_program(const WindowEntry& entry) {
    if (entry.fmt_id == 11) {
        return std::make_unique<PauseWindow>();
    }
    return std::make_unique<PauseBanner>();
}

}  // namespace factory
}  // namespace oa4::app
