// The right panel's vehicle number grid and info (docs/roadmap/game-ui.md G13, ui.md 10) on synthetic data: pixels at
// Classic 640 x 480 and in a widescreen canvas, selecting a vehicle shows its values, the info is redrawn on panel
// events only.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <vector>

#include "../../ui/ui_test_support.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/sim/transport/network.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;
namespace net = oa4::sim::transport;

constexpr std::uint8_t kPanel = 0x0C;

app::VehicleTexts make_texts() {
    app::VehicleTexts t;
    for (std::size_t i = 0; i < t.model_name.size(); ++i) {
        t.model_name[i] = "BBBBBBB";
    }
    t.model_name[38] = "AAAAAAA";  // the freight model of the capture (DD-51)
    for (auto& s : t.state_name) {
        s = "BBBBBBB";
    }
    t.state_name[2] = "AAAAAAA";  // "IN BEWG"
    t.speed_name = {"AAAAAA", "BBBBBB", "BBBBBB"};
    t.label = {"BBBB", "BBBB", "BBB", "BBBB", "BBBB", "BBBB", "BBBB"};
    for (auto& c : t.model_colour) {
        c = 0x50;
    }
    t.model_colour[38] = 0xDB;
    t.model_colour[5] = 0xE3;
    return t;
}

// Records what the window asks of the game; the transport state is the test's own.
class PanelContext final : public app::WindowContext {
public:
    explicit PanelContext(render::Size size = {640, 480}, int stage = 3)
        : digits8(make_font(8, "123456789", "-")),
          font16(make_font(16, "A123456789", "-")),
          fmt(make_fmt(1, {})),
          fb(size, kPanel),
          stage_(stage) {
        ui::UiResources res{.fmt = &fmt, .fonts = {&font16, &font16, &digits8, &digits8}};
        desk = std::make_unique<ui::Desktop>(fb, res, test_cursor());
        desk->hide_cursor();
        // What the panel pictures hold under the choice buttons (palette index 0x0B).
        fb.fill_rect({488, 167, 49, 18}, 0x0B);
        fb.fill_rect({538, 167, 49, 18}, 0x0B);
        texts = make_texts();
        // Berlin-like state: train 1 = freight model 38 on the map, train 2 = passenger model 5 not placed.
        net::Vehicle& a = network_.vehicles[0];
        a.model = 38;
        a.flags = net::kFlagOnMap;
        a.state = 2;
        a.load = 3;  // freight: x 2 = 6
        a.cost_today = 4;
        a.income_today = 128;
        a.cars[0] = {.x = 70, .y = 50, .level = 0x13};  // head car: level 3 (low nibble)
        net::Vehicle& b = network_.vehicles[1];
        b.model = 5;
        b.state = 1;
        b.load = 5;  // passengers: x 10 = 50
        b.speed_delay = 1;
        net::Vehicle& bus = network_.vehicles[net::kFirstBusSlot];
        bus.model = 44;
        bus.flags = net::kFlagOnMap;
        bus.state = 2;
        bus.load = 2;
    }

    ui::Desktop& desktop() override { return *desk; }
    app::GameSession* session() override { return nullptr; }
    [[nodiscard]] app::Language language() const override { return app::Language::de; }
    [[nodiscard]] int satellite_stage() const override { return stage_; }
    [[nodiscard]] unsigned scenario() const override { return scenario_; }
    sim::cmd::Result issue(const sim::cmd::Command& /*c*/) override { return {}; }
    void message(int /*speaker*/, int /*dialog*/) override {}
    void own_message(const std::string& /*text*/) override {}
    bool open_window(std::string_view /*name*/) override { return false; }
    void open_legacy(app::LegacyWindow /*w*/) override {}
    void redraw_map() override {}
    void view_bounds_changed() override {}
    void play_sound(std::string_view /*clip*/) override {}
    void set_palette(std::optional<app::PaletteChoice> /*palette*/) override {}
    [[nodiscard]] const app::VehicleTexts& vehicle_texts() const override { return texts; }
    const net::Network* network() override { return &network_; }

