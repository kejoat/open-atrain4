// Package G3: the schedule windows 34 / 39 with the month window 28 and the departure-time chooser 23 (ui.md 16.4,
// transport.md 4.10) at Classic 640 x 480 on synthetic data. The stop list is the route trace of the simulation (a
// shuttle on a straight line between two stations). Pixel tests: the selected vehicle and row green, the month marks.
// Behaviour: the action, time, VERLÄNGERN, LÖSCHEN and platform buttons issue schedule_stop, the name button
// vehicle_rename through the text input, SPEZIAL schedule_months; the state equals the same commands run directly.
#include <catch2/catch_test_macros.hpp>

#include "../../../src/app/src/tools/vehicle_ui.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/portal.hpp"
#include "oa4/sim/transport/schedule.hpp"
#include "vehicle_test_context.hpp"

namespace {

using namespace oa4;
using namespace oa4::g3test;
namespace tr = sim::transport;

constexpr tr::Cell kStart{.x = 40, .y = 40};

void name_station(sim::test::BuildWorld& w, std::size_t i, const std::string& name) {
    for (std::size_t k = 0; k < name.size(); ++k) {
        w.net.stations.set_byte(i, 0x10 + k, static_cast<std::uint8_t>(name[k]));
    }
}

// Rail along direction 5 from (40, 40), ten cells; station 0's platform on the first cell, station 1's on the last
// (anchor one cell before, orientation 5); train slot 0 (one car) in the middle heading for station 1.
void setup_line_model(sim::test::BuildWorld& w, unsigned model) {
    w.lay(kStart, 5, 10, 0x41);
    const std::array<tr::Cell, 2> anchors{w.step(kStart, 1), w.step(kStart, 5, 8)};
    for (std::size_t i = 0; i < anchors.size(); ++i) {
        w.net.stations.set_byte(i, tr::kStopX, static_cast<std::uint8_t>(anchors[i].x));
        w.net.stations.set_byte(i, tr::kStopY, static_cast<std::uint8_t>(anchors[i].y));
        w.net.stations.set_byte(i, tr::kStopLevel, 3);
        w.net.stations.set_byte(i, tr::kStopKind, 5);
        w.net.stations.set_byte(i, tr::kStationTrack, 0x01);
        for (std::size_t k = tr::kStopNibbles; k < tr::kStopNibbles + 16; ++k) {
            w.net.stations.set_byte(i, k, 0xEE);
        }
        name_station(w, i, "STATION " + std::to_string(i));
    }
    w.net.stations.set_stat(0, tr::kStatPassengers, 12);
    w.state.cash = 100'000'000;
    REQUIRE(tr::buy_train(w.net, w.state, 0, model, 2).ok());
    tr::Vehicle& v = w.net.vehicles[0];
    const tr::Cell head = w.step(kStart, 5, 5);
    v.flags = tr::kFlagOnMap;
    v.cars_n = 1;
    v.cars[0] = {.x = static_cast<std::uint8_t>(head.x), .y = static_cast<std::uint8_t>(head.y), .level = 3};
    v.dirs.fill(5);
    v.state = 2;
}
void setup_line(sim::test::BuildWorld& w) {
    setup_line_model(w, 18);
}
// #200: a freight train (model 33) on the line, tweak.freight_stop_control on or off.
void setup_freight(sim::test::BuildWorld& w, bool on) {
    setup_line_model(w, 33);
    w.rules.tweak.freight_stop_control = on;
    w.net.rules.tweak.freight_stop_control = on;
}
void setup_freight_on(sim::test::BuildWorld& w) {
    setup_freight(w, true);
}

// #192: a rail line from (40, 12) to the top edge (direction 7) with a player portal on its edge cell (Modern rules)
// and station 0 on the sixth cell; train slot 0 (one car) drives out through the station into the portal and waits
// outside the map.
constexpr tr::Cell kPortalLineStart{.x = 40, .y = 12};
tr::Cell portal_station(const sim::test::BuildWorld& w) {
    return w.step(kPortalLineStart, 7, 6);
}
void setup_outside(sim::test::BuildWorld& w) {
    w.state.cash = 100'000'000;
    w.net.rules.modern_construction = true;
    w.net.rules.tweak.player_portals = true;
    const tr::DragResult r = tr::track_drag(w.net, w.state,
                                            {.tool = tr::TrackTool::rail,
                                             .x = kPortalLineStart.x,
                                             .ys = kPortalLineStart.y - 6,
                                             .view_level = 3,
                                             .dir = 7,
                                             .steps = 12},
                                            false, true);
    REQUIRE(r.ok());
    const tr::Cell edge = w.step(kPortalLineStart, 7, 12);
    REQUIRE(edge.y == 0);
    REQUIRE(tr::portal_build(w.net, w.state, edge.x, edge.y, 3, false, false).ok());
    const tr::Cell platform = portal_station(w);
    const tr::Cell anchor = w.step(platform, 3);  // the platform is the anchor's neighbour in orientation 7
    w.net.stations.set_byte(0, tr::kStopX, static_cast<std::uint8_t>(anchor.x));
    w.net.stations.set_byte(0, tr::kStopY, static_cast<std::uint8_t>(anchor.y));
    w.net.stations.set_byte(0, tr::kStopLevel, 3);
    w.net.stations.set_byte(0, tr::kStopKind, 7);
    w.net.stations.set_byte(0, tr::kStationTrack, 0x01);
    for (std::size_t k = tr::kStopNibbles; k < tr::kStopNibbles + 16; ++k) {
        w.net.stations.set_byte(0, k, 0xEE);
    }
    name_station(w, 0, "PORTAL");
    REQUIRE(tr::buy_train(w.net, w.state, 0, 18, 2).ok());
    tr::Vehicle& v = w.net.vehicles[0];
    const tr::Cell head = w.step(platform, 7, 2);  // past the station, heading for the portal
    v.flags = tr::kFlagOnMap;
    v.cars_n = 1;
    v.cars[0] = {.x = static_cast<std::uint8_t>(head.x), .y = static_cast<std::uint8_t>(head.y), .level = 3};
    v.dirs.fill(7);
    v.state = 2;
    for (int i = 0; i < 40 && w.net.counters.portal_arrivals == 0; ++i) {
        tr::vehicle_step(w.net, w.state, 0);
    }
    REQUIRE(w.net.counters.portal_arrivals == 1);
    REQUIRE((v.flags & tr::kFlagOutside) != 0);
    REQUIRE(v.cars[0].y == 0);  // on the portal cell: outside the original's test x, y 1..124
}

// Runs train 0 back in until its head is two cells past the station inland; returns the station stops on the way.
std::uint64_t arrivals_on_return(sim::test::BuildWorld& w) {
    const std::uint64_t before = w.net.counters.arrivals;
    const tr::Cell past = w.step(portal_station(w), 3, 2);
    tr::Vehicle& v = w.net.vehicles[0];
    for (int i = 0; i < 2000 && !(v.cars[0].x == past.x && v.cars[0].y == past.y); ++i) {
        tr::vehicle_step(w.net, w.state, 0);
    }
    REQUIRE((v.flags & tr::kFlagOutside) == 0);
    REQUIRE(v.cars[0].x == past.x);
    REQUIRE(v.cars[0].y == past.y);
    return w.net.counters.arrivals - before;
}

render::Point button(int x, int y, int w = 10, int h = 6) {
    return {16 + x + w, 16 + y + h};
}
const render::Point kName = button(106, 106, 40, 10);
const render::Point kPass = button(164, 149, 9, 10);
const render::Point kReverse = button(206, 149, 9, 10);
const render::Point kDepart = button(231, 149, 9, 10);
const render::Point kOneHour = button(259, 133, 20, 5);
const render::Point kSet = button(259, 157, 20, 5);
const render::Point kSetAll = button(259, 169, 20, 5);
const render::Point kSpecial = button(217, 36, 40, 10);
const render::Point kExtend = button(217, 78, 40, 10);
const render::Point kDelete = button(217, 58, 40, 10);
const render::Point kPlatformUp = button(139, 138, 8, 10);
render::Point row(int r) {
    return {40 + 60, 205 + 19 * r + 9};
}
// Windows 23 and 28 open at (232, 74) (36bd:0004 / 36bd:36a2).
constexpr render::Point kChooser{232, 74};
// Window 23: the cell of hour h, 6 x 4 cells of 56 x 18 with 2-pixel gaps from (8, 30) (hit grid DS:0x470C).
render::Rect hour_cell(int h) {
    return {kChooser.x + 8 + 58 * (h % 6), kChooser.y + 30 + 20 * (h / 6), 56, 18};
}
render::Point hour(int h) {
    const render::Rect c = hour_cell(h);
    return {c.x + 28, c.y + 9};
}
// Window 28: month button m (0..11), A4.FMT boxes (8 + 24 m, 34) 25 x 19, so neighbours share a column.
render::Point month(int m) {
    return {kChooser.x + 8 + 24 * m + 12, kChooser.y + 34 + 9};
}

void open_schedule(G3Context& ctx) {
    app::tools::schedule_selection() = {};
    REQUIRE(ctx.open("tool_train_schedule"));
}

std::vector<std::string> issued_text(const G3Context& ctx) {
    std::vector<std::string> out;
    for (const cmd::Command& c : ctx.issued) {
        out.push_back(cmd::to_string(c));
    }
    return out;
}

}  // namespace

