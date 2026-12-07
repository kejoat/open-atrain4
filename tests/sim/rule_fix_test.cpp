// Rule options (sim/rules.hpp, roadmap M8.1): for every fix.* and tweak.* option, off gives the original's behaviour
// (the quirk the spec describes) and on gives the behaviour documented in the option catalogue.
#include <catch2/catch_test_macros.hpp>

#include "build_test_util.hpp"
#include "city_test_util.hpp"
#include "oa4/sim/bank.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/city/land.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/super_project.hpp"
#include "transport_test_util.hpp"

using namespace oa4::sim;
using namespace oa4::sim::transport;
using oa4::sim::test::CityFixture;
using oa4::sim::test::Line;

namespace {

std::int32_t expense(const GameState& s, Category c) {
    return s.expense[static_cast<std::size_t>(c)][0][0];
}
std::int32_t income(const GameState& s, Category c) {
    return s.income[static_cast<std::size_t>(c)][0][0];
}

RuleOptions fix(bool FixOptions::* member) {
    RuleOptions r;
    r.fix.*member = true;
    return r;
}

class FixedWorld final : public World {
public:
    std::int32_t land_row_value(unsigned /*row*/) override { return 1; }
    std::uint16_t vehicle_price(std::uint8_t /*model*/) override { return 6000; }
};

// A Line with a bus stop on road at c4 (stop cell c5) and bus slot 30 heading for it.
Vehicle& bus_line(Line& l) {
    for (std::size_t i = 2; i <= 9; ++i) {
        l.lay(i, test::kRoad);
    }
    StopTable& sb = l.net.bus_stops;
    sb.set_byte(0, kStopX, static_cast<std::uint8_t>(l.c[4].x));
    sb.set_byte(0, kStopY, static_cast<std::uint8_t>(l.c[4].y));
    sb.set_byte(0, kStopLevel, 3);
    sb.set_byte(0, kStopKind, 5);
    sb.set_byte(0, kStopNibbles, 0xEE);
    return l.vehicle(30, test::kBusModel, {3});
}

}  // namespace

// --- economy.md 14 ---

TEST_CASE("fix.economy.saturating_cash: interest, dividends, tax, repayment clamp like the bookings", "[sim][rules]") {
    for (const bool on : {false, true}) {
        const RuleOptions r = on ? fix(&FixOptions::saturating_cash) : RuleOptions{};
        GameState s;
        Events ev;
        s.cash = 1'999'999'990;
        s.min_cash = 1'000'000'000;
        economy::deposit_interest(s, ev, r);
        CHECK(s.cash == (on ? 2'000'000'000 : 2'000'999'990));
        s.cash = -999'999'990;
        s.month = 6;
        s.day = 1;
        s.tax_due = 100;
        economy::tax_payment_9h(s, ev, r);
        CHECK(s.cash == (on ? -1'000'000'000 : -1'000'000'090));
        s.cash = 1'999'999'990;
        s.month = 7;
        s.shares_held[1] = 100;
        s.share_price[1] = s.share_price2[1] = 100;
        economy::dividends(s, ev, r);  // rate 18: 900
        CHECK(s.cash == (on ? 2'000'000'000 : 2'000'000'890));
        s.cash = -999'999'990;
        s.loan_slots[0] = {.amount = 50, .due = pack_date(s.year, s.month, s.day), .rate = 8};
        bank::process_loans_11h(s, ev, r);
        CHECK(s.cash == (on ? -1'000'000'000 : -1'000'000'040));
    }
}

TEST_CASE("fix.economy.stop_upkeep_size: the stop's own size class", "[sim][rules]") {
    for (const bool on : {false, true}) {
        GameState s;
        s.stations[0].byte3 = 0x50;  // inactive station of size class 5 at the stop's index
        s.bus_stops[0] = {.active = true, .byte3 = 0x00};
        economy::station_upkeep(s, on ? fix(&FixOptions::stop_upkeep_size) : RuleOptions{});
        CHECK(expense(s, Category::buses) == (on ? 1 : 2));
    }
}

TEST_CASE("fix.economy.dividend_signed_change: a falling price lowers the rate", "[sim][rules]") {
    for (const bool on : {false, true}) {
        GameState s;
        Events ev;
        s.cash = 0;
        s.shares_held[2] = 100;
        s.share_price[2] = 100;
        s.share_price2[2] = 200;
        economy::dividends(s, ev, on ? fix(&FixOptions::dividend_signed_change) : RuleOptions{});
        // off: u16(-100) / 20 + 18 -> 28 -> 1400; on: -100 / 20 + 18 = 13 -> 650
        CHECK(s.cash == (on ? 650 : 1400));
    }
}

TEST_CASE("fix.economy.leap_day_loans: 29 February of a non-leap year is repaid on 28 February", "[sim][rules]") {
    for (const bool on : {false, true}) {
        const RuleOptions r = on ? fix(&FixOptions::leap_day_loans) : RuleOptions{};
        GameState s;
        Events ev;
        s.year = 2;  // 2 & 3 != 0: no 29 February
        s.month = 2;
        s.day = 14;
        s.loan_slots[0] = {.amount = 1000, .due = pack_date(2, 2, 29), .rate = 8};
        bank::process_loans_11h(s, ev, r);
        CHECK(ev.size() == (on ? 1U : 0U));  // reminder 14 days before
        s.day = 28;
        bank::process_loans_11h(s, ev, r);
        CHECK(s.loan_slots[0].empty() == on);
        CHECK(bank::effective_due(pack_date(4, 2, 29), r) == pack_date(4, 2, 29));  // leap year: unchanged
    }
}

