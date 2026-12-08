// Map-window windows of the right panel (ui.md 4.4.1): 20 ANZEIGE (NORMAL / BREIT), 21 the 180-degree view, 22 EBENE
// (deepest visible level), 27 the SCHNELLGANG banner and the CODES picture (ONLINE.256 / SELECT.256 with the I.D. and
// the end code). Written from the spec (clean room, ADR 0009). Package G10.
//
// Positions: windows 20-22 lie left of the panel's 48-pixel column of the map window whose button opened them
// (X = DS:0x0EA4 + 2w - 48 - width), window 27 at (152, 208), CODES at (170, 150).
#include <algorithm>
#include <cstdlib>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "factories.hpp"
#include "oa4/app/audio/sound_board.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/level_peek.hpp"
#include "oa4/app/windows/map_panel.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/game_state.hpp"
#include "system_widgets.hpp"

namespace oa4::app::factory {
namespace {

constexpr std::uint32_t kDisplayWindow = 20;
constexpr std::uint32_t kRotateWindow = 21;
constexpr std::uint32_t kLevelWindow = 22;
constexpr std::uint32_t kFastWindow = 27;
constexpr std::int32_t kOptionsY = 320;  // windows 20 and 21 (Y 0x140)
constexpr std::int32_t kLevelY = 272;    // window 22 (Y 0x110)
constexpr render::Point kFastAt{152, 208};
// Modern turbo (#204): a small box under the banner's middle with the time multiplier in a D field ("X1.5" = 32
// pixels of the 16-row font; the banner text itself leaves no room in the English edition).
constexpr std::uint32_t kTurboSaveId = 2134;  // background id (the remake's windows use 2000..)
constexpr std::int32_t kTurboW = 56;
constexpr std::int32_t kTurboH = 40;
constexpr std::int32_t kFastW = 352;
constexpr std::int32_t kFastH = 40;
constexpr std::int32_t kTurboGap = 4;

formats::FmtWindow turbo_window(std::uint32_t id, const std::string& label) {
    formats::FmtRecord field;
    field.type = 'D';
    field.kind = formats::fmt_kind_of('D');
    field.numbers = {8, 10, kTurboW - 16, 20};
    field.text = label;
    return {.id = id,
            .width = static_cast<std::uint32_t>(kTurboW),
            .height = static_cast<std::uint32_t>(kTurboH),
            .offset = 0,
            .records = {std::move(field)}};
}

// Window w's X for a window `width` wide (1177:0844: DS:0x0EA4 + 2w - 0x30 - width).
std::int32_t panel_window_x(WindowContext& ctx, std::int32_t width) {
    // #336: a leftmost view's window must not leave the screen.
    return std::max<std::int32_t>(0, ctx.panel_right_edge(ctx.panel_window()) - kPanelColumn - width);
}

// 2965:3918: within the rectangle every pixel `from` becomes `to`.
void replace_colour(ui::Canvas& c, std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                    std::uint8_t from, std::uint8_t to) {
    render::Framebuffer8& fb = c.framebuffer();
    for (std::int32_t y = std::max(y1, 0); y <= std::min(y2, fb.height() - 1); ++y) {
        for (std::int32_t x = std::max(x1, 0); x <= std::min(x2, fb.width() - 1); ++x) {
            if (fb.at({x, y}) == from) {
                fb.put({x, y}, to);
            }
        }
    }
}

// Redraws A4.FMT window `id` in place (no new background) and marks hit box `chosen` (1822:1326 over all boxes).
void redraw_marked(WindowContext& ctx, std::uint32_t id, render::Point at, std::size_t chosen) {
    ui::Desktop& desk = ctx.desktop();
    const ui::CursorPause pause(desk);
    desk.hover().clear(desk.canvas());
    desk.fmt().draw(desk.canvas(), id, at.x, at.y, sysui::window_options(ctx));
    const formats::A4Fmt* fmt = desk.resources().fmt;
    if (fmt == nullptr || fmt->windows().size() <= id) {
        return;
    }
    const formats::FmtWindow& window = fmt->window(id);
    // 1822:1326 goes through the boxes in order: the chosen one turns green with white text, the others back to grey
    // with black text inside their own rectangles, so where two boxes share a column (window 21: x 144 + 22 = 166)
    // the later box decides (capture panels/12).
    std::size_t index = 0;
    for (const formats::FmtRecord& r : window.records) {
        if (!sysui::has_hit_box(r)) {
            continue;
        }
        if (index == chosen) {
            sysui::paint_chosen(desk.canvas(), desk.resources().fonts, window, at, index);
        } else {
            const std::int32_t x = at.x + r.numbers[0];
            const std::int32_t y = at.y + r.numbers[1];
            const std::int32_t x2 = x + r.numbers[2] - 1;
            const std::int32_t y2 = y + r.numbers[3] - 1;
            replace_colour(desk.canvas(), x, y, x2, y2, sysui::kChosenFill, ui::colour::grey);
            replace_colour(desk.canvas(), x, y, x2, y2, sysui::kWhite, ui::colour::black);
        }
        ++index;
    }
}

// --- 20 ANZEIGE ----------------------------------------------------------------------------------------------------

// 1177:0868: NORMAL (1000) or BREIT (1001) sets the zoom and closes the window at once; Esc closes it unchanged.
class DisplayWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        const std::optional<WindowContext::MapViewSettings> s = ctx.map_view_settings(ctx.panel_window());
        if (!s) {
            return Step::close;
        }
        window_ = ctx.panel_window();
        settings_ = *s;
        at_ = {panel_window_x(ctx, 240), kOptionsY};
        set_hit_offset(at_);
        draw_fmt(ctx, kDisplayWindow, at_);
        mark(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        if (code != 1000 && code != 1001) {
            return Step::keep;
        }
        settings_.zoom = code - 999;
        mark(ctx);
        apply_ = true;
        return Step::close;
    }

