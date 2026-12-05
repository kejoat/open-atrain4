// Rule patches reach the simulation (roadmap M8.6): the spec keys through RuleParams (RuleOptions::params), the EXE
// keys through the tables (RuleSet::apply_to). One test per area: economy, bank, transport models, construction prices,
// market, news. Vanilla stays the default of every value.
#include <catch2/catch_test_macros.hpp>
#include <initializer_list>
#include <string>
#include <utility>

#include "city_test_util.hpp"
#include "oa4/sim/bank.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "transport_test_util.hpp"

using namespace oa4::sim;
namespace tr = oa4::sim::transport;
using oa4::sim::test::CityFixture;
using oa4::sim::test::Line;

namespace {

using Patch = std::initializer_list<std::pair<const char*, std::int64_t>>;

// A set with the EXE keys present (synthetic tables) and the patched values.
RuleSet patched_set(Patch patch, const tr::Tables& tt, const city::CityTables& ct) {
    RuleSet set = RuleSet::vanilla(&tt, &ct);
    for (const auto& [key, value] : patch) {
        std::string error;
        INFO(key << " = " << value << ": " << error);
        REQUIRE(set.set(key, value, &error));
    }
    return set;
}

// Rule options carrying the spec keys of `patch` (no EXE needed).
RuleOptions patched_options(Patch patch) {
    RuleSet set = RuleSet::vanilla(nullptr, nullptr);
    for (const auto& [key, value] : patch) {
        std::string error;
        INFO(key << " = " << value << ": " << error);
        REQUIRE(set.set(key, value, &error));
    }
    RuleOptions rules;
    rules.params = set.params();
    return rules;
}

}  // namespace

TEST_CASE("params: the defaults are the vanilla spec keys and every spec key has its own slot", "[sim][rules][patch]") {
    const RuleSet vanilla = RuleSet::vanilla(nullptr, nullptr);
    CHECK(vanilla.params() == RuleParams{});
    std::size_t spec_keys = 0;
    for (const RuleDef& d : RuleSet::catalogue()) {
        if (d.source != RuleSource::spec) {
            continue;
        }
        ++spec_keys;
        // Change exactly this key: the params must differ from the defaults, and going back must equal them again.
        RuleSet changed = vanilla;
        const std::int64_t other = d.constant != d.max ? d.constant + 1 : d.constant - 1;
        INFO(d.key);
        REQUIRE(changed.set(d.key, other));
        CHECK_FALSE(changed.params() == RuleParams{});
        REQUIRE(changed.set(d.key, d.constant));
        CHECK(changed.params() == RuleParams{});
    }
    CHECK(spec_keys > 100);
}

TEST_CASE("economy: patched values change the game end, taxes, upkeep, dividends and the new game",
          "[sim][economy][rules][patch]") {
    Events ev;
    {  // win cash and milestone threshold
        const RuleOptions rules =
            patched_options({{"economy.win_cash", 500'000'000}, {"economy.milestone.0.up", 1000}});
        GameState s;
        s.cash = 500'000'000;
        CHECK(economy::check_game_end(s, ev, rules) == Outcome::won);
        s.cash = 400'000'000;
        CHECK(economy::check_game_end(s, ev, rules) == Outcome::running);
        CHECK(s.milestone_level == 1);  // the first cash milestone (100 million) is now 1000 units
        GameState vanilla;
        vanilla.cash = 500'000'000;
        CHECK(economy::check_game_end(vanilla, ev) == Outcome::running);
    }
    {  // income tax = profit / divisor + minimum
        const RuleOptions rules =
            patched_options({{"economy.tax.income_divisor", 4}, {"economy.tax.income_minimum", 7}});
        GameState s;
        s.month = 5;
        s.income[0][2][0] = 1000;
        economy::balance_sheet_update(s, rules);
        CHECK(s.income_tax == 257);
        economy::balance_sheet_update(s);
        CHECK(s.income_tax == 510);  // vanilla: 1000 / 2 + 10
    }
    {  // station upkeep
        const RuleOptions rules =
            patched_options({{"economy.upkeep.station.small", 10}, {"economy.upkeep.stop.small", 4}});
        GameState s;
        s.stations[0] = {.active = true, .byte3 = 0, .word3a = 0};
        s.bus_stops[0].active = true;
        economy::station_upkeep(s, rules);
        CHECK(s.expense[0][0][0] == 10);
        CHECK(s.expense[1][0][0] == 4);
    }
    {  // dividend = held x per_share x rate / 100
        const RuleOptions rules = patched_options({{"economy.dividend.per_share", 100}});
        GameState a;
        GameState b;
        a.shares_held[0] = b.shares_held[0] = 100;
        a.share_price[0] = b.share_price[0] = 500;
        a.share_price2[0] = b.share_price2[0] = 500;
        Events e1;
        Events e2;
        economy::dividends(a, e1, rules);
        economy::dividends(b, e2);
        CHECK(e1.back().a == 2 * e2.back().a);
    }
    {  // new game cash and the map divisor
        const RuleOptions rules =
            patched_options({{"economy.newgame.cash", 7'000'000}, {"economy.newgame.map_divisor", 2}});
        GameState s;
        s.land_sum = 100;
        economy::start_new_game(s, null_world(), ev, {.stammkapital = 40'000'000}, rules);
        CHECK(s.stammkapital == 20'000'000);
        CHECK(s.cash <= 7'000'000 + 1'000'000);  // started from the patched cash (the daily run adds little)
        GameState v;
        v.land_sum = 100;
        economy::start_new_game(v, null_world(), ev, {.stammkapital = 40'000'000});
        CHECK(v.stammkapital == 10'000'000);
    }
}