TEST_CASE("fix.economy.keep_tax_on_load: a June load keeps the tax due", "[sim][rules]") {
    for (const bool on : {false, true}) {
        GameState s;
        s.month = 6;
        s.day = 1;
        s.tax_due = 500;
        economy::on_game_loaded(s, on ? fix(&FixOptions::keep_tax_on_load) : RuleOptions{});
        CHECK(s.tax_due == (on ? 500 : 0));
        s.month = 7;
        s.tax_due = 500;
        economy::on_game_loaded(s, on ? fix(&FixOptions::keep_tax_on_load) : RuleOptions{});
        CHECK(s.tax_due == 0);
    }
}

TEST_CASE("fix.economy.no_milestone_marker: unpaid tax and loans keep the milestone level", "[sim][rules]") {
    for (const bool on : {false, true}) {
        const RuleOptions r = on ? fix(&FixOptions::no_milestone_marker) : RuleOptions{};
        GameState s;
        Events ev;
        s.cash = 100;
        s.month = 6;
        s.day = 1;
        s.tax_due = 500;
        economy::tax_payment_9h(s, ev, r);
        CHECK(s.milestone_level == (on ? 0 : 0x10));
        s.milestone_level = 2;
        s.loan_slots[0] = {.amount = 1000, .due = pack_date(s.year, s.month, s.day), .rate = 8};
        bank::process_loans_11h(s, ev, r);
        CHECK(s.milestone_level == (on ? 2 : 0x11));
    }
}

TEST_CASE("fix.economy.vehicle_value_sell_mode: no x 6/10 while the dialog sells", "[sim][rules]") {
    for (const bool on : {false, true}) {
        GameState s;
        FixedWorld w;
        s.vehicle_value_discount = true;
        s.vehicle_records[0] = {.model = 18, .b = 3};
        economy::assets_monthly_valuation(s, w, on ? fix(&FixOptions::vehicle_value_sell_mode) : RuleOptions{});
        CHECK(s.vehicles == economy::vehicle_book_value(6000, 18, 3, !on));
    }
}

TEST_CASE("fix.land.last_row: row 127 is valued", "[sim][rules]") {
    for (const bool on : {false, true}) {
        GameState s;
        FixedWorld w;
        economy::land_valuation_start(s);
        for (int i = 0; i < 128 && s.land_valuation_active; ++i) {
            economy::land_valuation_row(s, w, on ? fix(&FixOptions::land_last_row) : RuleOptions{});
        }
        CHECK(s.land == (on ? 128 : 127));
    }
}

TEST_CASE("fix.land.valuation_xy: the walk starts at the counted cell", "[sim][rules]") {
    CityFixture f;
    // Player land (sprite 0x01, valued and priced 0) on x 6..15, y 2..9: the walks from (x, 5) stay on it, the
    // swapped walks from (5, x) start on ordinary cells.
    for (int y = 2; y <= 9; ++y) {
        for (int x = 6; x <= 15; ++x) {
            f.type(x, y, 1);
        }
    }
    std::int32_t swapped = 0;
    std::int32_t straight = 0;
    for (int x = 6; x <= 15; ++x) {
        swapped += city::land_price(f.c, 5, x, 1, 1);
        straight += city::land_price(f.c, x, 5, 1, 1);
    }
    CHECK(city::land_row_value(f.c, 5) == swapped);
    f.net.rules.fix.land_valuation_xy = true;
    CHECK(city::land_row_value(f.c, 5) == straight);
    CHECK(straight != swapped);
}

// --- transport.md 8 ---

TEST_CASE("fix.transport.station_track_field: 2-bit fields", "[sim][rules]") {
    Line l;
    l.station(0, 1, 0x75, 0x1D);
    const auto at = [&l](std::size_t i) {
        return train_station_at(l.net,
                                Car{static_cast<std::uint8_t>(l.c[i].x), static_cast<std::uint8_t>(l.c[i].y), 3});
    };
    CHECK(at(8) == 0);  // off: c8 reads the unmasked 7
    l.net.rules.fix.station_track_field = true;
    // 2-bit fields from bit 0: 0x75 -> 1, 1, 3, 1 (c2..c5), 0x1D -> 1, 3, 1 (c6..c8); 3 = no platform
    CHECK(at(2) == 0);
    CHECK(at(3) == 0);
    CHECK(at(4) == -1);
    CHECK(at(5) == 0);
    CHECK(at(6) == 0);
    CHECK(at(7) == -1);
    CHECK(at(8) == 0);
}

TEST_CASE("fix.transport.schedule_12_13: one-hour stop", "[sim][rules]") {
    for (const bool on : {false, true}) {
        Line l;
        l.net.rules.fix.schedule_12_13 = on;
        l.station(0, 8);
        l.net.stations.set_byte(0, kStopNibbles, 0xEC);
        Vehicle& v = l.vehicle(0, test::kTrainModel, {8});
        v.run_counter = 9;
        l.step();
        REQUIRE(l.net.counters.arrivals == 1);
        CHECK(v.countdown == (on ? 6 : 231));
    }
}