    void close(WindowContext& ctx) override {
        close_fmt_windows(ctx);
        if (apply_) {
            ctx.set_map_view_settings(window_, settings_);  // after the window is gone (1177:0933)
        }
    }

private:
    void mark(WindowContext& ctx) {
        redraw_marked(ctx, kDisplayWindow, at_, static_cast<std::size_t>(settings_.zoom == 2 ? 1 : 0));
    }

    int window_ = 0;
    WindowContext::MapViewSettings settings_{};
    render::Point at_{};
    bool apply_ = false;
};

// --- 21 the 180-degree view -----------------------------------------------------------------------------------------

// 1177:0992: 1000 (up) normal, 1001 (down) turned, 1002 toggles; each choice closes the window, draws the map anew
// (turned or not) and opens the window again. Esc closes it and turns the view back (maps.md "180 degree view").
class RotateWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        const std::optional<WindowContext::MapViewSettings> s = ctx.map_view_settings(ctx.panel_window());
        if (!s) {
            return Step::close;
        }
        window_ = ctx.panel_window();
        settings_ = *s;
        at_ = {panel_window_x(ctx, 224), kOptionsY};
        set_hit_offset(at_);
        draw_fmt(ctx, kRotateWindow, at_);
        mark(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        if (code < 1000 || code > 1002) {
            return Step::keep;
        }
        const bool before = settings_.rotated;
        settings_.rotated = code == 1002 ? !settings_.rotated : code == 1001;
        close_fmt_windows(ctx);
        if (settings_.rotated != before) {
            ctx.set_map_view_settings(window_, settings_);
        }
        draw_fmt(ctx, kRotateWindow, at_);
        mark(ctx);
        return Step::keep;
    }

    void close(WindowContext& ctx) override {
        close_fmt_windows(ctx);
        if (settings_.rotated) {
            settings_.rotated = false;  // the turned picture lasts only while the window is open
            ctx.set_map_view_settings(window_, settings_);
        }
    }

private:
    void mark(WindowContext& ctx) { redraw_marked(ctx, kRotateWindow, at_, settings_.rotated ? 1 : 0); }

    int window_ = 0;
    WindowContext::MapViewSettings settings_{};
    render::Point at_{};
};

// --- 22 EBENE --------------------------------------------------------------------------------------------------------

constexpr int kLevels = 16;
constexpr std::int32_t kColumnX = 35;  // P 9 at (35, 35)
constexpr std::int32_t kColumnY = 35;
constexpr std::int32_t kRowPitch = 8;
constexpr std::int32_t kLevelGridKind = 310;  // ids 0x22C + row; D = 0x23B - id
constexpr std::uint16_t kLevelFirstId = 0x22C;
constexpr std::uint16_t kLevelLastId = 0x23B;
constexpr std::uint8_t kColumnFill = 0x0B;
constexpr std::uint8_t kColumnChosen = 0xCB;
constexpr std::uint8_t kInk = 0xBB;
constexpr std::uint8_t kIndicatorBack = 0x0C;

// 1177:1100: "12" for D = 15 (D - 3 in two digits), "-1" .. "-3" below ground level 3.
std::string level_label(int level) {
    if (level >= 3) {
        const int v = level - 3;
        return {static_cast<char>('0' + v / 10), static_cast<char>('0' + v % 10)};
    }
    return {'-', static_cast<char>('3' - level)};
}