TEST_CASE("bank: rate, limit and rich cash follow the rule keys", "[sim][bank][rules][patch]") {
    GameState s;
    s.economy_index = 100;
    CHECK(bank::loan_rate(s) == 7);
    const RuleOptions rules = patched_options({{"economy.bank.rate_factor", 10},
                                               {"economy.bank.limit_numerator", 5},
                                               {"economy.bank.limit_denominator", 10},
                                               {"economy.bank.rich_cash", 5000}});
    CHECK(bank::loan_rate(s, rules.params) == 10);
    s.aktiva[fiscal_column(s.month)] = 1000;
    CHECK(bank::loan_limit(s) == 700);
    CHECK(bank::loan_limit(s, rules) == 500);
    s.cash = 6000;
    CHECK(bank::take_loan(s, 100, 1, rules).result == bank::LoanResult::rich);
    CHECK(bank::take_loan(s, 100, 1).result != bank::LoanResult::rich);
}

TEST_CASE("transport models: EXE keys of the model tables reach the vehicle code", "[sim][transport][rules][patch]") {
    tr::Tables tt = oa4::sim::test::make_tables();
    city::CityTables ct;
    const RuleSet set = patched_set({{"transport.model.20.fare", 777},
                                     {"transport.model.20.capacity", 99},
                                     {"transport.model.20.speed_delay", 3},
                                     {"transport.model.20.price", 4321},
                                     {"transport.distance_factor.4", 200}},
                                    tt, ct);
    set.apply_to(tt, ct);
    CHECK(tt.fare(20) == 777);
    CHECK(tt.capacity(20) == 99);
    CHECK(tt.speed_delay(20) == 3);
    CHECK(tt.price(20) == 4321);
    CHECK(tt.u8(0x4B04 + 4) == 200);
    // The unpatched models keep their values.
    CHECK(tt.fare(oa4::sim::test::kTrainModel) == 990);

    // The running cost keys (spec): trains 1 -> 5 per car, buses 4 -> 6 per bus every 10 moves.
    Line l;
    l.net.rules = patched_options({{"transport.running_cost.train", 5}, {"transport.running_cost.bus", 6}});
    l.vehicle(0, oa4::sim::test::kTrainModel, {4, 3, 2}).run_counter = 9;
    l.step();
    CHECK(l.state.expense[0][0][0] == 15);
    Line b;
    b.net.rules = l.net.rules;
    for (std::size_t i = 2; i <= 9; ++i) {
        b.lay(i, oa4::sim::test::kRoad);
    }
    b.vehicle(30, oa4::sim::test::kBusModel, {4}).run_counter = 9;
    b.step(30);
    CHECK(b.state.expense[1][0][0] == 6);
    // Interval: every 3 moves.
    Line c;
    c.net.rules = patched_options({{"transport.running_cost.interval", 3}});
    c.vehicle(0, oa4::sim::test::kTrainModel, {4}).run_counter = 2;
    c.step();
    CHECK(c.state.expense[0][0][0] == 1);
}

TEST_CASE("construction: price words and the drag price keys", "[sim][transport][rules][patch]") {
    tr::Tables tt = oa4::sim::test::make_tables();
    city::CityTables ct;
    const RuleSet set = patched_set({{"construction.building_price.5", 1234}}, tt, ct);
    set.apply_to(tt, ct);
    // The 82 price words are read by both models: the city's start values and the transport tool prices.
    CHECK(ct.u16(city::kDsBuildingPrices + 10) == 1234);
    CHECK(tt.u16(tr::kDsToolPrices + 10) == 1234);

    const auto vanilla = tr::drag_price(tr::TrackTool::tunnel_rail, false, 4, 0, 3, false);
    const RuleParams tunnel = patched_options({{"construction.tunnel.step_factor", 54}}).params;
    CHECK(tr::drag_price(tr::TrackTool::tunnel_rail, false, 4, 0, 3, false, false, tunnel).cost == 2 * vanilla.cost);
    const RuleParams mono = patched_options({{"construction.monorail.drag_value", 1000}}).params;
    CHECK(tr::drag_price(tr::TrackTool::monorail, false, 4, 0, 3, false, false, mono).cost ==
          2 * tr::drag_price(tr::TrackTool::monorail, false, 4, 0, 3, false).cost);
    const RuleParams removal = patched_options({{"construction.remove_divisor", 10}}).params;
    CHECK(tr::drag_price(tr::TrackTool::rail, true, 5, 0, 3, false, false, removal).cost * 2 ==
          tr::drag_price(tr::TrackTool::rail, true, 5, 0, 3, false).cost);
    CHECK(tr::station_build_price(480, 0, true, removal) * 2 == tr::station_build_price(480, 0, true));
    CHECK(tr::slope_price(3, true, removal) * 2 == tr::slope_price(3, true));
}