TEST_CASE("fix.transport.station_revenue_stat and boarding_cost_category", "[sim][rules]") {
    for (const bool on : {false, true}) {
        Line l;
        l.net.rules.fix.station_revenue_stat = on;
        l.station(0, 1);
        l.station(1, 8);
        Vehicle& v = l.vehicle(0, test::kTrainModel, {5});
        v.load = 37;
        v.last_x = static_cast<std::uint8_t>(l.c[1].x);
        v.last_y = static_cast<std::uint8_t>(l.c[1].y);
        for (int i = 0; i < 4; ++i) {
            l.step();
        }
        CHECK(l.net.stations.stat(1, kStatRevenue) == (on ? 91 : 366));  // R = 366, booked R / 4
    }
    for (const bool on : {false, true}) {
        Line l;
        l.net.rules.fix.boarding_cost_category = on;
        Vehicle& bus = bus_line(l);
        l.net.tables.set_u8(0x01C6 + test::kBusModel, 250);  // big bus: load 50 -> cost (2 x 5) / 4 = 2
        for (int i = 0; i < 5; ++i) {
            l.step(30);
        }
        REQUIRE(bus.load == 50);
        CHECK(expense(l.state, Category::trains) == (on ? 0 : 2));
        CHECK(expense(l.state, Category::buses) == (on ? 2 : 0));
    }
}

TEST_CASE("fix.transport.freight_income: 32-bit product", "[sim][rules]") {
    for (const bool on : {false, true}) {
        Line l;
        l.net.rules.fix.freight_income = on;
        l.station(0, 1, 0x75, 0x1D);
        l.net.map.mb[static_cast<std::size_t>(l.c[1].y) * 128 + static_cast<std::size_t>(l.c[1].x)] = 1;
        l.net.map.db[1 * 16 + 3] = 1;
        l.net.map.recount();
        l.net.tables.set_u16(0x0158 + 2 * test::kFreightModel, 30000);
        Vehicle& v = l.vehicle(0, test::kFreightModel, {5, 4, 3, 2});
        v.load = 3;
        v.last_x = static_cast<std::uint8_t>(l.c[1].x + 8);
        v.last_y = static_cast<std::uint8_t>(l.c[1].y);
        l.step();
        // off: u16(u16(90,000) x 6) / 150 >> 2 = 26; on: 540,000 / 150 >> 2 = 900
        CHECK(income(l.state, Category::trains) == (on ? 900 : 26));
    }
}

TEST_CASE("fix.transport.no_self_block: own cars do not block", "[sim][rules]") {
    Line l;
    Vehicle& v = l.vehicle(0, test::kTrainModel, {4, 5});  // the head faces its own second car
    (void)v;
    Position p = head_position(l.net.vehicles[0]);
    CHECK(follow(l.net, 0, p, FollowMode::move) == kBlocked);
    l.net.rules.fix.no_self_block = true;
    p = head_position(l.net.vehicles[0]);
    CHECK(follow(l.net, 0, p, FollowMode::move) == kMoved);
}

TEST_CASE("fix.transport.bus_sale, removal_fee and bus_on_monorail", "[sim][rules]") {
    for (const bool on : {false, true}) {
        Line l;
        l.net.rules.fix.bus_sale = on;
        REQUIRE(buy_bus(l.net, l.state, 30, test::kBusModel).ok());
        l.state.cash = 0;
        CHECK(sell_bus(l.net, l.state, 30).ok() == on);
    }
    for (const bool on : {false, true}) {
        Line l;
        l.net.rules.fix.removal_fee = on;
        l.state.cash = 5'000'000;
        REQUIRE(buy_train(l.net, l.state, 0, test::kTrainModel, 5).ok());
        REQUIRE(buy_train(l.net, l.state, 2, test::kTrainModel, 2).ok());
        REQUIRE(place_vehicle(l.net, l.state, 2, l.c[5].x, l.c[5].y, 3, false).ok());
        const ActionResult removed = remove_vehicle(l.net, l.state, l.c[4].x, l.c[4].y, 3, false, 0);
        REQUIRE(removed.ok());
        CHECK(removed.amount == (on ? 60 : 300));  // on: (6000 / 50) x 2 / 4; off: slot 0 doubled, 1200 / 4
    }
    for (const bool on : {false, true}) {
        Line l;
        l.net.rules.fix.bus_on_monorail = on;
        l.lay(5, 0x60);  // monorail piece (kind 2)
        REQUIRE(buy_bus(l.net, l.state, 30, test::kBusModel).ok());
        const Refusal r = place_vehicle(l.net, l.state, 30, l.c[5].x, l.c[5].y, 3, true).refusal;
        CHECK((r == Refusal::wrong_piece) == on);
    }
}

