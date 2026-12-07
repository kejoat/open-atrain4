#include "oa4/sim/economy.hpp"

#include <catch2/catch_test_macros.hpp>
#include <climits>

#include "oa4/sim/arith.hpp"
#include "sim_test_util.hpp"

using namespace oa4::sim;

namespace {

GameState state_on(unsigned month, unsigned day, unsigned hour = 0) {
    GameState s;
    s.year = 2;
    s.month = static_cast<std::uint16_t>(month);
    s.day = static_cast<std::uint16_t>(day);
    s.hour = static_cast<std::uint16_t>(hour);
    return s;
}

}  // namespace

TEST_CASE("saturating and wrapping arithmetic", "[sim][economy]") {
    CHECK(sat_add(1'999'999'990, 100) == 2'000'000'000);
    CHECK(sat_add(-999'999'990, -100) == -1'000'000'000);
    CHECK(sat_add(5, 6) == 11);
    CHECK(sat_add(INT32_MAX, INT32_MAX) == 2'000'000'000);
    CHECK(wrap_add(INT32_MAX, 1) == INT32_MIN);
    CHECK(wrap_sub(INT32_MIN, 1) == INT32_MAX);
    CHECK(wrap32(0x1'0000'0005LL) == 5);
    // C division truncates toward zero
    CHECK(-7 / 2 == -3);
}

TEST_CASE("bookings saturate and land in the day, month and year arrays", "[sim][economy]") {
    GameState s;
    s.cash = 1000;
    economy::book_income(s, Category::buses, 500);
    CHECK(s.cash == 1500);
    for (unsigned p = 0; p < 3; ++p) {
        CHECK(s.income[1][p][0] == 500);
        CHECK(s.income[0][p][0] == 0);
    }
    economy::book_expense(s, Category::trains, 200);
    CHECK(s.cash == 1300);
    CHECK(s.expense[0][2][0] == 200);

    s.cash = 1'999'999'990;
    economy::book_income(s, Category::trains, 100);
    CHECK(s.cash == 2'000'000'000);
    s.cash = -999'999'990;
    economy::book_expense(s, Category::trains, 100);
    CHECK(s.cash == -1'000'000'000);
}

TEST_CASE("accounts_roll shifts ages, clears age 0 and snapshots cash", "[sim][economy]") {
    GameState s;
    s.cash = 4242;
    for (std::size_t age = 0; age < 12; ++age) {
        s.income[0][0][age] = static_cast<std::int32_t>(10 + age);
        s.income[0][1][age] = static_cast<std::int32_t>(100 + age);
        s.cash_hist[0][age] = static_cast<std::int32_t>(1000 + age);
    }
    economy::accounts_roll(s, 0);
    CHECK(s.income[0][0][0] == 0);
    CHECK(s.income[0][0][1] == 10);
    CHECK(s.income[0][0][11] == 20);  // old age 10
    CHECK(s.cash_hist[0][0] == 4242);
    CHECK(s.cash_hist[0][1] == 1000);
    CHECK(s.income[0][1][0] == 100);  // other periods untouched
    CHECK(s.income[0][1][11] == 111);
}

TEST_CASE("station upkeep incl. the bus-stop size-class quirk", "[sim][economy]") {
    GameState s;
    s.cash = 1000;
    s.stations[0] = {.active = true, .byte3 = 0x00, .word3a = 0};       // class 0: 3
    s.stations[1] = {.active = true, .byte3 = 0x40, .word3a = 0x0030};  // class 4: 5, bits 4-5 both: +3 = 8
    s.stations[2] = {.active = true, .byte3 = 0x30, .word3a = 0x0C00};  // class 3: 3, bits 10-11 both: +3 = 6
    s.stations[3] = {.active = true, .byte3 = 0x00, .word3a = 0x0010};  // only one of bits 4-5: 3
    s.stations[4] = {.active = false, .byte3 = 0x70, .word3a = 0};      // inactive: no cost
    s.bus_stops[0].active = true;                                       // reads station 0: class 0 -> 1
    s.bus_stops[1].active = true;                                       // reads station 1: class 4 -> 2
    s.bus_stops[4].active = true;  // reads the INACTIVE station 4: class 7 -> 2 (quirk)
    s.bus_stops[5].active = true;  // station 5 empty: class 0 -> 1
    economy::station_upkeep(s);
    CHECK(s.expense[0][0][0] == 3 + 8 + 6 + 3);
    CHECK(s.expense[1][0][0] == 1 + 2 + 2 + 1);
    CHECK(s.cash == 1000 - 20 - 6);
}

TEST_CASE("vehicle book value", "[sim][economy]") {
    // price 1000, model < 33 (f = 3), b = 5: 1000 * 3 / 3 = 1000; (1000 + 1000) * 333 / 4 = 166500
    CHECK(economy::vehicle_book_value(1000, 10, 5, false) == 166'500);
    CHECK(economy::vehicle_book_value(1000, 10, 5, true) == 99'900);  // x 6 / 10
    // model >= 33 (f = 6): 1200 * 8 / 6 = 1600; (1600 + 1200) * 333 / 4 = 233100
    CHECK(economy::vehicle_book_value(1200, 40, 10, false) == 233'100);
    // b = 1: 1000 * -1 / 3 = -333 (toward zero); (-333 + 1000) * 333 / 4 = 55527
    CHECK(economy::vehicle_book_value(1000, 5, 1, false) == 55'527);
}

TEST_CASE("monthly asset valuation", "[sim][economy]") {
    test::CountingWorld world;
    world.subsidiary_total = 777;
    GameState s;
    s.land_sum = 500;
    s.land = 1;
    s.stations[0] = {.active = true, .byte3 = 0x00, .word3a = 0};       // 120000
    s.stations[1] = {.active = true, .byte3 = 0x40, .word3a = 0x1000};  // 240000 x 3
    s.stations[2] = {.active = true, .byte3 = 0x00, .word3a = 0x0040};  // 120000 x 2
    s.stations[3] = {.active = false, .byte3 = 0x70, .word3a = 0x1000};
    s.bus_stops[0] = {.active = true, .byte3 = 0x01};  // 2575
    s.bus_stops[1] = {.active = true, .byte3 = 0x00};  // 575
    s.shares_held[0] = 10;
    s.share_price[0] = 100;
    s.shares_held[1] = 3;
    s.share_price[1] = 7;
    s.loan_slots[0].amount = 100;
    s.loan_slots[3].amount = 200;
    s.vehicle_records[0] = {.model = 10, .b = 5};
    economy::assets_monthly_valuation(s, world);
    CHECK(s.land == 500);
    CHECK(s.buildings == 120'000 + 720'000 + 240'000 + 2575 + 575);
    CHECK(s.shares == 1021);
    CHECK(s.shares_total == 13);
    CHECK(s.loans == 300);
    CHECK(s.vehicles == 166'500);
    CHECK(s.subsidiaries == 777);

    // saturating share sum: 65535 * 65535 exceeds i32
    GameState big;
    big.shares_held[0] = 65535;
    big.share_price[0] = 65535;
    economy::assets_monthly_valuation(big, world);
    CHECK(big.shares == 2'000'000'000);
}

TEST_CASE("balance sheet: Berlin start example", "[sim][economy]") {
    GameState s = state_on(4, 1);
    s.cash = 12'499'848;
    s.land = 847'700;
    s.buildings = 7'320'000;
    s.vehicles = 2'664'000;
    s.stammkapital = 25'961'991;
    s.expense[0][2][0] = 152;  // the day's upkeep
    economy::balance_sheet_update(s);
    CHECK(s.aktiva[11] == 23'331'548);
    CHECK(s.revenue_col[11] == 0);
    CHECK(s.expenses_col[11] == 152);
    CHECK(s.ytd_profit == -152);
    CHECK(s.income_tax == 10);
    CHECK(s.wealth_tax == 408'385);
    CHECK(s.liabilities[11] == 408'395);
    CHECK(s.profit == -3'038'838);
    CHECK(s.capital[11] == -3'038'838 + 25'961'991);
    CHECK(s.min_cash == 12'499'848);
}

TEST_CASE("income tax: half the profit (C division), minimum 10 units", "[sim][economy]") {
    GameState s = state_on(5, 3);
    s.income[0][2][0] = 1001;
    economy::balance_sheet_update(s);
    CHECK(s.income_tax == 510);  // 1001 / 2 = 500
    CHECK(s.liabilities[10] == s.wealth_tax + 510);

    s.income[0][2][0] = 0;
    s.expense[0][2][0] = 5000;  // loss
    economy::balance_sheet_update(s);
    CHECK(s.ytd_profit == -5000);
    CHECK(s.income_tax == 10);
}

TEST_CASE("balance sheet sums include the scalar income and expense sums and wrap without clamping", "[sim][economy]") {
    GameState s = state_on(4, 1);
    s.income[2][2][0] = 100;
    s.sales_gain = 20;
    s.interest_income = 3;
    s.expense[1][2][0] = 50;
    s.expense_misc = 4;
    s.expense_fees = 5;
    s.expense_loan_interest = 6;
    economy::balance_sheet_update(s);
    CHECK(s.revenue_col[11] == 123);
    CHECK(s.expenses_col[11] == 65);
    CHECK(s.ytd_profit == 58);

    GameState w = state_on(4, 1);
    w.cash = INT32_MAX;
    w.land = 1;
    economy::balance_sheet_update(w);
    CHECK(w.aktiva[11] == INT32_MIN);  // plain i32 sum wraps
}

TEST_CASE("min-cash tracker", "[sim][economy]") {
    GameState s = state_on(4, 1);
    s.cash = 500;
    economy::balance_sheet_update(s);
    CHECK(s.min_cash == 500);
    s.cash = 900;
    economy::balance_sheet_update(s);
    CHECK(s.min_cash == 500);
    s.cash = 300;
    economy::balance_sheet_update(s);
    CHECK(s.min_cash == 300);
}

TEST_CASE("deposit interest is 0.1 % of the lowest cash, truncated toward zero", "[sim][economy]") {
    Events ev;
    GameState s;
    s.cash = 20'000;
    s.min_cash = 12'999;
    economy::deposit_interest(s, ev);
    CHECK(s.cash == 20'012);
    CHECK(s.interest_income == 12);
    CHECK(s.min_cash == 0);
    REQUIRE(ev.size() == 1);
    CHECK(ev[0].kind == EventKind::interest_paid);

    s.min_cash = -5001;  // overdraft: -5001 / 1000 = -5
    economy::deposit_interest(s, ev);
    CHECK(s.cash == 20'007);
    CHECK(s.interest_income == 7);  // Classic: booked as negative income (Modern no_bankruptcy: expense, #166)
    CHECK(s.expense_loan_interest == 0);

    s.cash = INT32_MAX;
    s.min_cash = 5000;
    economy::deposit_interest(s, ev);  // plain add: wraps, no clamp
    CHECK(s.cash == INT32_MIN + 4);
}

TEST_CASE("dividends incl. the wrap quirk", "[sim][economy]") {
    Events ev;
    GameState s;
    s.cash = 0;
    s.shares_held[0] = 100;  // diff 200 -> 200/20 + 18 = 28
    s.share_price[0] = 300;
    s.share_price2[0] = 100;
    s.shares_held[1] = 10;  // diff 10 -> 18
    s.share_price[1] = 100;
    s.share_price2[1] = 90;
    s.shares_held[2] = 20;  // price below field 2: 16-bit wrap -> huge -> max rate 28
    s.share_price[2] = 50;
    s.share_price2[2] = 60;
    s.shares_held[3] = 5;  // diff 0 -> 18
    s.share_price[3] = 100;
    s.share_price2[3] = 100;
    economy::dividends(s, ev);
    // 100*50*28/100 = 1400, 10*50*18/100 = 90, 20*50*28/100 = 280, 5*50*18/100 = 45
    CHECK(s.cash == 1400 + 90 + 280 + 45);
    CHECK(s.interest_income == 1815);
}

TEST_CASE("taxes are paid on 1 June 09:00, cleared at 09:00 outside April-June", "[sim][economy]") {
    Events ev;
    GameState s = state_on(6, 1, 9);
    s.cash = 100'000;
    s.tax_due = 40'000;
    economy::tax_payment_9h(s, ev, {});
    CHECK(s.cash == 60'000);
    CHECK(s.tax_due == 0);
    REQUIRE(ev.size() == 1);
    CHECK(ev[0].a == 40'000);

    s = state_on(5, 1, 9);  // not June
    s.cash = 100'000;
    s.tax_due = 40'000;
    economy::tax_payment_9h(s, ev, {});
    CHECK(s.cash == 100'000);
    CHECK(s.tax_due == 40'000);

    s = state_on(6, 2, 9);  // June, but not the 1st
    s.tax_due = 40'000;
    economy::tax_payment_9h(s, ev, {});
    CHECK(s.tax_due == 40'000);

    s = state_on(7, 1, 9);
    s.tax_due = 40'000;
    economy::tax_payment_9h(s, ev, {});
    CHECK(s.tax_due == 0);

    s = state_on(3, 15, 9);
    s.tax_due = 1;
    economy::tax_payment_9h(s, ev, {});
    CHECK(s.tax_due == 0);

    s = state_on(6, 1, 9);  // rule option: no tax
    s.cash = 100'000;
    s.tax_due = 40'000;
    economy::tax_payment_9h(s, ev, {.tweak = {.no_tax = true}});
    CHECK(s.cash == 100'000);
    CHECK(s.tax_due == 0);
}

TEST_CASE("unpaid tax: no clamping and a marker that only disturbs the milestone level", "[sim][economy]") {
    Events ev;
    GameState s = state_on(6, 1, 9);
    s.cash = 1000;
    s.tax_due = 5000;
    economy::tax_payment_9h(s, ev, {});
    CHECK(s.cash == -4000);
    CHECK(s.milestone_level == 0x10);

    GameState w = state_on(6, 1, 9);
    w.cash = INT32_MIN + 10;
    w.tax_due = 100;
    economy::tax_payment_9h(w, ev, {});
    CHECK(w.cash == INT32_MAX - 89);  // wrapped
}

TEST_CASE("loading outside April-May clears the tax due (quirk)", "[sim][economy]") {
    for (unsigned month = 1; month <= 12; ++month) {
        GameState s = state_on(month, 5);
        s.tax_due = 777;
        economy::on_game_loaded(s);
        CHECK(s.tax_due == ((month == 4 || month == 5) ? 777 : 0));
    }
}

TEST_CASE("economy index drift", "[sim][economy]") {
    // First draw of seed 1 is r = 41; at sub-tick 49 (term 49) (41 + 49) % 99 = 90 -> value 91 (> 90).
    const auto drift = [](std::uint8_t phase, std::int16_t index, std::uint16_t sub_tick) {
        GameState s;
        s.hour = 0;
        s.sub_tick = sub_tick;
        s.economy_phase = phase;
        s.economy_index = index;
        Rng rng;
        economy::economy_index_drift(s, rng);
        return s.economy_index;
    };
    CHECK(drift(0, 100, 49) == 100 - 27);  // (91 - 100) * 3
    CHECK(drift(1, 100, 49) == 100 - 27);
    CHECK(drift(2, 100, 49) == 100 - 9);
    CHECK(drift(3, 100, 49) == 100 - 9);
    CHECK(drift(4, 100, 49) == 100 + 18);  // (100 - 91) * 2
    CHECK(drift(5, 100, 49) == 100 + 18);
    CHECK(drift(4, 215, 49) == 220);  // clamped
    CHECK(drift(0, 10, 49) == 5);
    CHECK(drift(0, 100, 0) == 100);  // value 42: no move
}

TEST_CASE("land valuation: one row per hour, rows 0..126, value replaced after row 126", "[sim][economy]") {
    test::CountingWorld world;
    world.row_value = 1;
    GameState s;
    s.land = 777;
    economy::land_valuation_row(s, world);  // not started: nothing happens
    CHECK(s.land_row == 0);
    economy::land_valuation_start(s);
    for (unsigned i = 0; i < kLandRows - 2; ++i) {
        economy::land_valuation_row(s, world);
    }
    CHECK(s.land == 777);
    CHECK(s.land_valuation_active);
    economy::land_valuation_row(s, world);  // row 126 ends the valuation; row 127 is never valued
    CHECK(s.land == 127);
    CHECK_FALSE(s.land_valuation_active);
    economy::land_valuation_row(s, world);  // finished: no more rows
    CHECK(s.land == 127);
}

TEST_CASE("day 1: monthly subsidiary result is booked before the daily roll", "[sim][economy]") {
    test::CountingWorld world;
    world.month_results = {{.m = 1000, .r = 100}};
    GameState s = state_on(5, 1);
    s.cash = 1'000'000;
    Events ev;
    economy::daily(s, world, ev);
    CHECK(s.cash == 1'010'000);           // +100 m, -100 (m - r) = +100 r
    CHECK(s.income[2][2][0] == 100'000);  // year not rolled in May
    CHECK(s.expense[2][2][0] == 90'000);
    CHECK(s.income[2][0][0] == 0);  // day array already rolled
    CHECK(s.income[2][0][1] == 100'000);
    CHECK(s.income[2][1][1] == 100'000);
    CHECK(s.revenue_col[10] == 100'000);
    CHECK(s.ytd_profit == 10'000);
    CHECK(s.income_tax == 5010);
    CHECK(ev.empty());
}

TEST_CASE("day 1: the subsidiary sales counter DS:0x15FC drops by 3, not below 0", "[sim][economy]") {
    test::CountingWorld world;
    Events ev;
    GameState s = state_on(5, 1);
    s.subsidiary_sales = 5;
    economy::daily(s, world, ev);
    CHECK(s.subsidiary_sales == 2);
    GameState t = state_on(6, 1);
    t.subsidiary_sales = 2;
    economy::daily(t, world, ev);
    CHECK(t.subsidiary_sales == 0);
    GameState u = state_on(6, 2);
    u.subsidiary_sales = 2;
    economy::daily(u, world, ev);
    CHECK(u.subsidiary_sales == 2);
}

TEST_CASE("1 April: annual report, roll, tax due, cleared columns", "[sim][economy]") {
    test::CountingWorld world;
    GameState s = state_on(4, 1);
    s.cash = 5'000'000;
    s.land_sum = 2'000'000;
    s.income[0][2][0] = 10'000;
    s.expense[0][2][0] = 2'000;
    s.aktiva[3] = 999;
    s.revenue_col[0] = 999;
    s.interest_income = 7;  // part of the closed year (revenue 10'007)
    s.expense_loan_interest = 4;
    Events ev;
    economy::daily(s, world, ev);
    // closed year: revenue 10007, expenses 2004, profit 8003 >= 2004 / 10 -> text 0x6E
    REQUIRE(ev.size() == 1);
    CHECK(ev[0].kind == EventKind::annual_report);
    CHECK(ev[0].a == 8003);
    CHECK(ev[0].b == 0x6E);
    // tax due = income tax 8003 / 2 + 10 = 4011, wealth tax 2,000,000 / 20 = 100,000, loans 0
    CHECK(s.tax_due == 104'011);
    CHECK(s.income[0][2][1] == 10'000);  // year rolled
    CHECK(s.income[0][2][0] == 0);
    CHECK(s.interest_income == 0);
    CHECK(s.expense_loan_interest == 0);
    CHECK(s.aktiva[3] == 0);
    CHECK(s.revenue_col[0] == 0);
    CHECK(s.revenue_col[11] == 0);  // column 11 restarted with the new year
    CHECK(s.ytd_profit == 0);
}

TEST_CASE("annual report text variants", "[sim][economy]") {
    test::CountingWorld world;
    const auto text_for = [&world](std::int32_t income, std::int32_t expense) {
        GameState s = state_on(4, 1);
        s.income[0][2][0] = income;
        s.expense[0][2][0] = expense;
        Events ev;
        economy::daily(s, world, ev);
        REQUIRE(ev.size() == 1);
        return ev[0].b;
    };
    CHECK(text_for(10'000, 12'000) == 0x6D);  // loss
    CHECK(text_for(10'000, 9'500) == 0x6F);   // profit 500 < 950
    CHECK(text_for(10'000, 9'050) == 0x6E);   // profit 950 >= 905
    CHECK(text_for(9'500, 9'500) == 0x6F);    // profit 0 < 950
}

TEST_CASE("new game suppresses the annual report and fixes the tax due", "[sim][economy]") {
    test::CountingWorld world;
    GameState s;
    s.land_sum = 847'700;
    Events ev;
    economy::start_new_game(s, world, ev, {.stammkapital = 103'847'964, .profit = 4, .loans = 40});
    CHECK(ev.empty());
    CHECK_FALSE(s.new_game_setup);
    CHECK(s.cash == 12'500'000);
    CHECK(s.stammkapital == 25'961'991);
    CHECK(s.land == 847'700);
    CHECK(s.aktiva[11] == 12'500'000 + 847'700);
    CHECK(s.tax_due == 847'700 / 20 + 10);
    CHECK((s.year == 1 && s.month == 4 && s.day == 1 && s.weekday == 1));
}

TEST_CASE("game end: win at 1.9 billion DM, lose at cash <= 0 or year overflow", "[sim][economy]") {
    Events ev;
    GameState s;
    s.cash = 1'900'000'000;
    CHECK(economy::check_game_end(s, ev) == Outcome::won);
    CHECK(s.cash == 1'900'000'000);  // the dead "cap to 2e9" code is not reproduced as behaviour
    s.cash = 1'899'999'999;
    CHECK(economy::check_game_end(s, ev) == Outcome::running);
    s.cash = 2'000'000'000;
    CHECK(economy::check_game_end(s, ev) == Outcome::won);

    s.cash = 0;
    CHECK(economy::check_game_end(s, ev) == Outcome::lost);
    s.cash = -1;
    CHECK(economy::check_game_end(s, ev) == Outcome::lost);
    s.cash = 1;
    CHECK(economy::check_game_end(s, ev) == Outcome::running);
    s.year_overflow = true;
    s.fast_forward = true;
    CHECK(economy::check_game_end(s, ev) == Outcome::lost);
    CHECK_FALSE(s.fast_forward);
}

TEST_CASE("cash milestones with hysteresis", "[sim][economy]") {
    Events ev;
    GameState s;
    s.cash = 100'000'000;
    (void)economy::check_game_end(s, ev);
    CHECK(s.milestone_level == 0);  // must be strictly above
    s.cash = 100'000'001;
    (void)economy::check_game_end(s, ev);
    CHECK(s.milestone_level == 1);
    REQUIRE(ev.size() == 1);
    CHECK(ev[0].kind == EventKind::milestone);
    CHECK(ev[0].a == 1);

    s.cash = 90'000'000;  // down only below 90,000,000
    (void)economy::check_game_end(s, ev);
    CHECK(s.milestone_level == 1);
    s.cash = 89'999'999;
    (void)economy::check_game_end(s, ev);
    CHECK(s.milestone_level == 0);

    s.milestone_level = 4;
    s.cash = 1'700'000'001;
    ev.clear();
    (void)economy::check_game_end(s, ev);
    CHECK(s.milestone_level == 5);
    CHECK(ev[0].a == 17);
    s.cash = 1'599'999'999;
    (void)economy::check_game_end(s, ev);
    CHECK(s.milestone_level == 4);

    // one transition per check
    s.milestone_level = 0;
    s.cash = 1'800'000'000;
    (void)economy::check_game_end(s, ev);
    CHECK(s.milestone_level == 1);

    // fast-forward: no milestones
    s.fast_forward = true;
    (void)economy::check_game_end(s, ev);
    CHECK(s.milestone_level == 1);
}

TEST_CASE("unpaid tax or loan marker falls back to level 4", "[sim][economy]") {
    Events ev;
    GameState s;
    s.cash = 1'450'000'000;
    s.milestone_level = 0x10;
    (void)economy::check_game_end(s, ev);
    CHECK(s.milestone_level == 4);
}

TEST_CASE("1 April: the population statistics move one year back, live value included", "[sim][economy][m7ls]") {
    test::CountingWorld world;
    Events ev;
    GameState s = state_on(4, 1);
    for (std::size_t k = 0; k < s.population_history.size(); ++k) {
        s.population_history[k] = static_cast<std::uint16_t>(1000 + k);
    }
    economy::daily(s, world, ev);
    CHECK(s.population_history[0] == 1000);  // the live population (DS:0x1678) stays
    CHECK(s.population_history[1] == 1000);
    CHECK(s.population_history[2] == 1001);
    CHECK(s.population_history[17] == 1016);  // the oldest year drops out
    GameState may = state_on(5, 1);
    may.population_history[0] = 7;
    economy::daily(may, world, ev);
    CHECK(may.population_history[1] == 0);  // only on 1 April
}

TEST_CASE("new game: the population shift runs, DS:0x15FC starts at 0 (lock-step, long parity D1/D2)",
          "[sim][economy][m7ls]") {
    // Berlin: the original's history after the start begins with the live population; the remake kept the map's
    // stale values. Its AV.DAT counter 18 became 15 instead of 0.
    test::CountingWorld world;
    GameState s;
    s.population_history[0] = 2405;  // the live value, as the city rebuild leaves it
    s.population_history[1] = 2299;
    s.subsidiary_sales = 18;
    Events ev;
    economy::start_new_game(s, world, ev, {.stammkapital = 400, .scenario = 1});
    CHECK(s.population_history[0] == 2405);
    CHECK(s.population_history[1] == 2405);
    CHECK(s.population_history[2] == 2299);
    CHECK(s.subsidiary_sales == 0);
}

TEST_CASE("track milestone goes up and down with hysteresis (1177:1b0e)", "[sim][economy][m7ls]") {
    Events ev;
    GameState s;
    s.cash = 1'000'000;
    const auto check = [&](std::uint16_t level, std::uint16_t length) {
        s.milestone2_level = level;
        s.track_length = length;
        ev.clear();
        (void)economy::check_game_end(s, ev);
        return s.milestone2_level;
    };
    // Washington: AV level 4 with 929 track cells falls to 3 on day 1 (long parity D5), and stays there.
    CHECK(check(4, 929) == 3);
    CHECK(ev.empty());
    CHECK(check(3, 929) == 3);
    CHECK(check(3, 799) == 2);
    CHECK(check(4, 1600) == 4);
    CHECK(check(4, 1599) == 3);
    CHECK(check(1, 149) == 0);
    CHECK(check(1, 150) == 1);
    CHECK(check(2, 399) == 1);
    CHECK(check(0, 0) == 0);
    // Up: strictly above the threshold, one level per check, with the message.
    CHECK(check(0, 200) == 0);
    CHECK(check(0, 201) == 1);
    REQUIRE(ev.size() == 1);
    CHECK(ev[0].kind == EventKind::milestone2);
    CHECK(ev[0].a == 1);
    CHECK(check(1, 5000) == 2);
    CHECK(check(3, 2001) == 4);
    CHECK(check(4, 30000) == 4);
    // Out of range: above 4 one step down per check, negative (as i16) to 0.
    CHECK(check(7, 5000) == 6);
    CHECK(check(0xFFFF, 5000) == 0);
    // No milestones in fast-forward.
    s.fast_forward = true;
    CHECK(check(4, 0) == 4);
}
