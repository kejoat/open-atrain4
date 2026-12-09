// Umsatz, the sales bar (package G4, ui.md 11): the three stages at Classic 640x480 (frame, clip, cash row, category
// rows, graph, button marks), the widescreen "=" column and totals, the daily redraw, the stage cycle and the hit
// routing, on synthetic A4.FMT windows and fonts (no game data).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "../../../src/app/src/tools/ghost.hpp"
#include "../../test_tmp.hpp"
#include "../../ui/ui_test_support.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/ui/map_layout.hpp"
#include "oa4/ui/number_print.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;
namespace fs = std::filesystem;

std::unique_ptr<app::GameSession> make_session() {
    const fs::path root = oa4::test::unique_root("oa4-sales-bar-test");
    fs::remove_all(root);
    fs::create_directories(root);
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    av.state.stammkapital = 4000;
    set.set_av(av, save::AvWriteMode::preserve);
    const fs::path folder = root / "MAP01";
    save::IoReport report;
    set.write(folder, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    auto session = app::GameSession::new_game(folder, 1, nullptr);
    REQUIRE(session != nullptr);
    return session;
}

// Button i of the series row (BAR, ZUEGE - =, ..., GESAMT - =, HEUTE, 1 MONAT, 1 JAHR) at window-relative x.
constexpr int button_x(int i) {
    return 80 + 22 * i;
}

std::vector<formats::FmtRecord> buttons(int count, int y, int h) {
    std::vector<formats::FmtRecord> r;
    for (int i = 0; i < count; ++i) {
        r.push_back(rec('B', {button_x(i), y, 20, h}, ""));
    }
    return r;
}

class BarContext : public app::WindowContext {
public:
    explicit BarContext(render::Size size = {640, 480}, bool with_session = true)
        : font16(make_font(16, "0123456789,-")),
          bold16(make_font(16, "")),
          font8(make_font(8, "")),
          fmt(make_fmt(100, {win(70, 560, 32, buttons(1, 6, 20)), win(71, 560, 96, buttons(10, 30, 7)),
                             win(72, 560, 144, buttons(16, 112, 20))})),
          fb(size, 0x33) {
        if (with_session) {
            session_ = make_session();
        }
        // ASC16S has no digits here: every number check below also checks that the printer uses ASC16L (ui.md 8.2;
        // owner report 2026-12-05: the bold ASC16S made the bar's numbers look like another font).
        ui::UiResources res{.fmt = &fmt, .fonts = {&font16, &bold16, &font8, &font8}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
    }

    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return session_.get(); }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return 3; }
    sim::cmd::Result issue(const sim::cmd::Command& /*c*/) override { return {}; }
    void message(int /*speaker*/, int /*dialog*/) override {}
    void own_message(const std::string& /*text*/) override {}
    bool open_window(std::string_view /*name*/) override { return false; }
    void open_legacy(app::LegacyWindow /*w*/) override {}
    void redraw_map() override { ++map_redraws; }
    void view_bounds_changed() override { ++bounds_changes; }
    void play_sound(std::string_view clip) override { sounds.emplace_back(clip); }
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}
    // The map screen's rule (GameApp::map_ui_overlay_rects): frame pieces plus the open windows' rectangles.
    std::vector<render::Rect> ui_overlay_rects() override {
        return ui::map_ui_rects(layout(), ui::kLeftPanelWidth,
                                windows != nullptr ? windows->rects() : std::vector<render::Rect>{});
    }
    [[nodiscard]] ui::MapScreenLayout layout() const {
        return ui::compute_map_screen_layout(fb.size(), satellite_stage());
    }

    [[nodiscard]] sim::GameState& state() { return session_->state(); }
    [[nodiscard]] std::uint8_t px(int x, int y) const { return fb.at({x, y}); }
    [[nodiscard]] std::vector<std::uint8_t> snapshot() const { return {fb.pixels().begin(), fb.pixels().end()}; }

    // Opens / retriggers the real UMSATZ entry (the registry's own factory).
    bool umsatz(app::WindowManager& wm) { return wm.open(*this, *app::find_window("sales_bar")); }

    // Left click at p, polled and offered to the non-modal windows like the map screen does.
    std::uint16_t click(app::WindowManager& wm, render::Point p) {
        desk->input().mouse_move(p);
        desk->input().mouse_button(ui::Button::left, true);
        desk->input().mouse_button(ui::Button::left, false);
        std::vector<const ui::HitTable*> tables;
        wm.collect_tables(tables);
        const ui::PollResult r = desk->poll({.tables = tables});
        if (r.code != 0) {
            wm.offer(*this, r.code);
        }
        return r.code;
    }

    formats::BitmapFont font16;
    formats::BitmapFont bold16;
    formats::BitmapFont font8;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    std::vector<std::string> sounds;
    int map_redraws = 0;
    int bounds_changes = 0;
    const app::WindowManager* windows = nullptr;  // for ui_overlay_rects