TEST_CASE("market: fees, price band and the scenario's outside holder", "[sim][city][market][rules][patch]") {
    CityFixture f;
    f.c.net->rules = patched_options({{"market.fee_divisor", 50},
                                      {"market.sell_fee.numerator", 1},
                                      {"market.sell_fee.denominator", 10},
                                      {"market.scenario.2.outside_holder", 123}});
    f.state.day_type = 0;
    f.state.office_hours = 0;
    f.state.cash = 10'000'000;
    f.state.share_price[3] = 400;
    f.c.state.market.volume[3] = 6000;
    REQUIRE(city::buy_shares(f.c, f.state, 3, 1000) == city::TradeResult::ok);
    CHECK(f.state.expense_fees == 8000);  // 400 x 1000 / 50 (vanilla: 4000)
    REQUIRE(city::sell_shares(f.c, f.state, 3, 500) == city::TradeResult::ok);
    CHECK(f.state.expense_fees == 8000 + 20'000);  // sale fee 1/10 of 200,000 (vanilla 7/20 = 70,000)
    CHECK(city::scenario_outside_holder(2, f.c.net->rules.params) == 123);
    CHECK(city::scenario_outside_holder(2) == 2000);

    // The price band: with a vanilla band a price of 600 over last week's 100 is cut to at most 375; the patched
    // ceiling and weekly limit let it stay high.
    CityFixture g;
    g.c.net->rules = patched_options({{"market.price.ceiling", 30'000}, {"market.price.week_up", 30'000}});
    g.c.state.market.trend = 9;
    g.c.bases.pointer_segment = 0;
    g.state.share_price.fill(600);
    g.state.share_price2.fill(100);
    g.state.economy_index = 120;
    city::stock_prices_daily(g.c, g.state);
    for (unsigned i = 0; i < kCompanyCount; ++i) {
        CHECK(g.state.share_price[i] > 100 + 250 + 25);
    }
    CityFixture h;
    h.c.state.market.trend = 9;
    h.c.bases.pointer_segment = 0;
    h.state.share_price.fill(600);
    h.state.share_price2.fill(100);
    h.state.economy_index = 120;
    city::stock_prices_daily(h.c, h.state);
    for (unsigned i = 0; i < kCompanyCount; ++i) {
        CHECK(h.state.share_price[i] <= 100 + 250 + 25);
    }
}

TEST_CASE("news: the cooldown keys and the EXE news tables", "[sim][city][news][rules][patch]") {
    CityFixture f;
    f.c.net->rules = patched_options({{"news.random.cooldown.1", 40}});
    f.state.economy_phase = 0;
    f.state.season = 0;
    f.c.state.news.pool(0, 0) = 0xFF;
    f.c.state.news.pool(0, 1) = 1;
    f.c.state.news.pool(0, 2) = static_cast<std::uint8_t>(1U << 6U);
    f.c.state.news.pool(5, 0) = 0x43;
    f.c.state.news.pool(5, 1) = 0x33;
    f.c.state.news.pool(5, 2) = static_cast<std::uint8_t>(1U << 6U);
    REQUIRE(city::news_pick(f.c, f.state, 1, 100));
    CHECK((f.c.state.news.pool(5, 2) & 0x3F) == 40);  // vanilla 13

    // The news tables of the EXE (duration, follow-up, pool records) are written back.
    tr::Tables tt = oa4::sim::test::make_tables();
    city::CityTables ct;
    const RuleSet set =
        patched_set({{"news.7.duration_weeks", 9}, {"news.pool.3.mask", 0x21}, {"news.pool.3.group", 2}}, tt, ct);
    set.apply_to(tt, ct);
    CHECK(ct.u8(0x5570 + 6) == 9);  // news 1 is the first record
    CHECK(ct.u8(0x5420 + 3 * 3) == 0x21);
    CHECK((ct.u8(0x5422 + 3 * 3) >> 6U) == 2);
}

TEST_CASE("city growth: the budget, step cost and material radius keys", "[sim][city][rules][patch]") {
    // The values are read through the same RuleParams; the growth model itself is covered by the lock-step tests.
    const RuleOptions rules = patched_options({{"city.growth.budget_max", 900},
                                               {"city.growth.step_cost", 25},
                                               {"city.material.radius", 8},
                                               {"city.tower.storey_units", 3},
                                               {"city.tower.storey_radius", 20}});
    CHECK(rules.params.growth_budget_max == 900);
    CHECK(rules.params.growth_step_cost == 25);
    CHECK(rules.params.material_radius == 8);
    CHECK(rules.params.tower_storey_units == 3);
    CHECK(rules.params.tower_storey_radius == 20);
}
