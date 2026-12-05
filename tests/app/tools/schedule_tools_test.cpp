// Package G3: the schedule windows 34 / 39 with the month window 28 and the departure-time chooser 23 (ui.md 16.4,
// transport.md 4.6) at Classic 640 x 480 on synthetic data. Pixel tests: the selected vehicle and stop row green,
// the month marks. Behaviour: DURCH / NACH / UMKEHR / 1 STUNDE / SETZEN / ALLE SET issue schedule_set with the
// departure nibble, PM and TURN bits of the original's record, SPEZIAL issues schedule_months; the state equals the
// same commands run directly.
#include <catch2/catch_test_macros.hpp>

#include "../../../src/app/src/tools/vehicle_ui.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "vehicle_test_context.hpp"

namespace {

using namespace oa4;
using namespace oa4::g3test;
namespace tr = sim::transport;

// Three stations (AS 0, 1, 3; record 2 unused) with the maps' default schedule 0xEE, and train slot 0 bought.
void setup_stations(sim::test::BuildWorld& w) {
    const std::array<int, 3> records{0, 1, 3};
    for (const int r : records) {
        const auto i = static_cast<std::size_t>(r);
        w.net.stations.set_byte(i, tr::kStopX, static_cast<std::uint8_t>(20 + r));
        w.net.stations.set_byte(i, tr::kStopY, 20);
        w.net.stations.set_byte(i, tr::kStopLevel, 3);
        const std::string name = "STATION " + std::to_string(r);
        for (std::size_t k = 0; k < name.size(); ++k) {
            w.net.stations.set_byte(i, 0x10 + k, static_cast<std::uint8_t>(name[k]));
        }
        for (std::size_t k = tr::kStopNibbles; k < tr::kStopNibbles + 16; ++k) {
            w.net.stations.set_byte(i, k, 0xEE);
        }
    }
    w.net.stations.set_stat(3, tr::kStatPassengers, 12);
    w.state.cash = 100'000'000;
    REQUIRE(tr::buy_train(w.net, w.state, 0, 18, 2).ok());
}

render::Point button(int x, int y, int w = 10, int h = 6) {
    return {16 + x + w, 16 + y + h};
}
const render::Point kPass = button(164, 149, 9, 10);
const render::Point kReverse = button(206, 149, 9, 10);
const render::Point kOneHour = button(259, 133, 20, 5);
const render::Point kSet = button(259, 157, 20, 5);
const render::Point kSetAll = button(259, 169, 20, 5);
const render::Point kSpecial = button(217, 36, 40, 10);
render::Point row(int r) {
    return {40 + 60, 205 + 19 * r + 9};
}
// Window 23 at (124, 166): hour h of the two rows of twelve.
render::Point hour(int h) {
    return {124 + 12 + 28 * (h % 12) + 13, 166 + 40 + 28 * (h / 12) + 10};
}

void open_schedule(G3Context& ctx) {
    app::tools::schedule_selection() = {};
    REQUIRE(ctx.open("tool_train_schedule"));
}

}  // namespace

TEST_CASE("schedule window: vehicle and first stop marked, statistics of the stop", "[app][tools][g3]") {
    G3Context ctx;
    setup_stations(ctx.world);
    open_schedule(ctx);
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule"});
    // Train 1 green in the 10 x 3 grid at (8, 54); train 2 grey.
    CHECK(ctx.at(16 + 8 + 1, 16 + 54 + 1) == kGreen);
    CHECK(ctx.at(16 + 8 + 21, 16 + 54 + 1) == kGrey);
    // Row 0 green, rows 1..2 grey (stations), row 3 grey (empty).
    CHECK(ctx.at(40 + 2, 205 + 2) == kGreen);
    CHECK(ctx.at(40 + 2, 224 + 2) == kGrey);
    CHECK(ctx.at(40 + 2, 262 + 2) == kGrey);
    // The column gaps keep the window colour.
    CHECK(ctx.at(40 + 112, 205 + 2) == 0x0F);
    // Selecting row 2 (AS record 3): its passengers 12 x 10 = 120 are shown with the last cell at x 572.
    ctx.click(row(2));
    CHECK(ctx.at(40 + 2, 205 + 2) == kGrey);
    CHECK(ctx.at(40 + 2, 243 + 2) == kGreen);
    CHECK(ctx.at(16 + 556, 16 + 35 + 5) == 0x00);
    CHECK(ctx.issued.empty());
    ctx.click({300, 400}, ui::Button::right);
    CHECK(ctx.manager.empty());
}