private:
    std::unique_ptr<app::GameSession> session_;
};

// A cell of the number printer: the solid test glyph draws the shared printer's colours (black digits on 0x0F).
constexpr std::uint8_t kInk = ui::kNumberGreyForeground;
constexpr std::uint8_t kPaper = ui::kNumberGreyBackground;

}  // namespace

TEST_CASE("sales bar stage 1: window 70 at the map view bottom, clipped, cash and loans, small graph",
          "[app][windows][sales]") {
    BarContext ctx;
    app::WindowManager wm;
    ctx.state().cash = 1234;  // 12,340 DM
    ctx.state().loans = 5;
    ctx.state().tax_due = 7;
    ctx.state().cash_hist[0] = {};
    ctx.state().cash_hist[0][0] = 3;

    REQUIRE(ctx.umsatz(wm));
    CHECK(wm.names() == std::vector<std::string_view>{"sales_bar"});
    CHECK_FALSE(wm.modal_open());
    CHECK(ctx.sounds == std::vector<std::string>{"TURNPAGE.VOC"});
    CHECK(ctx.bounds_changes == 1);

    // Window 70 is 560 x 32 at x 32, y 416 (map view bottom 448 - 32); frame 0xBB, interior 0x0F.
    const int y = 416;
    CHECK(ctx.px(32, y) == 0xBB);
    CHECK(ctx.px(40, y + 3) == kPaper);
    // Clipped to the map view (x < 480): the window's right part and the satellite side stay untouched.
    CHECK(ctx.px(480, y + 3) == 0x33);
    CHECK(ctx.px(591, y + 3) == 0x33);
    CHECK(ctx.px(100, y - 1) == 0x33);

    // BAR button marked (fill 0x0B -> 0xCB).
    CHECK(ctx.px(32 + button_x(0), y + 6) == 0xCB);

    // Cash 12,340 right-aligned: last cell at x + 240 = 272, six cells; the cell left of them is blank.
    const int row = y + 14;
    CHECK(ctx.px(273, row + 3) == kInk);
    CHECK(ctx.px(272 - 8 * 5 + 1, row + 3) == kInk);
    CHECK(ctx.px(272 - 8 * 6 + 1, row + 3) == kPaper);
    // Loans 50 at x + 392 = 424; tax column x + 544 lies outside the Classic clip.
    CHECK(ctx.px(425, row + 3) == kInk);
    CHECK(ctx.px(424 - 8 * 2 + 1, row + 3) == kPaper);

    // Graph at (50, 427), h = 4 (16 px): value 3 -> step 2 (phase 2), bar 4 px high at the right (xi = 94).
    CHECK(ctx.px(95, 439) == 0xBB);
    CHECK(ctx.px(97, 439) == 0xBB);
    CHECK(ctx.px(95, 441) == 0xBB);
    CHECK(ctx.px(96, 441) == kPaper);
    CHECK(ctx.px(40, 427) == kPaper);  // backdrop left of the grid (x - 15 = 35)
    CHECK(ctx.px(50, 435) == 0xCB);    // major column
    CHECK(ctx.px(54, 430) == 0x0B);    // minor column
}

