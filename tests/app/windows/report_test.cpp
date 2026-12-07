// G5 Bericht (docs/spec/ui.md 12, 2.11): the month bar chart against the spec's oracle model, and the five report
// windows 73-77 at Classic 640x480 on synthetic A4.FMT windows of the original sizes and synthetic fonts (no game
// data): positions, frames, grid, hollow bars (index 0 at the right), labels, totals and rows, Esc-only close.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <vector>

#include "../../../src/app/src/windows/month_chart.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/ui/input.hpp"
#include "oa4/ui/map_layout.hpp"
#include "oa4/ui/number_print.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;
using app::chart::Call;

constexpr std::uint8_t kBorder = 0xBB;
constexpr std::uint8_t kFace = 0x0F;
constexpr std::uint8_t kGrid = 0x0B;
constexpr std::uint8_t kMajor = 0xCB;
constexpr std::uint8_t kNegative = 0xCC;

Call rect(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::uint8_t c,
          ui::DrawMode m = ui::DrawMode::outline) {
    return {.kind = Call::Kind::rect, .x1 = x1, .y1 = y1, .x2 = x2, .y2 = y2, .colour = c, .mode = m};
}
Call text(std::int32_t x, std::int32_t y, std::uint8_t c, std::string t) {
    return {.kind = Call::Kind::text, .x1 = x, .y1 = y, .colour = c, .text = std::move(t)};
}

// The labels of a chart call list, bottom to top.
std::vector<std::string> labels(const std::vector<Call>& calls) {
    std::vector<std::string> out;
    for (const Call& c : calls) {
        if (c.kind == Call::Kind::text) {
            out.push_back(c.text);
        }
    }
    return out;
}

// A new game in memory (zeroed map), whose balance values the tests then set.
std::unique_ptr<app::GameSession> make_session() {
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    av.state.stammkapital = 4000;
    set.set_av(av, save::AvWriteMode::preserve);
    return app::GameSession::new_game(std::move(set), "report test", 1, nullptr);
}

// Windows 73-77 with the original sizes and a title box each (own synthetic content, not the game's records).
formats::A4Fmt report_fmt() {
    std::vector<formats::FmtWindow> wins;
    constexpr std::array<std::array<std::uint32_t, 3>, 5> kSizes{
        {{73, 280, 200}, {74, 280, 232}, {75, 280, 140}, {76, 280, 100}, {77, 280, 192}}};
    for (const auto& s : kSizes) {
        wins.push_back(win(s[0], s[1], s[2], {rec('e', {5, 9, 206, 20}, "T")}));
    }
    return make_fmt(100, std::move(wins));
}

class Context final : public app::WindowContext {
public:
    explicit Context(app::GameSession* s, render::Size size = {640, 480}, render::Point bar_origin = {})
        : origin(bar_origin),
          big(make_font(16, "0123456789,-")),
          small(make_font(8, "0123456789", "", formats::FontVariant::small)),
          fmt(report_fmt()),
          fb(size, 0x33),
          game(s) {
        const ui::UiResources res{.fmt = &fmt, .fonts = {&big, &big, &small, &small}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
    }
    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return game; }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    [[nodiscard]] render::Point bottom_bar_origin() const override { return origin; }
    sim::cmd::Result issue(const sim::cmd::Command& c) override {
        issued.emplace_back(sim::cmd::name(c));
        return {};
    }
    void message(int /*speaker*/, int /*dialog*/) override { ++messages; }
    void own_message(const std::string& /*text*/) override { ++messages; }
    bool open_window(std::string_view /*name*/) override { return false; }
    void open_legacy(app::LegacyWindow /*w*/) override { ++legacy; }
    void redraw_map() override { ++map_redraws; }
    void view_bounds_changed() override { ++bounds_changes; }
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}

    [[nodiscard]] std::uint8_t at(std::int32_t x, std::int32_t y) const { return fb.at({x, y}); }
    [[nodiscard]] std::vector<std::uint8_t> pixels() const { return {fb.pixels().begin(), fb.pixels().end()}; }

    render::Point origin;
    formats::BitmapFont big;
    formats::BitmapFont small;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    app::GameSession* game;
    std::vector<std::string> issued;
    int messages = 0;
    int legacy = 0;
    int map_redraws = 0;
    int bounds_changes = 0;
};

}  // namespace