TEST_CASE("schedule window: the stop list is the route trace; row and vehicle marked", "[app][tools][g3]") {
    G3Context ctx;
    setup_line(ctx.world);
    const tr::StopList trace = tr::stop_list(ctx.world.net, 0, ctx.world.state.hour, ctx.world.state.sub_tick);
    REQUIRE(trace.result == 0);
    REQUIRE(trace.count == 3);
    REQUIRE(trace.rows[0].station == 1);
    open_schedule(ctx);
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule"});
    // Train 1 green in the 10 x 3 grid at (8, 54); train 2 grey.
    CHECK(ctx.at(16 + 8 + 1, 16 + 54 + 1) == kGreen);
    CHECK(ctx.at(16 + 8 + 21, 16 + 54 + 1) == kGrey);
    // Row 0 green, the others grey; the column gaps keep the window colour.
    CHECK(ctx.at(40 + 2, 205 + 2) == kGreen);
    CHECK(ctx.at(40 + 2, 224 + 2) == kGrey);
    CHECK(ctx.at(40 + 112, 205 + 2) == 0x0F);
    // Row 1 (station 0, a one-hour stop): the small AV mark 'r' at x 242 and DP 't' at x 306, glyph rows from y + 1;
    // the platform's last cell at x 160, the times from x 200, glyph rows from y + 3 (36bd:12ac).
    CHECK(ctx.at(242, 224 + 1 + 5) == 0xBB);
    CHECK(ctx.at(306, 224 + 1 + 5) == 0xBB);
    CHECK(ctx.at(160, 224 + 3) == 0xBB);
    CHECK(ctx.at(160, 224 + 2) == kGrey);
    CHECK(ctx.at(200, 224 + 3) == 0xBB);
    // Scroll bar (337a:02fa): the list fits, so the white thumb with its 0x90 outline fills the track 225..335.
    CHECK(ctx.at(24, 225) == 0x90);
    CHECK(ctx.at(30, 280) == kWhite);
    CHECK(ctx.at(36, 335) == 0x90);
    // Rows past the list's end: 0x0F with a 0x0B outline (36bd:12ac).
    CHECK(ctx.at(40 + 2, 205 + 19 * 3 + 2) == 0x0F);
    CHECK(ctx.at(40, 205 + 19 * 3 + 2) == kGrey);
    // Row 1 is station 0: its passengers 12 (units cell: 120) are shown with the last cell at x 568, row y 53
    // (36bd:1748).
    ctx.click(row(1));
    CHECK(ctx.at(40 + 2, 205 + 2) == kGrey);
    CHECK(ctx.at(40 + 2, 224 + 2) == kGreen);
    CHECK(ctx.at(568, 53 + 5) == 0x00);
    CHECK(ctx.issued.empty());
    ctx.click({300, 400}, ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("schedule window: a long station name shows its first 12 characters (#165)", "[app][tools][g3][parity]") {
    G3Context ctx;
    setup_line(ctx.world);
    name_station(ctx.world, 1, std::string(16, 'K'));  // 'K' is a solid 8 x 16 glyph of the test font
    open_schedule(ctx);
    // Row 0 (station 1, selected: green cells): the name from x 48, glyph rows from y + 3. The 12th character fills
    // x 136..143; x 144..151 (where a 13th would go, up to the platform cell's edge) keeps the cell colour, like the
    // original.
    const std::int32_t y = 205 + 3 + 5;
    CHECK(ctx.at(48, y) != kGreen);  // ink
    CHECK(ctx.at(48 + 8 * 11 + 7, y) != kGreen);
    for (std::int32_t x = 48 + 8 * 12; x <= 151; ++x) {
        CAPTURE(x);
        CHECK(ctx.at(x, y) == kGreen);
    }
}

TEST_CASE("schedule window: the mouse wheel scrolls the stop list like the arrows", "[app][tools][g3][wheel]") {
    G3Context ctx;
    setup_line(ctx.world);
    open_schedule(ctx);
    CHECK(ctx.manager.wheel(ctx, -1, {300, 300}));  // down
    CHECK(app::tools::schedule_selection().first_row == 1);
    CHECK(ctx.manager.wheel(ctx, 1, {300, 300}));  // up
    CHECK(app::tools::schedule_selection().first_row == 0);
    CHECK(ctx.manager.wheel(ctx, 1, {300, 300}));  // already at the top
    CHECK(app::tools::schedule_selection().first_row == 0);
}

TEST_CASE("schedule window: action and time buttons issue schedule_stop", "[app][tools][g3]") {
    G3Context ctx;
    setup_line(ctx.world);
    open_schedule(ctx);
    ctx.click(kPass);     // row 0: DURCH
    ctx.click(kReverse);  // row 0: UMKEHR
    ctx.click(row(1));
    ctx.click(kSet);
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule", "schedule_hours"});
    ctx.click(hour(17));
    CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule"});
    ctx.click(kOneHour);
    ctx.click(kDepart);  // row 1: AB
    ctx.click(row(0));
    ctx.click(kSetAll);
    ctx.click(hour(6));
    const std::vector<std::string> expected{
        cmd::to_string(cmd::ScheduleStop{.slot = 0, .edit = 0, .row = 0, .value = 0}),
        cmd::to_string(cmd::ScheduleStop{.slot = 0, .edit = 0, .row = 0, .value = 2}),
        cmd::to_string(cmd::ScheduleStop{.slot = 0, .edit = 1, .row = 1, .value = 17}),
        cmd::to_string(cmd::ScheduleStop{.slot = 0, .edit = 0, .row = 1, .value = 4}),
        cmd::to_string(cmd::ScheduleStop{.slot = 0, .edit = 0, .row = 1, .value = 3}),
        cmd::to_string(cmd::ScheduleStop{.slot = 0, .edit = 2, .row = 0, .value = 6})};
    CHECK(issued_text(ctx) == expected);
    CHECK(ctx.world.net.vehicles[0].diagram_id == 0);  // AB on station 0
    CHECK((ctx.world.net.stations.byte(0, tr::kStopNibbles) & 0x0F) == 6);
    CHECK(ctx.messages.empty());
    CHECK(same_state_as_commands(ctx, ctx.issued, setup_line));
}

TEST_CASE("schedule window: VERLAENGERN rows travel with the next command; LOESCHEN, platform", "[app][tools][g3]") {
    G3Context ctx;
    setup_line(ctx.world);
    open_schedule(ctx);
    ctx.click(row(1));
    ctx.click(kExtend);  // an empty row at 1: no command yet, the list shows it
    CHECK(ctx.issued.empty());
    CHECK(app::tools::schedule_selection().extend == 0xFFFFFF01U);
    ctx.click(kDelete);      // LÖSCHEN of the empty row 1, with the VERLÄNGERN row in the command
    ctx.click(kPlatformUp);  // station 0 has no second platform: the command does nothing
    REQUIRE(ctx.issued.size() == 2);
    CHECK(cmd::to_string(ctx.issued[0]) ==
          cmd::to_string(cmd::ScheduleStop{
              .slot = 0, .edit = 3, .row = 1, .value = 0, .extend = static_cast<std::int32_t>(0xFFFFFF01U)}));
    CHECK(cmd::to_string(ctx.issued[1]) == cmd::to_string(cmd::ScheduleStop{.slot = 0, .edit = 4, .row = 1}));
    CHECK(app::tools::schedule_selection().extend == 0xFFFFFFFFU);
    CHECK(same_state_as_commands(ctx, ctx.issued, setup_line));
}

TEST_CASE("schedule window: the name button renames the vehicle through the text input", "[app][tools][g3]") {
    G3Context ctx;
    setup_line(ctx.world);
    open_schedule(ctx);
    ctx.click(kName);
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule", "text_input"});
    const render::Point at{120, 143};
    ctx.click({at.x + 10 + 13 * (23 % 13) + 6, at.y + 40 + 18 * (23 / 13) + 9});  // grid cell 23: X
    ctx.click({at.x + 188 + 10, at.y + 40 + 5});                                  // OK
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule"});
    REQUIRE(ctx.issued.size() == 1);
    REQUIRE(std::holds_alternative<cmd::VehicleRename>(ctx.issued[0]));
    const std::string name = cmd::name_text(std::get<cmd::VehicleRename>(ctx.issued[0]).name);
    CHECK(name.find('X') != std::string::npos);
    CHECK(app::tools::vehicle_name(ctx.world.net.vehicles[0]) == name);
}

TEST_CASE("schedule window: SPEZIAL toggles months with schedule_months", "[app][tools][g3]") {
    G3Context ctx;
    setup_line(ctx.world);
    open_schedule(ctx);
    ctx.click(kSpecial);
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule", "schedule_months"});
    // Every month runs: all twelve buttons green, at (232, 74) like the original (capture 2026-12-06).
    const std::int32_t x3 = kChooser.x + 8 + 24 * 2;  // month 3's box: window x 56..80, month 2's 32..56
    const std::int32_t y = kChooser.y + 34 + 2;
    CHECK(ctx.at(kChooser.x + 8 + 2, y) == kGreen);
    CHECK(ctx.at(x3 + 2, y) == kGreen);
    ctx.click(month(2));
    ctx.move({600, 400});  // no hover over the buttons for the pixel checks
    REQUIRE(ctx.issued.size() == 1);
    CHECK(cmd::to_string(ctx.issued[0]) == cmd::to_string(cmd::ScheduleMonths{.slot = 0, .mask = 4}));
    CHECK(ctx.world.net.vehicles[0].month_mask == 4);
    // The click recolours only button 3 (1822:1362 with the range 2..2), the column shared with button 2 included.
    CHECK(ctx.at(x3 + 2, y) == kGrey);
    CHECK(ctx.at(x3, y) == kGrey);
    CHECK(ctx.at(x3 - 1, y) == kGreen);
    ctx.click({600, 400}, ui::Button::right);
    CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule"});
    // Opened again: only the running months are recoloured, in order, so button 2 turns the shared column green.
    ctx.click(kSpecial);
    ctx.move({600, 400});
    CHECK(ctx.at(x3 + 2, y) == kGrey);
    CHECK(ctx.at(x3, y) == kGreen);
    CHECK(ctx.at(x3 + 24, y) == kGreen);
    ctx.click({600, 400}, ui::Button::right);
    CHECK(same_state_as_commands(ctx, ctx.issued, setup_line));
}

TEST_CASE("schedule window: window 23 lists the hours like 36bd:00c2 with an inverting hover", "[app][tools][g3]") {
    G3Context ctx;
    setup_line(ctx.world);
    open_schedule(ctx);
    ctx.click(row(1));
    ctx.click(kSet);
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule", "schedule_hours"});
    ctx.move({600, 400});
    // "HH:00" in ASC16L (the test font draws the left column of every digit) from (X + 16 + 58 i, Y + 31 + 20 j),
    // glyph rows 2 below; no cell boxes.
    for (const int h : {0, 7, 23}) {
        const std::int32_t x = kChooser.x + 16 + 58 * (h % 6);
        const std::int32_t gy = kChooser.y + 31 + 20 * (h / 6) + 2 + 5;
        CHECK(ctx.at(x, gy) == 0xBB);
        CHECK(ctx.at(x - 1, gy) != 0xBB);
    }
    ctx.desk->show_cursor();  // the hover needs a visible cursor (3 x 3 test picture at the mouse)
    const render::Rect c = hour_cell(10);
    const std::uint8_t before = ctx.at(c.x, c.y);
    const std::uint8_t outside = ctx.at(c.x - 1, c.y);
    ctx.move(hour(10));  // flags 0x0B: style 0, every pixel i of the cell becomes 255 - i
    CHECK(ctx.at(c.x, c.y) == static_cast<std::uint8_t>(255 - before));
    CHECK(ctx.at(c.x + c.w - 1, c.y + c.h - 1) == static_cast<std::uint8_t>(255 - before));
    CHECK(ctx.at(c.x - 1, c.y) == outside);
    ctx.click({600, 400}, ui::Button::right);  // cancel: no command
    CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule"});
    CHECK(ctx.issued.empty());
}

TEST_CASE("schedule window: the bus schedule opens nothing without buses", "[app][tools][g3]") {
    G3Context ctx;
    setup_line(ctx.world);
    app::tools::schedule_selection() = {};
    const std::vector<std::uint8_t> before(ctx.fb.pixels().begin(), ctx.fb.pixels().end());
    CHECK_FALSE(ctx.open("tool_bus_schedule"));
    CHECK(ctx.manager.empty());
    CHECK(std::vector<std::uint8_t>(ctx.fb.pixels().begin(), ctx.fb.pixels().end()) == before);
}

TEST_CASE("schedule window: every opening shows the first placed vehicle", "[app][tools][g3]") {
    // ui_get_event 2965:01e0: event 0x104 sets the slot to the first bought train whose head car stands at x and y
    // 1..124, whatever was shown before; without one nothing opens.
    G3Context ctx;
    setup_line(ctx.world);
    REQUIRE(tr::buy_train(ctx.world.net, ctx.world.state, 1, 18, 2).ok());  // bought, not placed
    app::tools::schedule_selection() = {};
    app::tools::schedule_selection().slot = 1;
    REQUIRE(ctx.open("tool_train_schedule"));
    CHECK(app::tools::schedule_selection().slot == 0);
    CHECK(ctx.at(16 + 8 + 1, 16 + 54 + 1) == kGreen);
    // A grid click on the unplaced train 2 changes nothing (36bd:082a).
    ctx.click({16 + 8 + 20 + 9, 16 + 54 + 7});
    CHECK(app::tools::schedule_selection().slot == 0);
    ctx.click({300, 400}, ui::Button::right);
    REQUIRE(ctx.manager.empty());
    // Train 1's head off the map: no placed train, the window does not open.
    ctx.world.net.vehicles[0].cars[0].x = 0;
    CHECK_FALSE(ctx.open("tool_train_schedule"));
    CHECK(ctx.manager.empty());
}

TEST_CASE("schedule window: Classic opens nothing for a train waiting outside the map (#192)", "[app][tools][g3]") {
    // The original (verified headless DOSBox, COMO): a train behind a portal is skipped when the window opens and a
    // grid click on it does nothing; no message.
    G3Context ctx;
    setup_outside(ctx.world);
    app::tools::schedule_selection() = {};
    const std::vector<std::uint8_t> before(ctx.fb.pixels().begin(), ctx.fb.pixels().end());
    CHECK_FALSE(ctx.open("tool_train_schedule"));
    CHECK(ctx.manager.empty());
    CHECK(ctx.messages.empty());
    CHECK(std::vector<std::uint8_t>(ctx.fb.pixels().begin(), ctx.fb.pixels().end()) == before);
    // The original's route trace (3a59:0528) refuses a stopped vehicle at no station with error 3; the Modern trace
    // steps it out of its wait instead.
    ctx.world.net.rules.modern_construction = false;
    const tr::StopList classic = tr::stop_list(ctx.world.net, 0, ctx.world.state.hour, ctx.world.state.sub_tick);
    CHECK(classic.result == -2);
    CHECK(classic.error == 3);
    ctx.world.net.rules.modern_construction = true;
    const tr::StopList modern = tr::stop_list(ctx.world.net, 0, ctx.world.state.hour, ctx.world.state.sub_tick);
    CHECK(modern.result >= 0);
    CHECK(modern.rows[0].station == 0);
}

TEST_CASE("schedule window: Modern edits the schedule of a train outside the map; it applies on its return (#192)",
          "[app][tools][g3]") {
    G3Context ctx;
    ctx.modern = true;
    setup_outside(ctx.world);
    const tr::StopList trace = tr::stop_list(ctx.world.net, 0, ctx.world.state.hour, ctx.world.state.sub_tick);
    REQUIRE(trace.rows[0].station == 0);  // the first stop after the return (Modern trace, transport.md 4.10)
    open_schedule(ctx);
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule"});
    CHECK(app::tools::schedule_selection().slot == 0);
    CHECK(ctx.at(16 + 8 + 1, 16 + 54 + 1) == kGreen);  // train 1 chosen
    // The note: a white bar with a grey outline, 24 letters + 8 wide, centred at the top of the network map (328, 235).
    const std::int32_t x = 328 + (255 - (8 * 24 + 8)) / 2;
    CHECK(ctx.at(x, 237) == kGrey);
    CHECK(ctx.at(x + 1, 238) == kWhite);
    CHECK(ctx.at(x + 8 * 24 + 8 - 1, 237 + 19) == kGrey);
    CHECK(ctx.at(x - 1, 238) != kWhite);
    // Row 0 (station 0) becomes DURCH: an ordinary schedule_stop, accepted.
    ctx.click(kPass);
    REQUIRE(ctx.issued.size() == 1);
    CHECK(cmd::to_string(ctx.issued[0]) == cmd::to_string(cmd::ScheduleStop{.slot = 0, .edit = 0, .row = 0}));
    CHECK(ctx.messages.empty());
    CHECK((ctx.world.net.stations.byte(0, tr::kStopNibbles) & 0x0F) == 15);
    CHECK(same_state_as_commands(ctx, ctx.issued, setup_outside));
    ctx.click({300, 400}, ui::Button::right);
    REQUIRE(ctx.manager.empty());
    // Back on the map the train passes the station; without the edit it stops there.
    CHECK(arrivals_on_return(ctx.world) == 0);
    sim::test::BuildWorld other;
    setup_outside(other);
    CHECK(arrivals_on_return(other) == 1);
}

TEST_CASE("schedule window: Modern shows no note for a train on the map (#192)", "[app][tools][g3]") {
    G3Context ctx;
    ctx.modern = true;
    setup_line(ctx.world);
    open_schedule(ctx);
    const std::int32_t x = 328 + (255 - (8 * 24 + 8)) / 2;
    CHECK(ctx.at(x + 1, 238) != kWhite);
    // --- #200: per-stop freight toggles L / A (tweak.freight_stop_control) ---

    namespace {
    // Toggle k (0 L, 1 A) of row r: 10 x 18 at x 131 / 142 (ui.md 16.4.2).
    render::Point toggle(int r, int k) {
        return {131 + 11 * k + 5, 205 + 19 * r + 9};
    }
    }  // namespace

    TEST_CASE("schedule window #200: switch off or a passenger train keeps the original rows",
              "[app][tools][g3][freight200]") {
        for (const int variant : {0, 1}) {
            CAPTURE(variant);
            G3Context ctx;
            if (variant == 0) {
                setup_freight(ctx.world, false);  // a freight train, switch off
            } else {
                setup_line(ctx.world);  // a passenger train, switch on
                ctx.world.rules.tweak.freight_stop_control = true;
                ctx.world.net.rules.tweak.freight_stop_control = true;
            }
            open_schedule(ctx);
            // The name cell runs to x 151 and the name starts at x 48: 'A' of "STATION 1" (solid test glyph) at 64..71.
            CHECK(ctx.at(130, 224 + 2) == kGrey);
            CHECK(ctx.at(151, 224 + 2) == kGrey);
            CHECK(ctx.at(66, 224 + 5) == 0xBB);
            CHECK(ctx.at(60, 224 + 5) == kGrey);
            // A click where the toggles would be selects the row.
            ctx.click(toggle(1, 1));
            CHECK(ctx.issued.empty());
            CHECK(app::tools::schedule_selection().row == 1);
            CHECK(ctx.at(130, 224 + 2) == kGreen);
        }
    }

    TEST_CASE("schedule window #200: a freight train's rows get the L / A toggles", "[app][tools][g3][freight200]") {
        G3Context ctx;
        setup_freight_on(ctx.world);
        open_schedule(ctx);
        // Name cell 40..129 with the name from x 42 (11 characters): 'A' at 58..65; the gap at 130 in the window
        // colour.
        CHECK(ctx.at(60, 224 + 5) == 0xBB);
        CHECK(ctx.at(129, 224 + 2) == kGrey);
        CHECK(ctx.at(130, 224 + 2) == 0x0F);
        CHECK(ctx.at(141, 224 + 2) == 0x0F);
        // Both allowed (the automatic rule): green toggles, the letter in white (the A of the solid test font).
        CHECK(ctx.at(131, 224 + 1) == kGreen);
        CHECK(ctx.at(142, 224 + 1) == kGreen);
        CHECK(ctx.at(144, 224 + 5) == kWhite);
        // Also in the selected row 0, and the empty rows show empty cells.
        CHECK(ctx.at(131, 205 + 1) == kGreen);
        CHECK(ctx.at(144, 205 + 5) == kWhite);
        CHECK(ctx.at(135, 205 + 19 * 3 + 2) == 0x0F);
        CHECK(ctx.at(131, 205 + 19 * 3 + 2) == kGrey);  // outline

        // A of row 1 (station 0): unload off -> freight_stop, the toggle in the window colour with a grey letter.
        ctx.click(toggle(1, 1));
        REQUIRE(ctx.issued.size() == 1);
        CHECK(cmd::to_string(ctx.issued[0]) ==
              cmd::to_string(cmd::FreightStop{.slot = 0, .stop = 0, .load = 1, .unload = 0}));
        CHECK(ctx.world.net.freight.blocked[0][0] == tr::FreightStops::kNoUnload);
        CHECK(app::tools::schedule_selection().row == 1);
        CHECK(ctx.at(142, 224 + 1) == 0x0F);
        CHECK(ctx.at(144, 224 + 5) == kGrey);
        CHECK(ctx.at(131, 224 + 1) == kGreen);
        // Rows 0 and 2 are station 1: unchanged.
        CHECK(ctx.at(142, 205 + 1) == kGreen);
        // L of row 1: load off too; then A on again.
        ctx.click(toggle(1, 0));
        ctx.click(toggle(1, 1));
        REQUIRE(ctx.issued.size() == 3);
        CHECK(cmd::to_string(ctx.issued[1]) ==
              cmd::to_string(cmd::FreightStop{.slot = 0, .stop = 0, .load = 0, .unload = 0}));
        CHECK(cmd::to_string(ctx.issued[2]) ==
              cmd::to_string(cmd::FreightStop{.slot = 0, .stop = 0, .load = 0, .unload = 1}));
        CHECK(ctx.world.net.freight.blocked[0][0] == tr::FreightStops::kNoLoad);
        CHECK(ctx.at(131, 224 + 1) == 0x0F);
        CHECK(ctx.at(142, 224 + 1) == kGreen);
        CHECK(ctx.messages.empty());
        CHECK(same_state_as_commands(ctx, ctx.issued, setup_freight_on));
        // A click on an empty row's toggle is a plain row click (nothing issued).
        ctx.click(toggle(4, 0));
        CHECK(ctx.issued.size() == 3);
    }