// 1822:2dca(x, y, n): the column (filled 0x0B, outline 0xBB, x .. x + 24, y .. y + 8n) with a 0xBB line under every
// row, the height of each row's top on the left ("+48" .. "0" .. "-12", in steps of 4) and its level on the right
// ("L12" .. "L-3"), both in the small font, and 0x0B rules under the labels.
void draw_level_column(ui::Canvas& c, const formats::BitmapFont* small, std::int32_t x, std::int32_t y, int n) {
    c.box(x, y, x + 24, y + kRowPitch * n, kColumnFill);
    c.outline(x, y, x + 24, y + kRowPitch * n, kInk);
    for (int i = 0; i < n; ++i) {
        const std::int32_t ry = y + kRowPitch * i;
        std::string height;
        if (n - 4 > i || n - 4 < i) {
            const int v = std::abs((n - i - 4) * 4);
            height = {n - 4 > i ? '+' : '-', v / 10 == 0 ? ' ' : static_cast<char>('0' + v / 10),
                      static_cast<char>('0' + v % 10)};
        } else {
            height = "0";
        }
        if (small != nullptr) {
            ui::draw_text8(c, *small, height, x - 24, ry + 2, kInk);
            ui::draw_text8(c, *small, "L" + level_label(n - i - 1), x + 32, ry + 2, kInk);
        }
        const std::int32_t line_y = ry + kRowPitch;
        c.line(x - 28, line_y, x - 4, line_y, kColumnFill);
        c.line(x, line_y, x + 24, line_y, kInk);
        c.line(x + 28, line_y, x + 52, line_y, kColumnFill);
    }
}

// 1177:103a: the level in the title bar and the column green from the chosen row down.
void draw_level_indicator(ui::Canvas& c, const formats::BitmapFont* font, render::Point text, render::Point column,
                          int n, int level) {
    if (font != nullptr) {
        std::int32_t x = text.x;
        for (const char ch : level_label(level)) {
            c.glyph_inverse(*font, static_cast<std::uint8_t>(ch), x, text.y, kIndicatorBack, 14);
            x += 8;
        }
    }
    const std::int32_t split = column.y + kRowPitch * (n - level - 1);
    replace_colour(c, column.x, column.y, column.x + 24, split, kColumnChosen, kColumnFill);
    replace_colour(c, column.x, split, column.x + 24, column.y + kRowPitch * n, kColumnFill, kColumnChosen);
}

// 1177:2650: each row of the column sets the level and redraws the indicator; the map is drawn again only when the
// window closes (Esc / right click) with a changed level.
class LevelWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        const std::optional<WindowContext::MapViewSettings> s = ctx.map_view_settings(ctx.panel_window());
        if (!s) {
            return Step::close;
        }
        window_ = ctx.panel_window();
        settings_ = *s;
        before_ = s->level;
        at_ = {panel_window_x(ctx, 96), kLevelY};
        set_hit_offset({});  // fmt_draw_window(22, X, Y, 0, 0): absolute boxes
        draw_fmt(ctx, kLevelWindow, at_);
        ui::HitEntry grid;
        grid.kind = kLevelGridKind;
        grid.columns = 1;
        grid.cell_w = 25;
        grid.gap_x = 1;
        grid.rows = kLevels;
        grid.cell_h = 7;
        grid.gap_y = 1;
        grid.x0 = 1000 + at_.x + kColumnX;
        grid.y0 = 1000 + at_.y + kColumnY + 1;
        grid.flags = ui::kFlagHoverGrey;
        add_hit_table({grid, ui::HitEntry{}});
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        draw_level_column(desk.canvas(), desk.resources().fonts.asc08s, at_.x + kColumnX, at_.y + kColumnY, kLevels);
        indicator(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        if (code < kLevelFirstId || code > kLevelLastId) {
            return Step::keep;
        }
        settings_.level = kLevelLastId - code;
        indicator(ctx);
        return Step::keep;
    }

    std::optional<int> on_level_wheel(WindowContext& ctx, int dir) override {
        // #210: Alt + wheel while the window is open moves the same row choice a click would; it stays open.
        settings_.level = std::clamp(settings_.level + dir, 0, kLevels - 1);
        indicator(ctx);
        return settings_.level;
    }

    void close(WindowContext& ctx) override {
        close_fmt_windows(ctx);
        if (settings_.level != before_) {
            ctx.set_map_view_settings(window_, settings_);
        }
    }