TEST_CASE("fix.transport.remove_on_slope: removing a vehicle standing on a slope", "[sim][rules]") {
    for (const bool on : {false, true}) {
        Line l;
        l.net.rules.fix.remove_on_slope = on;
        l.state.cash = 5'000'000;
        REQUIRE(buy_train(l.net, l.state, 0, test::kTrainModel, 2).ok());
        REQUIRE(place_vehicle(l.net, l.state, 0, l.c[5].x, l.c[5].y, 3, false).ok());
        l.lay(5, test::kSlope);  // the train now stands on a ramp piece
        const ActionResult r = remove_vehicle(l.net, l.state, l.c[5].x, l.c[5].y, 3, false, 0);
        CHECK(r.ok() == on);
        CHECK(r.refusal == (on ? Refusal::none : Refusal::wrong_piece));
        CHECK(l.net.vehicles[0].on_map() != on);
        // placing on a slope stays refused with the fix on
        REQUIRE(buy_train(l.net, l.state, 1, test::kTrainModel, 2).ok());
        l.lay(8, test::kSlope);
        CHECK(place_vehicle(l.net, l.state, 1, l.c[8].x, l.c[8].y, 3, false).refusal == Refusal::slope_or_switch);
    }
}

TEST_CASE("fix.transport.reversal_sprites: a reversal computes the codes like a move", "[sim][rules]") {
    for (const bool on : {false, true}) {
        Line l;
        l.net.rules.fix.reversal_sprites = on;
        l.lay(4, test::kSlope);
        l.lay(5, test::kSlope);
        Vehicle& v = l.vehicle(0, test::kTrainModel, {5, 4});
        v.cars[0].level = 0x13;
        v.cars[1].level = 0x23;
        reverse(l.net, 0);
        const std::uint8_t expected = car_sprite_code(l.net, 0, 0, false);
        CHECK(v.sprite_codes[0] == (on ? expected : 0));
        CHECK(expected != 0);
    }
}