TEST_CASE("sales bar stage 2: window 71, category rows with income and expenses, series buttons",
          "[app][windows][sales]") {
    BarContext ctx;
    app::WindowManager wm;
    ctx.state().income[0][0][0] = 1000;
    ctx.state().expense[0][0][0] = 400;
    ctx.state().income[1][0][0] = 0;
    for (int age = 0; age < 12; ++age) {
        ctx.state().income[0][0][static_cast<std::size_t>(age)] = age == 0 ? 1000 : 0;
    }
    REQUIRE(ctx.umsatz(wm));
    const std::vector<std::uint8_t> stage1 = ctx.snapshot();
    REQUIRE(ctx.umsatz(wm));  // UMSATZ again: stage 2, the same window object
    CHECK(wm.size() == 1);
    CHECK(ctx.sounds.size() == 2);
    const int y = 448 - 96;
    CHECK(ctx.px(32, y) == 0xBB);
    CHECK(ctx.px(32, y - 1) != 0xBB);

    // ZUEGE row y + 38: income 10,000 at x + 240 (cells 272...), expenses 4,000 at x + 392 (424...).
    const int row = y + 38;
    CHECK(ctx.px(273, row + 3) == kInk);
    CHECK(ctx.px(272 - 8 * 5 + 1, row + 3) == kInk);  // 6th cell '1'
    CHECK(ctx.px(272 - 8 * 6 + 1, row + 3) == kPaper);
    CHECK(ctx.px(425, row + 3) == kInk);
    CHECK(ctx.px(424 - 8 * 4 + 1, row + 3) == kInk);  // 5th cell '4'
    CHECK(ctx.px(424 - 8 * 5 + 1, row + 3) == kPaper);
    // BUSSE and ANDER rows hold zeros: one cell each.
    CHECK(ctx.px(273, y + 57 + 3) == kInk);
    CHECK(ctx.px(272 - 8 + 1, y + 57 + 3) == kPaper);
    CHECK(ctx.px(273, y + 76 + 3) == kInk);

    // Graph h = 20 (80 px) at (50, y + 11); BAR series marked; clicking button 1 (ZUEGE income) marks it instead.
    CHECK(ctx.px(32 + button_x(0), y + 30) == 0xCB);
    CHECK(ctx.px(32 + button_x(1), y + 30) == 0x0B);
    CHECK(ctx.click(wm, {32 + button_x(1) + 3, y + 33}) == 1001);
    CHECK(ctx.px(32 + button_x(0), y + 30) == 0x0B);
    CHECK(ctx.px(32 + button_x(1), y + 30) == 0xCB);
    // Series 1 = trains income: 1000 at age 0 -> step 100 (phase 1): 1000 / 100 = 10 -> 40 px bar at the right.
    const int yb = y + 11 + 80;
    CHECK(ctx.px(95, yb - 40) == 0xBB);
    CHECK(ctx.px(95, yb - 41) != 0xBB);
    // Window 71 has no GESAMT button: a code beyond the stage's range does nothing.
    CHECK(wm.offer(ctx, 1010) == false);
    CHECK(ctx.px(32 + button_x(1), y + 30) == 0xCB);
}