private:
    void indicator(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        draw_level_indicator(desk.canvas(), desk.resources().fonts.asc16l, {at_.x + 64, at_.y + 14},
                             {at_.x + kColumnX, at_.y + kColumnY}, kLevels, settings_.level);
        desk.hover().resume(desk.canvas(), hovered);
    }

    int window_ = 0;
    WindowContext::MapViewSettings settings_{};
    int before_ = 15;
    render::Point at_{};
};

// --- 27 SCHNELLGANG ----------------------------------------------------------------------------------------------

// The banner while fast-forward runs (1177:0e0e); GameApp runs the mode and closes the banner on Esc. Non-modal: the
// game goes on under it, so it is drawn again whenever the map view is.
class FastForwardBanner final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        const render::Point o = ctx.dialog_origin();
        at_ = {o.x + kFastAt.x, o.y + kFastAt.y};
        draw_fmt(ctx, kFastWindow, at_);
        if (const std::string label = ctx.fast_forward_label(); !label.empty()) {
            draw_fmt(ctx, turbo_window(kTurboSaveId, label), turbo_at());  // closed with the banner, in reverse
            turbo_ = true;
        }
        return Step::keep;
    }
    void on_map_redrawn(WindowContext& ctx) override {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        desk.fmt().draw(desk.canvas(), kFastWindow, at_.x, at_.y, sysui::window_options(ctx));
        draw_turbo(ctx);
    }
    // Modern: the hourglass was clicked again; the multiplier changed.
    Step retrigger(WindowContext& ctx) override {
        draw_turbo(ctx);
        return Step::keep;
    }
    [[nodiscard]] bool modal() const noexcept override { return false; }

private:
    [[nodiscard]] render::Point turbo_at() const noexcept {
        return {at_.x + (kFastW - kTurboW) / 2, at_.y + kFastH + kTurboGap};
    }
    // Draws the multiplier box again in place (its background stays the one saved when the banner opened).
    void draw_turbo(WindowContext& ctx) const {
        const std::string label = ctx.fast_forward_label();
        if (!turbo_ || label.empty()) {
            return;
        }
        ui::Desktop& desk = ctx.desktop();
        const formats::A4Fmt fmt(std::vector<formats::FmtWindow>{turbo_window(0, label)});
        const render::Point at = turbo_at();
        ui::FmtRenderer(fmt, desk.resources().fonts).draw(desk.canvas(), 0, at.x, at.y, sysui::window_options(ctx));
    }

    render::Point at_{};
    bool turbo_ = false;
};

// --- CODES ---------------------------------------------------------------------------------------------------------

constexpr std::int32_t kCodesSaveId = 0x6C;
constexpr render::Point kCodesAt{170, 150};
constexpr render::Point kSelectAt{253, 293};
constexpr render::Point kIdText{337, 225};
constexpr render::Point kCodeText{330, 297};
constexpr std::uint16_t kSpeakId = 7;
constexpr std::uint16_t kSpeakCode = 8;
constexpr std::uint16_t kCodesOk = 9;
constexpr std::uint16_t kCodesHover = 12;  // index inversion (ui.md 2.6 style 0)

// 4c42:0574: ONLINE.256 with the I.D. and SELECT.256 with the end code; the telephone buttons speak the numbers, OK
// or Esc close it.
class CodesWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        ui::Desktop& desk = ctx.desktop();
        o_ = ctx.dialog_origin();
        id_ = online_id(ctx.drive_serial());
        code_ = compute_code(ctx);
        OA4_LOG_INFO("app", "CODES: I.D. {:05}, code {:08}", id_, code_);
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        if (!desk.draw_picture("ONLINE.256", o_.x + kCodesAt.x, o_.y + kCodesAt.y, kCodesSaveId)) {
            return Step::close;
        }
        saved_ = true;
        text(desk, std::format("{:05}", id_), kIdText);
        static_cast<void>(desk.draw_picture("SELECT.256", o_.x + kSelectAt.x, o_.y + kSelectAt.y));
        text(desk, std::format("{:08}", code_), kCodeText);
        const auto box = [this](std::uint16_t id, std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2) {
            return ui::make_box(ui::kHitAbsolute, id, o_.x + x1, o_.y + y1, o_.x + x2, o_.y + y2, kCodesHover);
        };
        add_hit_table({box(kSpeakId, 462, 224, 515, 246), box(kSpeakCode, 462, 292, 515, 314),
                       box(kCodesOk, 313, 356, 393, 377), ui::HitEntry{}});
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        if (code == kCodesOk) {
            return Step::close;
        }
        if ((code == kSpeakId || code == kSpeakCode) && ctx.audio() != nullptr) {
            ctx.audio()->speak_number(static_cast<std::uint32_t>(code == kSpeakId ? id_ : code_));
        }
        return Step::keep;
    }

    void close(WindowContext& ctx) override {
        if (saved_) {
            ctx.desktop().close_window(kCodesSaveId, o_.x + kCodesAt.x, o_.y + kCodesAt.y);
        }
        saved_ = false;
    }