    void follow_vehicle(int x, int y, int level) override { follows.push_back({x, y, level}); }
    void follow_vehicle_in(int window, int x, int y, int level) override {
        if (window == 0) {
            follow_vehicle(x, y, level);
        } else {
            (window == 2 ? follows_2 : follows_1).push_back({x, y, level});
        }
    }
    [[nodiscard]] std::optional<PanelPlace> split_panel(int window) const override {
        return window == 1 ? dual : (window == 2 ? third : std::nullopt);
    }
    [[nodiscard]] bool modern_ui() override { return modern; }

    std::optional<PanelPlace> dual;             // window 1's panel in the dual view
    std::optional<PanelPlace> third;            // window 2's panel with three views (#187)
    bool modern = false;                        // a Modern run (#192)
    unsigned scenario_ = 2;                     // the map number (#285)
    std::vector<std::array<int, 3>> follows_1;  // follow_vehicle_in(1, ...) calls
    std::vector<std::array<int, 3>> follows_2;  // follow_vehicle_in(2, ...) calls

    [[nodiscard]] std::uint8_t px(std::int32_t x, std::int32_t y) const { return fb.at({x, y}); }
    net::Network& vehicles() { return network_; }

    formats::BitmapFont digits8;
    formats::BitmapFont font16;
    formats::A4Fmt fmt;
    render::Framebuffer8 fb;
    std::unique_ptr<ui::Desktop> desk;
    app::VehicleTexts texts;
    std::vector<std::array<int, 3>> follows;  // follow_vehicle calls (x, y, level)

private:
    net::Network network_;
    int stage_;
};

struct Panel {
    explicit Panel(render::Size size = {640, 480}, int stage = 3, unsigned scenario = 2) : ctx(size, stage) {
        ctx.scenario_ = scenario;
        const app::WindowEntry* e = app::find_window("vehicle_panel");
        REQUIRE(e != nullptr);
        REQUIRE(wm.open(ctx, *e));
    }
    bool event(std::uint16_t code) { return wm.offer(ctx, code); }

    PanelContext ctx;
    app::WindowManager wm;
};

// Event ids of the number grid (ui.md 4.4): 0x164 + n - 1 for trains, + 30 for buses.
std::int32_t hit_id(const std::vector<const ui::HitTable*>& tables, render::Point at) {
    const auto hit = ui::hit_test(tables, at, {0, 0});
    return hit ? hit->id : -1;
}

std::uint16_t train_event(int n) {
    return static_cast<std::uint16_t>(0x164 + n - 1);
}
std::uint16_t bus_event(int n) {
    return static_cast<std::uint16_t>(0x164 + 30 + n - 1);
}

}  // namespace

TEST_CASE("vehicle panel: grid cells at Classic 640 x 480", "[app][windows][vehicle-panel]") {
    Panel p;
    const PanelContext& c = p.ctx;
    CHECK(p.wm.modal_open() == false);
    CHECK(p.wm.contains("vehicle_panel"));
    // Cell 1 (x 488, y 188, 19 x 15): the chosen vehicle, green; cell 2 normal grey 0x0B.
    CHECK(c.px(488, 188) == 0xCB);
    CHECK(c.px(506, 202 - 3) == 0xCB);
    CHECK(c.px(507, 188) == kPanel);  // the 1-pixel gap between the cells is not touched
    CHECK(c.px(508, 188) == 0x0B);
    CHECK(c.px(526, 197) == 0x0B);
    // Underlines at y + 12..14 in the model colour: vehicle 1 DB, vehicle 2 E3, empty slots none.
    for (const std::int32_t dy : {12, 13, 14}) {
        CHECK(c.px(488, 188 + dy) == 0xDB);
        CHECK(c.px(506, 188 + dy) == 0xDB);
        CHECK(c.px(508, 188 + dy) == 0xE3);
        CHECK(c.px(528, 188 + dy) == 0x0B);
    }
    CHECK(c.px(488, 188 + 11) == 0xCB);
    // The grid has 6 rows of 16 pixels; row 6 (number 26) ends at 188 + 5 * 16 + 14.
    CHECK(c.px(488, 188 + 5 * 16 + 14) == 0x0B);
    CHECK(c.px(488, 188 + 6 * 16) == kPanel);
    // Numbers: on the map black 0xBB (white 0xBF when chosen), off the map 0x0F. Number 1: glyph at (x + 6, y + 3).
    CHECK(c.px(494, 191) == 0xBF);
    // Vehicle 2 is not on the map: its number 2 is drawn in 0x0F; vehicle 3 (empty slot) too.
    CHECK(c.px(508 + 6, 191) == 0x0F);
    CHECK(c.px(528 + 6, 191) == 0x0F);
    // TRAIN button (ZÜGE) is marked, BUS (BUSSE) is not.
    CHECK(c.px(500, 170) == 0xCB);
    CHECK(c.px(550, 170) == 0x0B);
}