TEST_CASE("sales bar stage 3 on a wide canvas: totals, the = column, period buttons and caption",
          "[app][windows][sales]") {
    BarContext ctx({1280, 720});
    app::WindowManager wm;
    auto& s = ctx.state();
    s.income[0][0][0] = 1000;
    s.expense[0][0][0] = 400;  // result 600 -> 6,000
    s.income[1][0][0] = 20;
    s.expense[2][0][0] = 5;
    s.income[0][1][0] = 77;  // month period: not shown while the day period is chosen
    REQUIRE(ctx.umsatz(wm));
    REQUIRE(ctx.umsatz(wm));
    REQUIRE(ctx.umsatz(wm));
    // Window 72 is 144 high above the bottom bar (y 688), at x 32 of the centred bottom bar (320 + 32), not at the
    // map view's left edge (owner report 2026-12-05).
    const int x = 352;
    const int y = 688 - 144;
    CHECK(ctx.px(x, y) == 0xBB);
    CHECK(ctx.px(x - 1, y + 3) == 0x33);
    CHECK(ctx.px(32, y + 3) == 0x33);
    // ZUEGE result at x + 544: 6,000 = five cells; the sixth is blank.
    const int row = y + 38;
    CHECK(ctx.px(x + 545, row + 3) == kInk);
    CHECK(ctx.px(x + 544 - 8 * 4 + 1, row + 3) == kInk);
    CHECK(ctx.px(x + 544 - 8 * 5 + 1, row + 3) == kPaper);
    // GESAMT (y + 95): income 1,020 -> 10,200 (six cells), expenses 405 -> 4,050, result 1,015 -> 10,150.
    CHECK(ctx.px(x + 241, y + 95 + 3) == kInk);
    CHECK(ctx.px(x + 240 - 8 * 5 + 1, y + 95 + 3) == kInk);
    CHECK(ctx.px(x + 240 - 8 * 6 + 1, y + 95 + 3) == kPaper);
    CHECK(ctx.px(x + 393, y + 95 + 3) == kInk);
    CHECK(ctx.px(x + 392 - 8 * 4 + 1, y + 95 + 3) == kInk);
    CHECK(ctx.px(x + 392 - 8 * 5 + 1, y + 95 + 3) == kPaper);
    CHECK(ctx.px(x + 545, y + 95 + 3) == kInk);
    // Day period chosen (button 13 marked), caption box under the graph.
    CHECK(ctx.px(x + button_x(13), y + 112) == 0xCB);
    CHECK(ctx.px(x + 9, y + 131) == 0xBF);

    // Month period: button 14 -> expenses/income of the month arrays, mark moves.
    CHECK(wm.offer(ctx, 1014));  // (the fake input only maps a 640 x 480 screen)
    CHECK(ctx.px(x + button_x(13), y + 112) == 0x0B);
    CHECK(ctx.px(x + button_x(14), y + 112) == 0xCB);
    // ZUEGE income of the month: 77 -> 770 (three cells) at x + 240.
    CHECK(ctx.px(x + 240 - 8 * 2 + 1, row + 3) == kInk);
    CHECK(ctx.px(x + 240 - 8 * 3 + 1, row + 3) == kPaper);
    // GESAMT 4th stage press closes the bar again.
    CHECK_FALSE(ctx.umsatz(wm));
    CHECK(wm.empty());
}

TEST_CASE("sales bar: the fourth UMSATZ click closes it and restores the map", "[app][windows][sales]") {
    BarContext ctx;
    app::WindowManager wm;
    std::fill(ctx.fb.pixels().begin(), ctx.fb.pixels().end(), std::uint8_t{0x22});
    const std::vector<std::uint8_t> before = ctx.snapshot();
    REQUIRE(ctx.umsatz(wm));
    REQUIRE(ctx.umsatz(wm));
    REQUIRE(ctx.umsatz(wm));
    CHECK(ctx.snapshot() != before);
    CHECK_FALSE(ctx.umsatz(wm));
    CHECK(wm.empty());
    CHECK(ctx.snapshot() == before);
    CHECK(ctx.map_redraws == 1);
    CHECK(ctx.sounds.size() == 4);  // every click plays TURNPAGE.VOC
    // And it opens at stage 1 again.
    REQUIRE(ctx.umsatz(wm));
    CHECK(ctx.px(32, 416) == 0xBB);
    CHECK(ctx.px(32, 415) == 0x22);
}

TEST_CASE("sales bar: redraws its content once per day, not the frame", "[app][windows][sales]") {
    BarContext ctx;
    app::WindowManager wm;
    ctx.state().cash = 1234;
    REQUIRE(ctx.umsatz(wm));
    const int row = 416 + 14;
    CHECK(ctx.px(272 - 8 * 8 + 1, row + 3) == kPaper);  // 1,234,560 would have a ninth cell: not yet
    // Frame pixel between the fields (x 300, y 418): the daily refresh leaves it alone.
    ctx.fb.put({300, 418}, 0x55);

    ctx.state().cash = 123456;  // 1,234,560 DM
    wm.hour(ctx);
    CHECK(ctx.px(272 - 8 * 8 + 1, row + 3) == kPaper);  // the hour does not refresh it
    wm.day(ctx);
    CHECK(ctx.px(272 - 8 * 8 + 1, row + 3) == kInk);
    CHECK(ctx.px(300, 418) == 0x55);

    // The graph follows the day's values too: cash at age 0 of the day period (0 -> 4 high bar after the change).
    ctx.state().cash_hist[0][0] = 3;
    wm.day(ctx);
    CHECK(ctx.px(95, 439) == 0xBB);
}