TEST_CASE("fix.transport.station_stat_cap: saturate at 30,000", "[sim][rules]") {
    StopTable t(1, kStationBytes);
    t.set_stat(0, kStatRevenue, 29'000);
    t.add_stat(0, kStatRevenue, 4'096);  // off: escapes to 0x8248
    CHECK(t.stat(0, kStatRevenue) == 0x8248);
    t.set_stat(0, kStatRevenue, 29'000);
    t.add_stat(0, kStatRevenue, 4'096, true);
    CHECK(t.stat(0, kStatRevenue) == 30'000);
    t.add_stat(0, kStatRevenue, 0, true);
    CHECK(t.stat(0, kStatRevenue) == 30'000);
}

TEST_CASE("fix.transport.signed_demand: negative demand boards nobody", "[sim][rules]") {
    for (const bool on : {false, true}) {
        Line l;
        l.net.rules.fix.signed_demand = on;
        Vehicle& bus = bus_line(l);
        l.net.city.a.fill(0x23);
        l.net.city.b.fill(0x12);
        l.net.tables.set_u8(0x395E + 10, static_cast<std::uint8_t>(-10));  // demand -4
        l.net.tables.set_u8(0x3976 + 10, 5);
        for (int i = 0; i < 5; ++i) {
            l.step(30);
        }
        CHECK(bus.load == (on ? 0 : 10));
    }
    for (const bool on : {false, true}) {
        Line l;
        l.net.rules.fix.signed_demand = on;
        l.net.city.a.fill(0x23);
        l.net.city.b.fill(0x12);
        l.net.tables.set_u8(0x395E + 10, static_cast<std::uint8_t>(-100));
        l.net.tables.set_u8(0x3976 + 10, 5);
        REQUIRE(demand(l.net, l.state, l.c[10].x, l.c[10].y) < -30);
        l.lay(10, test::kPortalPiece);
        Vehicle& v = l.vehicle(0, test::kTrainModel, {9, 8});
        for (int i = 0; i < 3; ++i) {
            l.step();
        }
        REQUIRE(l.net.counters.portal_arrivals == 1);
        CHECK(v.load == (on ? 0 : 88));  // off: the negative sum wraps to a full train
    }
}

TEST_CASE("fix.construction.drag_price_overflow: 32-bit steps", "[sim][rules]") {
    // tunnel: 27 x 1300 steps = 35,100; off cut to i16 -30,436
    CHECK(drag_price(TrackTool::tunnel_rail, false, 1300, 0, 3, false).cost == -30'436LL * 50 * 1000 / 4);
    CHECK(drag_price(TrackTool::tunnel_rail, false, 1300, 0, 3, false, true).cost == 35'100LL * 50 * 1000 / 4);
    CHECK(drag_price(TrackTool::rail, false, 10, 7, 3, false, true).cost ==
          drag_price(TrackTool::rail, false, 10, 7, 3, false).cost);
}

TEST_CASE("fix.construction.super_project_cost: the Berlin line costs its real price", "[sim][rules][project]") {
    // super-projects.md 4.4: the Berlin pick P (70, 0), d = 5 (n 115, land 587, T 250).
    const ProjectCost hgv_off = super_project_cost(0, 115, 587, 250);
    const ProjectCost hgv_on = super_project_cost(0, 115, 587, 250, true);
    CHECK(hgv_on.lines == hgv_off.lines);  // every line fits; only the sum wraps
    CHECK(hgv_off.total == -68'555'000);
    CHECK(hgv_on.total == 38'114 * 2'500);  // 952,850,000 DM
    const ProjectCost sb_off = super_project_cost(1, 115, 587, 250);
    const ProjectCost sb_on = super_project_cost(1, 115, 587, 250, true);
    CHECK(sb_on.lines == std::array<std::int16_t, 5>{702, 3450, 16525, 17587, 3755});
    CHECK(sb_on.lines == sb_off.lines);
    CHECK(sb_off.total == -88'188'750);
    CHECK(sb_on.total == 42'019 * 3'750);  // 1,575,712,500 DM

    // The largest survey (128 cells, land 15 and terrain weight 6 each): single lines pass 32,767 too. The fixed
    // lines are kept as low words and read back unsigned; the total stays far below the i32 range and the cash cap.
    SuperProject r;
    r.lines = super_project_cost(1, 128, 1920, 768, true).lines;
    CHECK(project_line_value(r.lines[2], true) == 42'880);
    CHECK(project_line_value(r.lines[3], true) == 42'880);
    CHECK(project_line_value(r.lines[4], true) == 8'960);  // misc from the unwrapped lines
    CHECK(project_total(1, r, true) == 100'608 * 3'750);
    CHECK(super_project_cost(1, 128, 1920, 768, true).total == 100'608 * 3'750);
    CHECK(super_project_cost(1, 128, 1920, 768).total == 21'966 * 3'750);  // vanilla: wrapped lines and sum

    // Vanilla identity: wherever the original's arithmetic does not wrap, the fix computes the same lines and total;
    // wherever it wraps, the fixed total is positive.
    int same = 0;
    int differ = 0;
    int wrong = 0;
    for (int p = 0; p < 2; ++p) {
        for (int n = 0; n <= 128; ++n) {
            for (int land = 0; land <= 1920; land += 37) {
                for (int t = 0; t <= 768; t += 13) {
                    const ProjectCost off = super_project_cost(p, n, land, t);
                    const ProjectCost on = super_project_cost(p, n, land, t, true);
                    std::int32_t sum = 0;
                    bool fits = true;
                    for (const std::int16_t l : on.lines) {
                        sum += project_line_value(l, true);
                        fits = fits && project_line_value(l, true) <= 32'767;
                    }
                    if (fits && sum <= 32'767) {
                        (on.lines == off.lines && on.total == off.total ? same : wrong) += 1;
                    } else {
                        (on.total > 0 && on.total != off.total ? differ : wrong) += 1;
                    }
                }
            }
        }
    }
    CHECK(wrong == 0);
    CHECK(same > 0);
    CHECK(differ > 0);
}

TEST_CASE("fix.construction.super_project_cost: ACCEPT charges instead of crediting", "[sim][rules][project]") {
    for (const bool on : {false, true}) {
        test::BuildWorld w;
        w.net.rules.fix.super_project_cost = on;
        const cmd::Target t{.state = &w.state, .rules = &w.rules, .net = &w.net, .city = &w.c};
        // A plain pick (no wrap): the same lines and price with and without the fix.
        const cmd::Result picked = cmd::apply(cmd::SuperProjectPick{.project = 0, .flag = 1, .x = 10, .y = 0}, t);
        REQUIRE(picked.ok());
        CHECK(picked.amount == project_total(0, w.state.super_projects[0]));
        // The Berlin lines (HGV).
        w.state.super_projects[0].lines = {702, 1725, 15950, 16337, 3400};
        w.state.cash = 0;
        cmd::Result r = cmd::apply(cmd::SuperProjectStart{.project = 0}, t);
        if (!on) {
            REQUIRE(r.ok());
            CHECK(w.state.cash == 68'555'000);  // quirk 2: credited
            CHECK(w.state.expense[0][0][0] == -68'555'000);
            continue;
        }
        CHECK(r.reason == cmd::Reason::cannot_afford);  // 952,850,000 DM with no cash
        CHECK(w.state.super_projects[0].state == 0);
        w.state.cash = 100'000'000;
        r = cmd::apply(cmd::SuperProjectStart{.project = 0}, t);
        REQUIRE(r.ok());
        CHECK(r.amount == 95'285'000);
        CHECK(w.state.cash == 100'000'000 - 95'285'000);
        CHECK(w.state.expense[0][0][0] == 95'285'000);
        CHECK(w.state.super_projects[0].state == 1);
    }
}

TEST_CASE("fix.construction.slope_price: the full price is tested", "[sim][rules]") {
    for (const bool on : {false, true}) {
        test::BuildWorld w;
        w.net.rules.fix.slope_price = on;
        const Cell start{.x = 40, .y = 40};
        REQUIRE(track_drag(w.net, w.state,
                           {.tool = TrackTool::rail, .x = 40, .ys = 34, .view_level = 3, .dir = 1, .steps = 3}, false,
                           true)
                    .ok());
        const Cell cursor = w.step(w.step(start, 1, 3), 1, 4);
        const SlopeRequest req{
            .road = false, .variant = 1, .remove = false, .x = cursor.x, .ys = cursor.y - 6, .view_level = 3};
        w.state.cash = 5'000;  // price 10,000: a quarter fits, the full price does not
        CHECK(slope_tool(w.net, w.state, req, false, false).refused_cash == on);
    }
}

TEST_CASE("fix.construction.station_price: full price tested, failed record refunded", "[sim][rules]") {
    const Cell cursor{.x = 40, .y = 40};
    const StationRequest build{
        .bus = false, .type = 1, .remove = false, .x = cursor.x, .ys = cursor.y - 6, .view_level = 3};
    for (const bool on : {false, true}) {
        test::BuildWorld w;
        w.net.rules.fix.station_price = on;
        w.lay(w.step(cursor, 7), 5, 5, 0x41);
        w.state.cash = 50'000;  // price 120,075: a quarter fits, the full price does not
        const StationResult r = station_tool(w.net, w.state, build, false, true);
        CHECK(r.refused_cash == on);
    }
    for (const bool on : {false, true}) {
        test::BuildWorld w;
        w.net.rules.fix.station_price = on;
        w.lay(w.step(cursor, 7), 5, 5, 0x41);
        for (std::size_t i = 0; i < w.net.stations.count(); ++i) {
            w.net.stations.set_byte(i, kStopX, 1);  // every record in use: the new record fails
            w.net.stations.set_byte(i, kStopY, 1);
        }
        const std::int64_t cash = w.state.cash;
        const StationResult r = station_tool(w.net, w.state, build, false, true);
        CHECK(r.record < 0);
        CHECK(w.state.cash == (on ? cash : cash - 120'075));
        CHECK(r.booked == (on ? 0 : 120'075));
    }
}

// --- city-and-market.md 1.11 ---

TEST_CASE("fix.city.growth_period: no idle slot", "[sim][rules]") {
    CityFixture f;
    f.net.rules.fix.growth_period = true;
    f.c.state.growth_index = 99;
    city::town_growth_tick(f.c, f.state);
    CHECK(f.c.state.growth_index == 0);
}

TEST_CASE("fix.city.jitter_range_check: off-map candidates are rejected, the draws stay", "[sim][rules]") {
    // A site at the map's corner: the jitter pushes candidates to -2..128. The fix rejects them after their draws, so
    // the draw count of a visit is the same (here no try changes the map: every candidate cell is free of material).
    std::array<std::size_t, 2> draws{};
    for (const bool on : {false, true}) {
        CityFixture f;
        f.net.rules.fix.jitter_range_check = on;
        f.station(0, 1, 1, 3, 400);
        city::town_growth_site(f.c, f.state, 0);
        draws[on ? 1 : 0] = f.trace.size();
    }
    CHECK(draws[0] > 0);
    CHECK(draws[0] == draws[1]);
}

TEST_CASE("fix.city.all_building_types: entry 7 and the wider business draws", "[sim][rules]") {
    CityFixture f;
    f.net.rules.fix.all_building_types = true;
    f.set_prob(0);
    CHECK(city::choose_type(f.c, f.state, 3) == -1);
    REQUIRE(f.trace.size() == 20);
    CHECK(f.trace[0].hi == 8);  // off: 7 (entry 7 never drawn)
}

TEST_CASE("fix.city.material_check: the dry run asks for the full cost", "[sim][rules]") {
    for (const bool on : {false, true}) {
        CityFixture f;
        f.net.rules.fix.material_check = on;
        const Cell p = neighbour(f.net.tables, 40, 40, 1);
        f.pile(p.x, p.y, 2);
        CHECK(city::material_check(f.c, 40, 40, 3, 0x9D) == (on ? -1 : 0));  // costs 10, 2 there
        CHECK(f.units_at(p.x, p.y) == (on ? 2 : 0));
    }
}

TEST_CASE("fix.city.growth_view_independent: underground view does not stop growth", "[sim][rules]") {
    for (const bool on : {false, true}) {
        CityFixture f;
        f.net.rules.fix.growth_view_independent = on;
        f.c.view_level = 2;  // the active window shows the underground
        CHECK((city::growth_cell_free(f.c, 31, 31, 4, 1) != 0) == on);
    }
}

TEST_CASE("fix.city.stats_start_at_zero: hourly sums like the load-time ones", "[sim][rules]") {
    for (const bool on : {false, true}) {
        CityFixture f;
        f.net.rules.fix.stats_start_at_zero = on;
        for (std::uint32_t s = 0; s < 256; ++s) {
            f.c.tables.set_u8(city::kDsBlockWeights + s, 0);
        }
        f.c.state.block_index = 255;
        city::city_block_update_hourly(f.c, f.state);
        CHECK(f.c.state.stats.population == (on ? 0 : 1));
    }
}

// --- city-and-market.md 4 ---

TEST_CASE("fix.market.percent_overflow: 32-bit percentages", "[sim][rules]") {
    CHECK(city::percent(700, 105, false) == 79);
    CHECK(city::percent(700, 105, true) == 735);
    CHECK(city::percent(65'000, 200, true) == 65'535);
}

// #51: the price fix leaves the weekly volumes 16-bit (the original's investor pace); only the tweak widens them.
TEST_CASE("tweak.full_share_volume: weekly volumes and the investor's purchase, not fix.market.percent_overflow",
          "[sim][rules]") {
    for (const bool tweak : {false, true}) {
        CityFixture f;
        f.net.rules.fix.percent_overflow = true;
        f.net.rules.tweak.full_share_volume = tweak;
        f.c.tables.set_u16(city::kDsOutstanding, 18'500);  // A-IV, Wien start: 4,000 held, investor 4,000, slump
        f.state.shares_held[0] = 4000;
        f.c.state.market.outside_holder = 4000;
        f.state.economy_phase = 1;
        Rng rep = f.replica();
        const auto k0 = static_cast<std::uint32_t>(rep.random_range(4, 10, f.term()));
        for (unsigned i = 1; i < kCompanyCount; ++i) {
            (void)rep.random_range(4, 10, f.term());
        }
        const auto k1 = static_cast<std::uint32_t>(rep.random_range(30, 55, f.term()));
        const std::uint16_t released =
            tweak ? static_cast<std::uint16_t>(18'500U * k0 / 100U) : city::percent16(18'500, k0);
        const std::uint16_t bought = city::percent(released, k1, tweak);
        city::stock_weekly(f.c, f.state);
        CHECK(f.c.state.market.outside_holder == 4000 + bought);
        CHECK(f.c.state.market.volume[0] == released - bought);
        CHECK(f.rng.state() == rep.state());
    }
}

TEST_CASE("fix.market.takeover_check and takeover_warning", "[sim][rules]") {
    for (const bool on : {false, true}) {
        CityFixture h;
        h.net.rules.fix.takeover_check = on;
        h.state.shares_held[0] = 4000;
        h.c.state.market.outside_holder = 7000;  // all free shares: volume 0
        city::stock_weekly(h.c, h.state);
        CHECK(h.state.takeover == on);  // 6,000 > half (5,000)
    }
    for (const bool on : {false, true}) {
        CityFixture g;
        g.net.rules.fix.takeover_warning = on;
        g.c.tables.set_u16(city::kDsOutstanding, 4000);  // half 2000: 2000 - 2405 wraps without the fix
        g.state.economy_phase = 6;
        g.c.state.market.outside_holder = 1900;
        city::stock_weekly(g.c, g.state);
        CHECK(g.c.events.empty() != on);
    }
}

TEST_CASE("fix.market.sell_fee: the 1 % that is charged", "[sim][rules]") {
    for (const bool on : {false, true}) {
        CityFixture f;
        f.net.rules.fix.sell_fee = on;
        f.state.day_type = 0;
        f.state.office_hours = 0;
        f.state.shares_held[3] = 1000;
        f.state.share_price[3] = 400;
        REQUIRE(city::sell_shares(f.c, f.state, 3, 1000) == city::TradeResult::ok);
        CHECK(f.state.expense_fees == (on ? 4'000 : 140'000));
    }
}

TEST_CASE("fix.market.stock_base_prices: BASE.DAT bases", "[sim][rules]") {
    CityFixture f;
    f.c.bases.base_dat.fill(250);
    CHECK(city::effective_bases(f.c, f.state)[0] == 0);  // off: the pointer offset
    f.net.rules.fix.stock_base_prices = true;
    CHECK(city::effective_bases(f.c, f.state)[0] == 250);
}

// --- city-and-market.md 6 ---

TEST_CASE("fix.news.price_op_overflow and keep_scenario", "[sim][rules]") {
    for (const bool on : {false, true}) {
        CityFixture f;
        f.net.rules.fix.price_op_overflow = on;
        f.c.state.news.cj(0x3F) = 0x20 | 4;  // phase +2, price op 0x20
        f.state.economy_phase = 1;
        f.state.share_price[0] = 2000;
        REQUIRE(city::news_event(f.c, f.state, 0x3F) == 0x3F);
        // 2000 x 47 / 50: off (94,000 mod 65,536) / 50 = 569, on 1880; then +100
        CHECK(f.state.share_price[0] == (on ? 1980 : 669));
    }
    for (const bool on : {false, true}) {
        CityFixture f;
        f.net.rules.fix.keep_scenario = on;
        f.c.state.scenario = 10;
        f.c.state.building_prices[0] = 1000;
        (void)city::news_event(f.c, f.state, 0x40);
        CHECK(f.c.state.building_prices[0] == 1100);
        CHECK(f.c.state.scenario == (on ? 10 : 11));
    }
}

TEST_CASE("fix.news.group_counter_floor: counters stop at 0", "[sim][rules]") {
    for (const bool on : {false, true}) {
        CityFixture f;
        f.net.rules.fix.group_counter_floor = on;
        f.c.state.news.pool(4, 0) = 0xFF;
        f.c.state.news.pool(4, 1) = 0x33;
        f.c.state.news.pool(4, 2) = static_cast<std::uint8_t>((1U << 6U) | 1U);
        f.c.state.news.group[0] = 0;  // reset on 1 July while the cooldown ran
        city::news_countdown(f.c, f.state);
        CHECK(f.c.state.news.group[0] == (on ? 0 : -1));
    }
}

TEST_CASE("fix.news.summer_mask, pick_any_candidate and cooldown_replace", "[sim][rules]") {
    for (const bool on : {false, true}) {
        CityFixture h;
        h.net.rules.fix.summer_mask = on;
        h.state.season = 1;
        h.c.state.news.pool(5, 0) = 0xFF;
        h.c.state.news.pool(5, 1) = 0x33;
        h.c.state.news.pool(5, 2) = 1U << 6U;
        CHECK(city::news_pick(h.c, h.state, 1, 100) == on);
    }
    for (const bool on : {false, true}) {
        CityFixture g;
        g.net.rules.fix.pick_any_candidate = on;
        g.state.cash = 1'000'000;
        g.c.state.news.pool(0, 1) = 1;  // event 1 (cash -500,000) in group 0
        g.c.state.news.pool(5, 0) = 0x43;
        g.c.state.news.pool(5, 1) = 0x33;
        g.c.state.news.pool(5, 2) = 3U << 6U;
        REQUIRE(city::news_pick(g.c, g.state, 3, 100));
        CHECK(g.state.cash == (on ? 1'000'000 : 500'000));  // on: the only candidate (record 5) fires
        CHECK((g.c.state.news.pool(5, 2) & 0x3F) == (on ? 52 : 0));
    }
    for (const bool on : {false, true}) {
        CityFixture g;
        g.net.rules.fix.cooldown_replace = on;
        g.c.state.news.pool(5, 0) = 0x43;
        g.c.state.news.pool(5, 1) = 0x33;
        g.c.state.news.pool(5, 2) = static_cast<std::uint8_t>((3U << 6U) | 3U);  // a running cooldown 3
        g.c.state.news.pool(6, 0) = 0x43;
        g.c.state.news.pool(6, 1) = 0x2B;
        g.c.state.news.pool(6, 2) = 3U << 6U;
        REQUIRE(city::news_pick(g.c, g.state, 3, 100));
        const unsigned fired = (g.c.state.news.pool(6, 2) & 0x3F) != 0 ? 6 : 5;
        if (fired == 5) {
            CHECK((g.c.state.news.pool(5, 2) & 0x3F) == (on ? 52 : (52 | 3)));
        } else {
            CHECK((g.c.state.news.pool(6, 2) & 0x3F) == 52);
        }
    }
}

// --- tweaks ---

TEST_CASE("tweak.monthly_payment: cash on day 1, not booked as income", "[sim][rules]") {
    for (const bool on : {false, true}) {
        RuleOptions r;
        r.tweak.monthly_payment = on;
        r.tweak.monthly_payment_amount = 12'345;
        GameState s;
        FixedWorld w;
        Events ev;
        s.month = 5;
        s.day = 1;
        s.cash = 1'000'000;
        economy::daily(s, w, ev, r);
        const GameState ref = [&] {
            GameState t;
            t.month = 5;
            t.day = 1;
            t.cash = 1'000'000;
            Events e;
            FixedWorld fw;
            economy::daily(t, fw, e);
            return t;
        }();
        CHECK(s.cash - ref.cash == (on ? 12'345 : 0));
        CHECK(income(s, Category::subsidiaries) == income(ref, Category::subsidiaries));
    }
}

TEST_CASE("tweak.start_capital: the new game's cash, once; never during play (#137)", "[sim][rules]") {
    for (const bool on : {false, true}) {
        RuleOptions r;
        r.tweak.start_capital = on;
        r.tweak.start_capital_amount = 4'321;
        GameState s;
        Events ev;
        economy::start_new_game(s, null_world(), ev, {.scenario = 1}, r);
        CHECK(s.cash == (on ? 4'321 : r.params.newgame_cash));
        // A map's own start cash gives way to the tweak too.
        GameState m;
        economy::start_new_game(m, null_world(), ev, {.scenario = 1, .start_cash = 777}, r);
        CHECK(m.cash == (on ? 4'321 : 777));
        // During play nothing raises the cash again: below zero the game is lost as in the original.
        s.cash = -5;
        CHECK(economy::check_game_end(s, ev, r) == Outcome::lost);
        CHECK(s.cash == -5);
    }
}

TEST_CASE("tweak.higher_loan_limit: AKTIVA x percent / 100", "[sim][rules]") {
    GameState s;
    s.month = 4;
    s.aktiva[fiscal_column(4)] = 1'000'000;
    s.loan_slots[0].amount = 100'000;
    CHECK(bank::loan_limit(s) == 600'000);
    RuleOptions r;
    r.tweak.higher_loan_limit = true;
    r.tweak.loan_limit_percent = 150;
    CHECK(bank::loan_limit(s, r) == 1'400'000);
    s.aktiva[fiscal_column(4)] = 2'000'000'000;
    CHECK(bank::loan_limit(s, r) == 2'147'483'647);  // 64-bit product, clamped
}

TEST_CASE("tweak.bank_always_open and tweak.no_tax", "[sim][rules]") {
    GameState s;
    s.day_type = 1;
    CHECK(bank::open(s).refusal == bank::Refusal::day_type);
    RuleOptions r;
    r.tweak.bank_always_open = true;
    CHECK(bank::open(s, r).refusal == bank::Refusal::none);
    s.month = 6;
    s.day = 1;
    s.tax_due = 100;
    s.cash = 1000;
    Events ev;
    r.tweak.no_tax = true;
    economy::tax_payment_9h(s, ev, r);
    CHECK(s.cash == 1000);
    CHECK(s.tax_due == 0);
}

TEST_CASE("tweak.real_time_rng switches the random term source", "[sim][rules]") {
    Simulation plain;
    CHECK(plain.rng().source() == TermSource::game_clock);
    RuleOptions r;
    r.tweak.real_time_rng = true;
    Simulation sim{GameState{}, null_world(), Rng{}, r};
    CHECK(sim.rng().source() == TermSource::real_time);
}