TEST_CASE("vehicle panel: info of the chosen vehicle at stage 3", "[app][windows][vehicle-panel]") {
    Panel p;
    const PanelContext& c = p.ctx;
    // Vehicle 1: model 38 ('A' = black), speed class HOCH ('A'), state 2 ('A'): TYP row at y 288, KM/H 307, ST 326.
    CHECK(c.px(528, 288) == 0);
    CHECK(c.px(536, 307) == 0);
    CHECK(c.px(528, 326) == 0);
    // Freight: load 3 x 2 = 6 in the GÜTER block, last cell at x 576, y 367 (cells of 8 pixels, right to left).
    CHECK(c.px(576, 367) == 0);
    // KOST and ERTRAG in number_print mode 0 (units cell, separators): cost 4 units = "40": '4' solid at 568, '0'
    // blank at 576 (y 386); income 128 units = "1,280": '1' at 544, ',' blank at 552.
    CHECK(c.px(568, 386) == 0);
    CHECK(c.px(576, 386) == kPanel);
    CHECK(c.px(544, 424) == 0);       // '1'
    CHECK(c.px(552, 424) == kPanel);  // ','
    CHECK(c.px(560, 424) == 0);       // '2'
    CHECK(c.px(568, 424) == 0);       // '8'
    CHECK(c.px(576, 424) == kPanel);
    // The left cells of the 6-cell field stay panel colour (blank cells).
    CHECK(c.px(544, 386) == kPanel);
}

TEST_CASE("vehicle panel: selecting a vehicle shows its values", "[app][windows][vehicle-panel]") {
    Panel p;
    PanelContext& c = p.ctx;
    REQUIRE(p.event(train_event(2)));
    // Cell 2 is chosen now, cell 1 back to normal; 'A' texts of vehicle 1 are gone ('B' glyphs are blank).
    CHECK(c.px(488, 188) == 0x0B);
    CHECK(c.px(508, 188) == 0xCB);
    CHECK(c.px(508 + 6, 191) == 0x0F);  // vehicle 2 is not on the map: its number stays 0x0F (only 0xBB turns white)
    CHECK(c.px(528, 288) == kPanel);    // TYP: model 5 -> 'B' blank
    CHECK(c.px(536, 307) == kPanel);    // speed class 1 -> 'B'
    CHECK(c.px(528, 326) == kPanel);    // state 1 -> 'B'
    // Passengers: load 5 x 10 = 50: '5' solid at 568, '0' blank at 576; the label row is the passenger one.
    CHECK(c.px(568, 367) == 0);
    CHECK(c.px(576, 367) == kPanel);
    CHECK(c.px(568, 386) == kPanel);  // cost 0
    CHECK(c.px(576, 386) == kPanel);
}