TEST_CASE("month chart: series table and scale steps of ui.md 2.11", "[app][windows][report]") {
    REQUIRE(app::chart::series(3).has_value());
    CHECK(app::chart::series(3)->height == 43);
    CHECK(app::chart::series(7)->height == 41);
    CHECK(app::chart::series(10)->bars == 18);
    CHECK(app::chart::series(12)->label_mode == 2);
    CHECK_FALSE(app::chart::series(14).has_value());
    CHECK_FALSE(app::chart::series(-1).has_value());

    const app::chart::Series s7 = *app::chart::series(7);  // Erträge, h 41
    const auto scale = [&](std::vector<std::int32_t> v) { return app::chart::chart_scale(v, s7); };
    CHECK(scale({0}).step == 1);
    CHECK(scale({39}).step == 1);  // (39 + 1) / 1 < 41
    CHECK(scale({40}).step == 2);  // phase 2: steps 1, 2, 10, 20, ... never 5
    CHECK(scale({40}).phase == 2);
    CHECK(scale({79}).step == 2);    // 80 / 2 = 40 < 41
    CHECK(scale({81}).step == 10);   // 82 / 2 = 41 is not < 41
    CHECK(scale({399}).step == 10);  // 400 / 10 = 40 < 41
    CHECK(scale({409}).step == 20);  // 410 / 10 = 41
    CHECK(scale({760'000}).step == 20'000);
    // Negative values: cells below zero rounded up to a multiple of 5; a small negative value still gets 5 cells.
    const app::chart::Scale n = scale({-1});
    CHECK(n.negative_cells == 5);
    CHECK(n.step == 1);
    CHECK(scale({-7}).negative_cells == 10);  // ((7 div 1) + 4) div 5 x 5
}

TEST_CASE("month chart: the annual-report capture case (phase 2, labels 00..08) and index 0 at the right",
          "[app][windows][report]") {
    // ui.md 2.11: the capture of the annual report (Erträge, year 2) shows the labels 00..08 of phase 2.
    std::vector<std::int32_t> v(12, 0);
    v[0] = 760'000;  // March, rightmost
    v[11] = 40'000;  // April, leftmost
    const std::vector<Call> calls = app::chart::chart_calls(540, 276, 7, v);
    CHECK(labels(calls) == std::vector<std::string>{"00", "01", "02", "03", "04", "05", "06", "07", "08"});
    const std::int32_t yb = 276 + (4 * 41);
    // Bars: hollow outlines from the zero line up, h = value div step x 4.
    CHECK(calls.at(0) == rect(540 + 45, yb, 540 + 47, yb - (38 * 4), kBorder));  // index 0: x + 4 (n - 1)
    CHECK(calls.at(11) == rect(540 + 1, yb, 540 + 3, yb - (2 * 4), kBorder));    // index 11 at the left edge
    CHECK(calls.at(1) == rect(540 + 41, yb, 540 + 43, yb, kBorder));             // a zero bar: one line
    // Label j = 5 at (x - 12, yb - 20 - 2), its tick (x - 2 .. x - 1, yb - 20).
    CHECK(calls.at(14) == text(528, yb - 22, kBorder, "01"));
    CHECK(calls.at(15) == rect(538, yb - 20, 539, yb - 20, kBorder, ui::DrawMode::line));
}

TEST_CASE("month chart: negative values, the oracle model of ui.md 2.11 call for call", "[app][windows][report]") {
    // Series 6 (Kapital, 12 x 18) with a loss: expected calls from the oracle-verified model (local/tmp/g0a).
    const std::vector<std::int32_t> v{-30, 0, 55, 12, -3, 0, 0, 0, 0, 0, 0, 100};
    const std::vector<Call> calls = app::chart::chart_calls(100, 50, 6, v);
    // M 100, m 30: step 1 -> (101 + 30 >= 18), 2, 10: 10 + 5 = 15 < 18 -> step 10, phase 1, 5 negative cells.
    const app::chart::Scale sc = app::chart::chart_scale(v, *app::chart::series(6));
    CHECK(sc.step == 10);
    CHECK(sc.phase == 1);
    CHECK(sc.negative_cells == 5);
    const std::int32_t yb = 50 + 72;
    const std::int32_t zero = yb - 20;
    const std::vector<Call> expected{
        rect(145, zero, 147, zero, kBorder),  // -30: a line at zero, then the bar below in 0xCC
        rect(145, zero + 12, 147, zero, kNegative),
        rect(141, zero, 143, zero, kBorder),
        rect(137, zero, 139, zero - 20, kBorder),
        rect(133, zero, 135, zero - 4, kBorder),
        rect(129, zero, 131, zero, kBorder),  // -3 div 10 = 0: both rects one line
        rect(129, zero, 131, zero, kNegative),
        rect(125, zero, 127, zero, kBorder),
        rect(121, zero, 123, zero, kBorder),
        rect(117, zero, 119, zero, kBorder),
        rect(113, zero, 115, zero, kBorder),
        rect(109, zero, 111, zero, kBorder),
        rect(105, zero, 107, zero, kBorder),
        rect(101, zero, 103, zero - 40, kBorder),
        text(88, yb - 2, kNegative, "05"),  // j = 0: v = -5 -> |v| in 0xCC
        rect(98, yb, 99, yb, kBorder, ui::DrawMode::line),
        text(88, yb - 22, kBorder, "00"),
        rect(98, yb - 20, 99, yb - 20, kBorder, ui::DrawMode::line),
        text(88, yb - 42, kBorder, "05"),
        rect(98, yb - 40, 99, yb - 40, kBorder, ui::DrawMode::line),
        text(88, yb - 62, kBorder, "10"),
        rect(98, yb - 60, 99, yb - 60, kBorder, ui::DrawMode::line),
    };
    CHECK(calls == expected);
}

TEST_CASE("month chart: grid and backdrop", "[app][windows][report]") {
    const std::vector<Call> g = app::chart::grid_calls(10, 20, 6);  // 12 x 18, g 6
    // Minor verticals (i mod 6 != 0), 19 horizontals (every fifth 0xCB), then the major verticals 0, 6, 12.
    REQUIRE(g.size() == 10 + 19 + 3);
    CHECK(g.front() == rect(14, 20, 14, 92, kGrid, ui::DrawMode::line));
    CHECK(g.at(10) == rect(10, 92, 58, 92, kMajor, ui::DrawMode::line));
    CHECK(g.at(11) == rect(10, 88, 58, 88, kGrid, ui::DrawMode::line));
    CHECK(g.at(15) == rect(10, 72, 58, 72, kMajor, ui::DrawMode::line));
    CHECK(g.back() == rect(58, 20, 58, 92, kMajor, ui::DrawMode::line));
    CHECK(app::chart::backdrop_calls(10, 20, 6) == std::vector<Call>{rect(-5, 17, 58, 95, kFace, ui::DrawMode::box)});
    CHECK(app::chart::backdrop_calls(10, 20, 12).front() == rect(0, 17, 62, 163, kFace, ui::DrawMode::box));
}

TEST_CASE("report: the five windows at Classic 640x480 with charts, totals and rows", "[app][windows][report]") {
    const std::unique_ptr<app::GameSession> game = make_session();
    REQUIRE(game != nullptr);
    sim::GameState& s = game->state();
    s.month = 4;  // fiscal column 11
    s.aktiva = {};
    s.aktiva[0] = 40;   // March: rightmost bar
    s.aktiva[11] = 20;  // April: leftmost bar, the current total
    s.cash = 7;
    s.capital = {};
    s.profit = -5;
    s.expense_misc = -3;  // unsigned printer: no minus sign
    s.loans = -4;
    s.liabilities = {};
    s.liabilities[11] = -6;
    s.capital[11] = -1;
    Context ctx(game.get());
    app::WindowManager wm;
    const std::vector<std::uint8_t> before = ctx.pixels();
    const app::WindowEntry* entry = app::find_window("report");
    REQUIRE(entry != nullptr);

    REQUIRE(wm.open(ctx, *entry));
    CHECK(ctx.issued == std::vector<std::string>{"report_open"});  // ui.md 8.4, issued before drawing
    CHECK(ctx.bounds_changes == 1);                                // DS:0x1142 = 1
    CHECK(wm.modal_open());

    // Frames at the positions of ui.md 12.
    constexpr std::array<render::Point, 5> kAt{{{32, 16}, {32, 216}, {312, 16}, {312, 156}, {312, 256}}};
    for (const render::Point p : kAt) {
        INFO(p.x << "," << p.y);
        CHECK(ctx.at(p.x, p.y) == kBorder);
        CHECK(ctx.at(p.x + 279, p.y) == kBorder);
        CHECK(ctx.at(p.x + 3, p.y + 40) == kFace);
    }
    CHECK(ctx.at(32 + 279, 16 + 199) == kBorder);    // 73: 280 x 200
    CHECK(ctx.at(312 + 279, 256 + 191) == kBorder);  // 77 ends at y 447

    // Window 73's chart at (x + 228, y + 20): grid, hollow bars, index 0 at the right, labels and ticks.
    const std::int32_t cx = 260;
    const std::int32_t yb = 36 + (4 * 43);
    CHECK(ctx.at(cx, 101) == kMajor);           // major vertical i = 0
    CHECK(ctx.at(cx + 4, 101) == kGrid);        // minor vertical
    CHECK(ctx.at(cx + 24, 101) == kMajor);      // i = 6
    CHECK(ctx.at(cx + 10, yb - 20) == kMajor);  // every fifth row
    CHECK(ctx.at(cx + 3, yb - 80) == kBorder);  // April bar top (20 x 4 px)
    CHECK(ctx.at(cx + 3, yb - 81) != kBorder);
    CHECK(ctx.at(cx + 2, yb - 42) == kFace);      // hollow
    CHECK(ctx.at(cx + 45, yb - 160) == kBorder);  // March bar (40 x 4 px), rightmost
    CHECK(ctx.at(cx - 2, yb) == kBorder);         // tick
    CHECK(ctx.at(cx - 12, yb - 2) == kBorder);    // label "00" (solid test glyphs)
    CHECK(ctx.at(cx - 12, yb - 22) == kBorder);   // label "05"

    // The total in the title box: white-box printer, last cell at (x + 200, y + 13); 14 cells wide.
    CHECK(ctx.at(232, 29) == ui::kNumberBoxForeground);  // "200": the units cell
    CHECK(ctx.at(232 - 24, 29) == ui::kNumberBoxBackground);
    CHECK(ctx.at(232 - (13 * 8), 29) == ui::kNumberBoxBackground);
    // Rows: grey printer. BAR (cash 7 = "70") at y + 35.
    CHECK(ctx.at(232, 51) == ui::kNumberGreyForeground);
    CHECK(ctx.at(232 - 8, 51) == ui::kNumberGreyForeground);
    CHECK(ctx.at(232 - 16, 51) == ui::kNumberGreyBackground);
    // 76 GEWINN (signed, at y + 73): "-50"; 74 INFRASTRUKTUR (unsigned, at y + 111): "30" without a sign.
    CHECK(ctx.at(512 - 16, 156 + 73) == ui::kNumberGreyForeground);
    CHECK(ctx.at(232 - 16, 216 + 111) == ui::kNumberGreyBackground);
    CHECK(ctx.at(232 - 8, 216 + 111) == ui::kNumberGreyForeground);
    // #225 (oracle: the hooks of 52c6 with negative values): 75's rows and the totals of 74, 75 and 77 are unsigned,
    // the totals of 73 and 76 signed. KREDITE -4 = "40", 75's total -6 = "60", 76's total -1 = "-10".
    CHECK(ctx.at(512 - 8, 16 + 35) == ui::kNumberGreyForeground);
    CHECK(ctx.at(512 - 16, 16 + 35) == ui::kNumberGreyBackground);
    CHECK(ctx.at(512 - 8, 16 + 13) == ui::kNumberBoxForeground);
    CHECK(ctx.at(512 - 16, 16 + 13) == ui::kNumberBoxBackground);
    CHECK(ctx.at(512 - 16, 156 + 13) == ui::kNumberBoxForeground);

    // Other clicks do nothing; Esc (or a right click) closes all five and restores the screen.
    ctx.desk->input().mouse_move({100, 100});
    ctx.desk->input().mouse_button(ui::Button::left, true);
    ctx.desk->input().mouse_button(ui::Button::left, false);
    wm.update(ctx);
    CHECK(wm.size() == 1);
    ctx.desk->input().mouse_button(ui::Button::right, true);
    ctx.desk->input().mouse_button(ui::Button::right, false);
    wm.update(ctx);
    CHECK(wm.empty());
    CHECK(ctx.map_redraws == 1);
    CHECK(ctx.bounds_changes == 2);
    CHECK(ctx.pixels() == before);
    CHECK(ctx.messages == 0);
    CHECK(ctx.legacy == 0);  // the remake's own report window is no longer used
}

TEST_CASE("report: the annual report uses the same windows without the opening command; no game, no report",
          "[app][windows][report]") {
    const std::unique_ptr<app::GameSession> game = make_session();
    REQUIRE(game != nullptr);
    const app::WindowEntry* annual = app::find_window("annual_report");
    REQUIRE(annual != nullptr);
    {
        Context ctx(game.get());
        app::WindowManager wm;
        REQUIRE(wm.open(ctx, *annual));
        CHECK(ctx.issued.empty());
        CHECK(ctx.at(312, 256) == kBorder);
        ctx.desk->input().key({.key = ui::Key::escape});
        wm.update(ctx);
        CHECK(wm.empty());
    }
    Context none(nullptr);
    app::WindowManager wm;
    const std::vector<std::uint8_t> before = none.pixels();
    CHECK_FALSE(wm.open(none, *annual));
    CHECK(none.pixels() == before);
}

TEST_CASE("report: in widescreen the windows move with the centred bottom bar, Classic keeps the original places",
          "[app][windows][report][layout]") {
    // The anchor: the bottom bar of the map screen layout (960 x 540: a 3840 x 2160 monitor at zoom 4).
    CHECK(ui::bottom_bar_origin(ui::compute_map_screen_layout({640, 480}, 3)) == render::Point{0, 0});
    const render::Point origin = ui::bottom_bar_origin(ui::compute_map_screen_layout({960, 540}, 3));
    CHECK(origin == render::Point{160, 60});
    const std::unique_ptr<app::GameSession> game = make_session();
    REQUIRE(game != nullptr);
    Context ctx(game.get(), {960, 540}, origin);
    app::WindowManager wm;
    const std::vector<std::uint8_t> before = ctx.pixels();
    REQUIRE(wm.open(ctx, *app::find_window("report")));
    constexpr std::array<render::Point, 5> kAt{{{32, 16}, {32, 216}, {312, 16}, {312, 156}, {312, 256}}};
    for (const render::Point p : kAt) {
        INFO(p.x << "," << p.y);
        CHECK(ctx.at(origin.x + p.x, origin.y + p.y) == kBorder);
        CHECK(ctx.at(origin.x + p.x + 279, origin.y + p.y) == kBorder);
    }
    // The original's screen is centred; the last row ends right above the bar.
    CHECK(2 * origin.x + 640 == 960);
    CHECK(ctx.at(origin.x + 312 + 279, origin.y + 447) == kBorder);
    CHECK(ctx.at(32, 16) == 0x33);  // nothing at the original's absolute place
    // The hit boxes moved too: a right click still closes, the screen comes back.
    ctx.desk->input().mouse_button(ui::Button::right, true);
    ctx.desk->input().mouse_button(ui::Button::right, false);
    wm.update(ctx);
    CHECK(wm.empty());
    CHECK(ctx.pixels() == before);
}

TEST_CASE("month chart: 64-bit money values scaled by a power of ten for the i32 routine (#152)",
          "[app][windows][report][cash64]") {
    // In the i32 range (always without tweak.cash_64bit): unchanged.
    const std::array<std::int64_t, 3> small{2'147'483'647, -2'147'483'648LL, 5};
    CHECK(app::chart::chart_values(small) == std::array<std::int32_t, 3>{2'147'483'647, -2'147'483'647 - 1, 5});
    // Beyond it: all divided by the same power of ten until every |v| <= 10^9.
    const std::array<std::int64_t, 3> wide{5'000'000'000'000, -12'345'678'901, 999};
    CHECK(app::chart::chart_values(wide) == std::array<std::int32_t, 3>{500'000'000, -1'234'567, 0});
    // The scale settles on the same leading digits (the axis labels show two of them).
    const app::chart::Series s3 = *app::chart::series(3);
    const std::array<std::int64_t, 1> one{3'000'000'000'000};
    const auto bars = app::chart::chart_values(one);
    CHECK(app::chart::chart_scale(bars, s3).step == 10'000'000);  // 3 x 10^12 / 10^4: 30 rows of 10^7
}