TEST_CASE("sales bar: a map redraw under it draws the window again and saves fresh pixels", "[app][windows][sales]") {
    BarContext ctx;
    app::WindowManager wm;
    REQUIRE(ctx.umsatz(wm));
    // The map view is drawn again (0x22): the bar's pixels are gone ...
    for (int y = 16; y < 448; ++y) {
        for (int x = 32; x < 480; ++x) {
            ctx.fb.put({x, y}, 0x22);
        }
    }
    CHECK(ctx.px(32, 416) == 0x22);
    wm.map_redrawn(ctx);
    CHECK(ctx.px(32, 416) == 0xBB);
    CHECK(ctx.px(40, 419) == kPaper);
    // ... and closing restores that new map, not the one from the first drawing.
    wm.close_all(ctx);
    CHECK(ctx.px(32, 416) == 0x22);
    CHECK(ctx.px(100, 430) == 0x22);
}

TEST_CASE("sales bar: it cuts the map view by its height and changes the bounds at every stage",
          "[app][windows][sales]") {
    // 3df6:1ef0: 6a1a:4B24 = 448 - 32 / 96 / 144 by stage (0x1A0, 0x160, 0x130; verified in DOSBox, COMO).
    struct CutContext : BarContext {
        [[nodiscard]] render::Rect map_view_rect() const override { return view; }
        render::Rect view{32, 16, 448, 432};
    } ctx;
    app::WindowManager wm;
    REQUIRE(ctx.umsatz(wm));
    CHECK(wm.map_view_cut() == 32);
    CHECK(ctx.bounds_changes == 1);
    REQUIRE(ctx.umsatz(wm));
    CHECK(wm.map_view_cut() == 96);
    CHECK(ctx.bounds_changes == 2);  // the stage change recomputes the bounds too
    REQUIRE(ctx.umsatz(wm));
    CHECK(wm.map_view_cut() == 144);
    CHECK(ctx.bounds_changes == 3);
    // With the view ending above the bar, a map redraw does not draw the bar again (the map left it alone).
    ctx.view = {32, 16, 448, 432 - 144};
    ctx.fb.put({32, 304}, 0x22);
    wm.map_redrawn(ctx);
    CHECK(ctx.px(32, 304) == 0x22);
    // ... but a changed layout does (dual view off, a satellite stage).
    wm.layout_changed(ctx);
    CHECK(ctx.px(32, 304) == 0xBB);
    CHECK_FALSE(ctx.umsatz(wm));  // stage 0: closed
    CHECK(wm.map_view_cut() == 0);
    CHECK(ctx.bounds_changes == 4);
}

TEST_CASE("sales bar: its hit boxes are polled with the map tables; without a game it does not open",
          "[app][windows][sales]") {
    {
        BarContext ctx;
        app::WindowManager wm;
        REQUIRE(ctx.umsatz(wm));
        std::vector<const ui::HitTable*> tables;
        wm.collect_tables(tables);
        REQUIRE(tables.size() == 1);
        CHECK(app::table_reports(*tables[0], 1000));
        CHECK_FALSE(app::table_reports(*tables[0], 1001));  // stage 1 has only BAR
        CHECK(ctx.click(wm, {32 + button_x(0) + 3, 416 + 9}) == 1000);
    }
    {
        BarContext ctx({640, 480}, false);
        app::WindowManager wm;
        const std::vector<std::uint8_t> before = ctx.snapshot();
        CHECK_FALSE(ctx.umsatz(wm));
        CHECK(wm.empty());
        CHECK(ctx.snapshot() == before);
    }
}