TEST_CASE("vehicle panel: TRAIN / BUS choice, bus grid and bus info", "[app][windows][vehicle-panel]") {
    Panel p;
    const PanelContext& c = p.ctx;
    REQUIRE(p.event(0xDD));         // BUSSE
    CHECK(c.px(500, 170) == 0x0B);  // ZÜGE no longer marked (the unmarked button is the picture's grey)
    CHECK(c.px(550, 170) == 0xCB);
    // Bus 1 (slot 30) is on the map and chosen; 20 buses: numbers 21..30 have no slot, their cells show a dash in
    // 0x0D (1822:1ada, capture panels/18).
    CHECK(c.px(488, 188) == 0xCB);
    CHECK(c.px(488, 188 + 4 * 16 - 2) == 0x0B);
    CHECK(c.px(488, 188 + 4 * 16) == 0x0B);
    CHECK(c.px(488 + 6, 188 + 4 * 16 + 3) == 0x0D);
    CHECK(c.px(488 + 4 * 20 + 6, 188 + 5 * 16 + 3) == 0x0D);
    CHECK(c.px(488, 188 + 12) == c.texts.model_colour[44]);
    // Bus 2 and the info of bus 1: load 2 x 10 = 20 passengers: '2' solid at 568.
    REQUIRE(p.event(bus_event(2)));
    CHECK(c.px(508, 188) == 0xCB);
    // Bus 2 is an empty slot: "     -" (DS:0x384F) for KM/H, the load, KOST and ERTRAG, the dash in the last cell.
    CHECK(c.px(568, 367) == kPanel);
    CHECK(c.px(576, 367) == 0);
    CHECK(c.px(576, 307) == 0);
    CHECK(c.px(576, 386) == 0);
    CHECK(c.px(576, 424) == 0);
    REQUIRE(p.event(bus_event(1)));
    CHECK(c.px(568, 367) == 0);
    REQUIRE(p.event(0xDC));  // back to trains: train 1 is still the chosen train
    CHECK(c.px(488, 188) == 0xCB);
}

TEST_CASE("vehicle panel: the info is redrawn on panel events only", "[app][windows][vehicle-panel]") {
    Panel p;
    PanelContext& c = p.ctx;
    CHECK(c.px(568, 386) == 0);  // cost 40
    // The simulation changes the vehicle: the clock, hours and days leave the info as it was (ui.md 10).
    c.vehicles().vehicles[0].cost_today = 0;
    c.vehicles().vehicles[0].load = 0;
    p.wm.hour(c);
    p.wm.day(c);
    CHECK(c.px(568, 386) == 0);
    CHECK(c.px(576, 367) == 0);
    // A click on the info box (0xDF, x 538..586, y 289..306) redraws it.
    REQUIRE(p.event(0xDF));
    CHECK(c.px(568, 386) == kPanel);
    CHECK(c.px(576, 367) == kPanel);
}

TEST_CASE("vehicle panel: hit tables of the stages", "[app][windows][vehicle-panel]") {
    {
        Panel p;  // stage 3: five columns, both buttons, the info box
        std::vector<const ui::HitTable*> tables;
        p.wm.collect_tables(tables);
        REQUIRE(tables.size() == 1);
        CHECK(app::table_reports(*tables[0], 0xDC));
        CHECK(app::table_reports(*tables[0], 0xDD));
        CHECK(app::table_reports(*tables[0], 0xDF));
        CHECK(app::table_reports(*tables[0], train_event(1)));
        CHECK(app::table_reports(*tables[0], train_event(30)));
        CHECK_FALSE(app::table_reports(*tables[0], train_event(31)));
        CHECK(hit_id(tables, {509, 190}) == train_event(2));
        CHECK(hit_id(tables, {507, 190}) == -1);  // the gap between two cells
        CHECK(hit_id(tables, {540, 300}) == 0xDF);
        CHECK(hit_id(tables, {480 + 56, 170}) == 0xDC);  // TRAIN is x_sat + 8..56 at stage 3
    }
    {
        Panel p({640, 480}, 2);  // stage 2: two columns, only TRAIN / BUS toggle button 0xDC, no info
        std::vector<const ui::HitTable*> tables;
        p.wm.collect_tables(tables);
        REQUIRE(tables.size() == 1);
        CHECK(app::table_reports(*tables[0], 0xDC));
        CHECK_FALSE(app::table_reports(*tables[0], 0xDD));
        CHECK_FALSE(app::table_reports(*tables[0], 0xDF));
        // TRAIN is x_sat + 8..46 at stage 2 (3df6:0096), not 8..56 as at stage 3.
        CHECK(hit_id(tables, {544 + 46, 170}) == 0xDC);
        CHECK(hit_id(tables, {544 + 47, 170}) != 0xDC);
        CHECK(hit_id(tables, {544 + 56, 170}) != 0xDC);
        const std::int32_t x = 544 + 8;  // x_sat of stage 2
        CHECK(p.ctx.px(x, 188) == 0xCB);
        CHECK(p.ctx.px(x + 20, 188) == 0x0B);
        CHECK(p.ctx.px(x + 40, 188) == kPanel);  // no third column
        REQUIRE(p.event(0xDC));                  // toggles to buses
        CHECK(p.ctx.px(x, 188) == 0xCB);
    }
    {
        Panel p({640, 480}, 1);  // stage 1: nothing
        std::vector<const ui::HitTable*> tables;
        p.wm.collect_tables(tables);
        CHECK(tables.empty());
        CHECK(p.ctx.px(488, 188) == kPanel);
    }
}