TEST_CASE("schedule window: the mouse wheel scrolls the stop list like the arrows", "[app][tools][g3][wheel]") {
    G3Context ctx;
    setup_stations(ctx.world);
    open_schedule(ctx);
    CHECK(ctx.manager.wheel(ctx, -1, {300, 300}));  // down
    CHECK(app::tools::schedule_selection().first_row == 1);
    CHECK(ctx.manager.wheel(ctx, 1, {300, 300}));  // up
    CHECK(app::tools::schedule_selection().first_row == 0);
    CHECK(ctx.manager.wheel(ctx, 1, {300, 300}));  // already at the top
    CHECK(app::tools::schedule_selection().first_row == 0);
}

TEST_CASE("schedule window: the stop buttons issue schedule_set like the original's record", "[app][tools][g3]") {
    G3Context ctx;
    setup_stations(ctx.world);
    open_schedule(ctx);
    ctx.click(kPass);
    ctx.click(kReverse);
    ctx.click(row(1));
    ctx.click(kSet);
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule", "schedule_hours"});
    ctx.click(hour(17));
    CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule"});
    ctx.click(kOneHour);
    ctx.click(row(0));
    ctx.click(kSetAll);
    ctx.click(hour(6));
    const std::vector<std::string> expected{
        cmd::to_string(cmd::ScheduleSet{.slot = 0, .stop = 0, .departure = 15, .pm = 0, .turn = 0}),
        cmd::to_string(cmd::ScheduleSet{.slot = 0, .stop = 0, .departure = 14, .pm = 0, .turn = 1}),
        cmd::to_string(cmd::ScheduleSet{.slot = 0, .stop = 1, .departure = 5, .pm = 1, .turn = 0}),
        cmd::to_string(cmd::ScheduleSet{.slot = 0, .stop = 1, .departure = 14, .pm = 0, .turn = 0}),
        cmd::to_string(cmd::ScheduleSet{.slot = 0, .stop = 0, .departure = 6, .pm = 0, .turn = 1}),
        cmd::to_string(cmd::ScheduleSet{.slot = 0, .stop = 1, .departure = 6, .pm = 0, .turn = 0}),
        cmd::to_string(cmd::ScheduleSet{.slot = 0, .stop = 3, .departure = 6, .pm = 0, .turn = 0})};
    std::vector<std::string> got;
    for (const cmd::Command& c : ctx.issued) {
        got.push_back(cmd::to_string(c));
    }
    CHECK(got == expected);
    // AS byte 0x2A (slot 0: low nibble) of record 0 = 6, TURN bit 0 set.
    CHECK((ctx.world.net.stations.byte(0, tr::kStopNibbles) & 0x0F) == 6);
    CHECK((ctx.world.net.stations.byte(0, tr::kStopTurn) & 1) == 1);
    CHECK(ctx.messages.empty());
    CHECK(same_state_as_commands(ctx, ctx.issued, setup_stations));
}

TEST_CASE("schedule window: SPEZIAL toggles months with schedule_months", "[app][tools][g3]") {
    G3Context ctx;
    setup_stations(ctx.world);
    open_schedule(ctx);
    ctx.click(kSpecial);
    REQUIRE(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule", "schedule_months"});
    // Every month runs: all twelve buttons green.
    CHECK(ctx.at(152 + 8 + 2, 166 + 34 + 2) == kGreen);
    ctx.click({152 + 8 + 24 * 2 + 12, 166 + 34 + 9});  // month 3
    REQUIRE(ctx.issued.size() == 1);
    CHECK(cmd::to_string(ctx.issued[0]) == cmd::to_string(cmd::ScheduleMonths{.slot = 0, .mask = 4}));
    CHECK(ctx.world.net.vehicles[0].month_mask == 4);
    CHECK(ctx.at(152 + 8 + 24 * 2 + 2, 166 + 34 + 2) == kGrey);
    ctx.click({600, 400}, ui::Button::right);
    CHECK(ctx.manager.names() == std::vector<std::string_view>{"tool_train_schedule"});
    CHECK(same_state_as_commands(ctx, ctx.issued, setup_stations));
}

TEST_CASE("schedule window: the bus schedule opens nothing without buses", "[app][tools][g3]") {
    G3Context ctx;
    setup_stations(ctx.world);
    app::tools::schedule_selection() = {};
    const std::vector<std::uint8_t> before(ctx.fb.pixels().begin(), ctx.fb.pixels().end());
    CHECK_FALSE(ctx.open("tool_bus_schedule"));
    CHECK(ctx.manager.empty());
    CHECK(std::vector<std::uint8_t>(ctx.fb.pixels().begin(), ctx.fb.pixels().end()) == before);
}