TEST_CASE("sales bar: its rectangle is exactly the pixels it drew, never the clip's whole width (#396)",
          "[app][windows][sales]") {
    for (const render::Size size : {render::Size{640, 480}, render::Size{1280, 720}, render::Size{1920, 1080}}) {
        for (int stage = 1; stage <= 3; ++stage) {
            CAPTURE(size.w, size.h, stage);
            BarContext ctx(size);
            app::WindowManager wm;
            for (int i = 0; i < stage; ++i) {
                REQUIRE(ctx.umsatz(wm));
            }
            const std::vector<render::Rect> rects = wm.rects();
            REQUIRE(rects.size() == 1);
            int mismatches = 0;
            for (std::int32_t y = 0; y < size.h; ++y) {
                for (std::int32_t x = 0; x < size.w; ++x) {
                    mismatches += (ctx.px(x, y) != 0x33) != rects[0].contains({x, y}) ? 1 : 0;
                }
            }
            CHECK(mismatches == 0);
        }
    }
}

TEST_CASE("sales bar: a ghost over the bar's rows covers every map pixel beside the bar and none of it (#396)",
          "[app][windows][sales][ghost]") {
    for (const render::Size size : {render::Size{640, 480}, render::Size{1280, 720}, render::Size{1920, 1080}}) {
        for (int stage = 0; stage <= 3; ++stage) {
            CAPTURE(size.w, size.h, stage);
            BarContext ctx(size);
            app::WindowManager wm;
            ctx.windows = &wm;
            for (int i = 0; i < stage; ++i) {
                REQUIRE(ctx.umsatz(wm));
            }
            const ui::MapScreenLayout l = ctx.layout();
            // Truth from the pixels: the frame pieces of the map screen, and whatever the bar drew (the canvas was
            // 0x33 everywhere before).
            const std::vector<render::Rect> frame = ui::map_ui_rects(l, ui::kLeftPanelWidth, {});
            const std::vector<std::uint8_t> ui_drawn = ctx.snapshot();
            // A refused ghost over the whole map view, dithered without a palette: every pixel of it changes.
            app::MapPreview p;
            p.area = l.map_view;
            p.before.resize({p.area.w, p.area.h}, 0x01);
            p.after.resize({p.area.w, p.area.h}, 0x02);
            app::tools::SavedPixels saved;
            app::tools::draw_ghost(ctx.fb, p, app::tools::GhostStyle::place_refused, nullptr,
                                   app::tools::map_paint_region(ctx, l.map_view), saved);
            int missing = 0;
            int on_ui = 0;
            int beside_bar = 0;
            const std::vector<render::Rect> bar = wm.rects();
            for (std::int32_t y = l.map_view.y; y < l.map_view.y + l.map_view.h; ++y) {
                for (std::int32_t x = l.map_view.x; x < l.map_view.x + l.map_view.w; ++x) {
                    const render::Point c{x, y};
                    const std::size_t i =
                        static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) + static_cast<std::size_t>(x);
                    const bool map_visible = ui_drawn[i] == 0x33 &&
                                             std::ranges::none_of(frame, [c](render::Rect r) { return r.contains(c); });
                    const bool ghost = ctx.fb.at(c) != ui_drawn[i];
                    missing += map_visible && !ghost ? 1 : 0;
                    on_ui += !map_visible && ghost ? 1 : 0;
                    // The rows of the bar, left and right of it: the band of #396.
                    const bool bar_row =
                        !bar.empty() && y >= bar[0].y && y < bar[0].y + bar[0].h && !bar[0].contains(c);
                    beside_bar += bar_row && ghost ? 1 : 0;
                }
            }
            CHECK(missing == 0);
            CHECK(on_ui == 0);
            if (stage > 0 && (bar[0].x > l.map_view.x || bar[0].x + bar[0].w < l.map_view.x + l.map_view.w)) {
                CHECK(beside_bar > 0);  // widescreen: the map shows beside the bar and carries the ghost
            }
            saved.restore(ctx.fb);
            CHECK(ctx.snapshot() == ui_drawn);
        }
    }
}