TEST_CASE("vehicle panel (#285): scenario 1 blocks the TRAIN / BUS toggle at stage 2 (3df6:13c4)",
          "[app][windows][vehicle-panel]") {
    const std::int32_t x = 544 + 20;  // inside the TRAIN button of stage 2
    {
        Panel p({640, 480}, 2);  // another map: the toggle works
        CHECK(p.ctx.px(x, 170) == 0xCB);
        REQUIRE(p.event(0xDC));
        CHECK(p.ctx.px(x, 170) == 0x0B);
    }
    {
        Panel p({640, 480}, 2, 1);  // map 1: nothing happens
        CHECK(p.ctx.px(x, 170) == 0xCB);
        REQUIRE(p.event(0xDC));
        CHECK(p.ctx.px(x, 170) == 0xCB);
    }
    {
        Panel p({640, 480}, 3, 1);  // stage 3: each button sets its own choice, also on map 1
        REQUIRE(p.event(0xDD));
        CHECK(p.ctx.px(550, 170) == 0xCB);
        REQUIRE(p.event(0xDC));
        CHECK(p.ctx.px(500, 170) == 0xCB);
    }
    {
        Panel p({640, 480}, 2, 1);
        p.ctx.modern = true;  // Modern: not blocked
        REQUIRE(p.event(0xDC));
        CHECK(p.ctx.px(x, 170) == 0x0B);
    }
}

TEST_CASE("vehicle panel: widescreen keeps the layout, the panels run to the screen bottom",
          "[app][windows][vehicle-panel]") {
    Panel p({1280, 720});
    const std::int32_t xs = 1280 - 160;  // right anchored
    const PanelContext& c = p.ctx;
    CHECK(c.px(xs + 8, 188) == 0xCB);
    CHECK(c.px(xs + 8 + 20, 188) == 0x0B);
    CHECK(c.px(xs + 8 + 40 + 20, 188 + 12) == 0x0B);  // number 4 is an empty slot
    CHECK(c.px(xs + 8 + 4, 288) == kPanel);
    CHECK(c.px(xs + 8 + 40, 288) == 0);  // TYP value of vehicle 1
    // Nothing is drawn below the info (the lengthened panel is the screen frame's, not this window's).
    CHECK(c.px(xs + 8, 500) == kPanel);
    CHECK(c.px(xs + 8, 700) == kPanel);
    std::vector<const ui::HitTable*> tables;
    p.wm.collect_tables(tables);
    REQUIRE(tables.size() == 1);
    CHECK(hit_id(tables, {xs + 8 + 21, 190}) == train_event(2));
}

TEST_CASE("vehicle panel: a redraw of the whole screen draws the panel again", "[app][windows][vehicle-panel]") {
    Panel p;
    PanelContext& c = p.ctx;
    REQUIRE(p.event(train_event(2)));
    c.fb.fill(kPanel);  // the screen frame was drawn anew
    p.wm.screen_redrawn(c);
    CHECK(c.px(508, 188) == 0xCB);  // the choice is kept
    CHECK(c.px(528, 288) == kPanel);
    CHECK(c.px(568, 367) == 0);
}