private:
    // 2965:1c7d with the 14-row font: transparent black text.
    void text(ui::Desktop& desk, const std::string& s, render::Point at) const {
        if (const formats::BitmapFont* font = desk.resources().fonts.asc16l) {
            // Two rows lower than the glyphs' top in ASC16L (2965:1c7d with the 14-row font; capture panels/14).
            ui::draw_text16(desk.canvas(), *font, s, o_.x + at.x, o_.y + at.y + 2, kInk);
        }
    }

    // The end code's inputs (4c42:0574): majority flags, the game-over bit, the year and this month's profit.
    static std::int32_t compute_code(WindowContext& ctx) {
        GameSession* session = ctx.session();
        if (session == nullptr) {
            return end_code(0, false, 1, 0, 0);
        }
        const sim::GameState& s = session->state();
        unsigned majorities = 0;
        if (const sim::city::City* city = session->city()) {
            for (unsigned bit = 1; bit < 16; ++bit) {  // bit 0 of 61BE is the game-over bit
                majorities += (city->state.market.majority_a >> bit) & 1U;
            }
            for (unsigned bit = 0; bit < 16; ++bit) {
                majorities += (city->state.market.majority_b >> bit) & 1U;
            }
        }
        // 1177:2a26: the table index of the current month is 11 - ((month + 8) mod 12).
        const auto m = static_cast<std::size_t>(11 - ((s.month + 8) % 12));
        const std::int64_t aktiva = sim::clamp_i32(s.aktiva.at(m));  // the original's i32 value (64-bit cash: #152)
        const std::int64_t liabilities = s.liabilities.at(m);
        const auto profit = static_cast<std::uint32_t>(liabilities <= aktiva ? aktiva - liabilities : 0);
        const bool lost = s.year_overflow || s.takeover;
        return end_code(session->end_code_word(), lost, s.year, majorities, profit,
                        sim::currency_rules(session->rules().params.currency).id);
    }

    render::Point o_{};
    std::int32_t id_ = 0;
    std::int32_t code_ = 0;
    bool saved_ = false;
};

}  // namespace

std::unique_ptr<GameWindow> map_window_options(const WindowEntry& entry) {
    switch (entry.fmt_id) {
        case kDisplayWindow:
            return std::make_unique<DisplayWindow>();
        case kRotateWindow:
            return std::make_unique<RotateWindow>();
        case kLevelWindow:
            return std::make_unique<LevelWindow>();
        case kFastWindow:
            return std::make_unique<FastForwardBanner>();
        default:
            return std::make_unique<CodesWindow>();
    }
}

}  // namespace oa4::app::factory

namespace oa4::app {

Step LevelPeek::open(WindowContext& ctx) {
    at_ = {factory::panel_window_x(ctx, 96), factory::kLevelY};  // the panel of the view it was opened for (#347)
    draw(ctx);
    return Step::keep;
}

void LevelPeek::draw(WindowContext& ctx) {
    set_hit_offset({});
    draw_fmt(ctx, factory::kLevelWindow, at_);
    ui::Desktop& desk = ctx.desktop();
    const ui::CursorPause pause(desk);
    factory::draw_level_column(desk.canvas(), desk.resources().fonts.asc08s, at_.x + factory::kColumnX,
                               at_.y + factory::kColumnY, factory::kLevels);
}

void LevelPeek::lift(WindowContext& ctx) {
    close_fmt_windows(ctx);
}

void LevelPeek::refresh(WindowContext& ctx) {
    ctx.desktop().stack().discard(static_cast<std::int32_t>(factory::kLevelWindow));
    close_fmt_windows(ctx);  // bookkeeping only if lift() was skipped: the slot is gone, nothing is restored
    draw(ctx);
    set_level(ctx, level_);
}

void LevelPeek::set_level(WindowContext& ctx, int level) {
    level_ = std::clamp(level, 0, factory::kLevels - 1);
    ui::Desktop& desk = ctx.desktop();
    const ui::CursorPause pause(desk);
    const bool hovered = desk.hover().suspend(desk.canvas());
    factory::draw_level_indicator(desk.canvas(), desk.resources().fonts.asc16l, {at_.x + 64, at_.y + 14},
                                  {at_.x + factory::kColumnX, at_.y + factory::kColumnY}, factory::kLevels,
                                  std::clamp(level, 0, factory::kLevels - 1));
    desk.hover().resume(desk.canvas(), hovered);
}

}  // namespace oa4::app