TEST_CASE("vehicle panel: closes at once without a game", "[app][windows][vehicle-panel]") {
    struct NoGame final : app::WindowContext {
        NoGame() : fb({640, 480}, 0), fmt(make_fmt(1, {})) {
            desk = std::make_unique<ui::Desktop>(fb, ui::UiResources{.fmt = &fmt, .fonts = {}}, test_cursor());
        }
        ui::Desktop& desktop() override { return *desk; }
        app::GameSession* session() override { return nullptr; }
        [[nodiscard]] app::Language language() const override { return app::Language::de; }
        [[nodiscard]] int satellite_stage() const override { return 3; }
        sim::cmd::Result issue(const sim::cmd::Command& /*c*/) override { return {}; }
        void message(int /*s*/, int /*d*/) override {}
        void own_message(const std::string& /*t*/) override {}
        bool open_window(std::string_view /*n*/) override { return false; }
        void open_legacy(app::LegacyWindow /*w*/) override {}
        void redraw_map() override {}
        void view_bounds_changed() override {}
        void play_sound(std::string_view /*c*/) override {}
        void set_palette(std::optional<app::PaletteChoice> /*p*/) override {}
        render::Framebuffer8 fb;
        formats::A4Fmt fmt;
        std::unique_ptr<ui::Desktop> desk;
    } ctx;
    app::WindowManager wm;
    CHECK_FALSE(wm.open(ctx, *app::find_window("vehicle_panel")));
    CHECK(wm.empty());
}

TEST_CASE("vehicle panel: picking a vehicle on the map moves the view to its head car",
          "[app][windows][vehicle-panel]") {
    Panel p;
    PanelContext& c = p.ctx;
    CHECK(c.follows.empty());  // opening the panel moves nothing
    REQUIRE(p.event(train_event(2)));
    CHECK(c.follows.empty());  // train 2 is not on the map (1177:2f66 tests bit 0 of the record)
    REQUIRE(p.event(train_event(1)));
    REQUIRE(c.follows.size() == 1);
    CHECK(c.follows[0] == std::array<int, 3>{70, 50, 3});
    REQUIRE(p.event(0xDD));  // the TRAIN / BUS choice alone moves nothing
    CHECK(c.follows.size() == 1);
}

TEST_CASE("vehicle panel: a train waiting outside the map is followed only in Classic (#192)",
          "[app][windows][vehicle-panel]") {
    Panel p;
    PanelContext& c = p.ctx;
    net::Vehicle& v = c.vehicles().vehicles[0];
    v.flags = static_cast<std::uint8_t>(net::kFlagOnMap | net::kFlagOutside);
    v.cars[0] = {.x = 126, .y = 54, .level = 4};  // on the portal cell in the edge band
    // Classic: the original jumps to the portal (verified headless DOSBox, COMO).
    REQUIRE(p.event(train_event(1)));
    REQUIRE(c.follows.size() == 1);
    CHECK(c.follows[0] == std::array<int, 3>{126, 54, 4});
    // Modern: the view stays; the number is still chosen and its info shown.
    c.modern = true;
    REQUIRE(p.event(train_event(1)));
    CHECK(c.follows.size() == 1);
    // Back on the map, Modern follows again.
    v.flags = net::kFlagOnMap;
    REQUIRE(p.event(train_event(1)));
    CHECK(c.follows.size() == 2);
}

TEST_CASE("vehicle panel: window 1's grid in the dual view, with its own codes and choice (3df6:034e(1))",
          "[app][windows][vehicle-panel]") {
    Panel p;
    PanelContext& c = p.ctx;
    // Dual view on with window 1 at stage 3, its panel at x_sat 192 (split 352): the window draws that panel's grid.
    c.dual = app::WindowContext::PanelPlace{.x_sat = 192, .stage = 3};
    c.fb.fill_rect({200, 167, 49, 18}, 0x0B);  // the choice buttons of window 1's panel picture
    c.fb.fill_rect({250, 167, 49, 18}, 0x0B);
    p.wm.panel_redrawn(c, 1);
    CHECK(c.px(192 + 8, 188) == 0xCB);       // number 1 chosen in window 1 too
    CHECK(c.px(192 + 8 + 20, 188) == 0x0B);  // number 2
    CHECK(c.px(192 + 20, 170) == 0xCB);      // its TRAIN button
    // Window 1's codes: grid 50 further (0x196 + n - 1), TRAIN / BUS / info + 5. Window 0's choice stays.
    std::vector<const ui::HitTable*> tables;
    p.wm.collect_tables(tables);
    CHECK(hit_id(tables, {192 + 8 + 20 + 2, 190}) == 0x196 + 1);
    CHECK(hit_id(tables, {192 + 60, 170}) == 0xE2);
    CHECK(hit_id(tables, {480 + 8 + 20 + 2, 190}) == train_event(2));
    REQUIRE(p.event(0x196));  // number 1 of window 1: it follows in window 1 (1177:2f66(1, 1))
    CHECK(c.follows.empty());
    CHECK(c.follows_1 == std::vector<std::array<int, 3>>{{70, 50, 3}});
    REQUIRE(p.event(0x196 + 1));  // number 2 is not on the map: chosen, no follow
    CHECK(c.px(192 + 8 + 20, 188) == 0xCB);
    CHECK(c.px(192 + 8, 188) == 0x0B);
    CHECK(c.px(480 + 8, 188) == 0xCB);  // window 0's grid keeps number 1
    // Dual view off: window 1's boxes leave the tables.
    c.dual.reset();
    p.wm.panel_redrawn(c, 1);
    tables.clear();
    p.wm.collect_tables(tables);
    CHECK(hit_id(tables, {192 + 8 + 20 + 2, 190}) == -1);
}

TEST_CASE("vehicle panel (#187): window 2's grid with three views, its own codes and choice",
          "[app][windows][vehicle-panel]") {
    Panel p;
    PanelContext& c = p.ctx;
    // Three views: window 2's panel at x_sat 32 (stage 3), window 1's at 192.
    c.dual = app::WindowContext::PanelPlace{.x_sat = 192, .stage = 3};
    c.third = app::WindowContext::PanelPlace{.x_sat = 32, .stage = 3};
    c.fb.fill_rect({40, 167, 49, 18}, 0x0B);
    c.fb.fill_rect({90, 167, 49, 18}, 0x0B);
    p.wm.panel_redrawn(c, 2);
    CHECK(c.px(32 + 8, 188) == 0xCB);   // number 1 chosen in window 2
    CHECK(c.px(32 + 20, 170) == 0xCB);  // its TRAIN button
    // Window 2's codes: the number grid 0x740 + n - 1, TRAIN / BUS / info 0x7DC / 0x7DD / 0x7DF.
    std::vector<const ui::HitTable*> tables;
    p.wm.collect_tables(tables);
    CHECK(hit_id(tables, {32 + 8 + 20 + 2, 190}) == 0x740 + 1);
    CHECK(hit_id(tables, {32 + 60, 170}) == 0x7DD);
    CHECK(hit_id(tables, {192 + 8 + 20 + 2, 190}) == 0x196 + 1);  // window 1's grid keeps its codes
    REQUIRE(p.event(0x740));                                      // number 1 of window 2: it follows in window 2
    CHECK(c.follows.empty());
    CHECK(c.follows_1.empty());
    CHECK(c.follows_2 == std::vector<std::array<int, 3>>{{70, 50, 3}});
    REQUIRE(p.event(0x7DD));  // BUS of window 2: its bus grid 0x75E...
    tables.clear();
    p.wm.collect_tables(tables);
    CHECK(hit_id(tables, {32 + 8 + 2, 190}) == 0x75E);
    CHECK(hit_id(tables, {192 + 8 + 2, 190}) == 0x196);  // window 1 still shows trains
    // Three views off: window 2's boxes leave the tables.
    c.third.reset();
    p.wm.panel_redrawn(c, 2);
    tables.clear();
    p.wm.collect_tables(tables);
    CHECK(hit_id(tables, {32 + 8 + 20 + 2, 190}) == -1);
}
