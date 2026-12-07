// Endless game and raised money limits (issues #57, #58): the four game-end switches, the frozen year 999, the
// saturating money adds and the higher cash cap. Off gives the original's behaviour (economy_test, clock_test).
#include <catch2/catch_test_macros.hpp>
#include <limits>

#include "city_test_util.hpp"
#include "oa4/sim/bank.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/clock.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/simulation.hpp"
#include "sim_test_util.hpp"

using namespace oa4::sim;
using oa4::sim::test::CityFixture;

namespace {

constexpr std::int32_t kI32Max = std::numeric_limits<std::int32_t>::max();

RuleOptions tweak(bool TweakOptions::* member) {
    RuleOptions r;
    r.tweak.*member = true;
    return r;
}

bool has_event(const Events& events, EventKind kind) {
    for (const Event& e : events) {
        if (e.kind == kind) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("tweak.no_win: the win cash keeps the game running, the milestones go on", "[sim][rules][endless]") {
    const RuleOptions r = tweak(&TweakOptions::no_win);
    Events ev;
    GameState s;
    s.cash = 1'950'000'000;
    s.milestone_level = 4;
    CHECK(economy::check_game_end(s, ev) == Outcome::won);  // vanilla
    ev.clear();
    CHECK(economy::check_game_end(s, ev, r) == Outcome::running);
    CHECK(s.milestone_level == 5);  // the 17 bn message still comes
    CHECK(has_event(ev, EventKind::milestone));
    CHECK_FALSE(has_event(ev, EventKind::game_won));
    s.cash = 0;  // the other end conditions stay
    CHECK(economy::check_game_end(s, ev, r) == Outcome::lost);
}

TEST_CASE("tweak.no_bankruptcy: cash <= 0 keeps the game running, cash stays negative", "[sim][rules][endless]") {
    const RuleOptions r = tweak(&TweakOptions::no_bankruptcy);
    Events ev;
    GameState s;
    s.cash = -500;
    s.fast_forward = true;
    CHECK(economy::check_game_end(s, ev, r) == Outcome::running);
    CHECK(s.cash == -500);
    CHECK(s.fast_forward);
    CHECK(economy::check_game_end(s, ev) == Outcome::lost);  // vanilla
    s.cash = 1;
    s.year_overflow = true;  // the year limit still ends the game
    CHECK(economy::check_game_end(s, ev, r) == Outcome::lost);

    // A tax that is larger than the cash: the cash floor (economy.cash.min) holds instead of a wrap.
    GameState t;
    economy::apply_rule_limits(t, r);
    t.cash = -999'999'990;
    t.month = 6;
    t.day = 1;
    t.tax_due = 100;
    economy::tax_payment_9h(t, ev, r);
    CHECK(t.cash == -1'000'000'000);
}

TEST_CASE("tweak.no_bankruptcy: negative cash pays overdraft interest, booked as interest expense (#166)",
          "[sim][rules][endless]") {
    const RuleOptions r = tweak(&TweakOptions::no_bankruptcy);
    Events ev;
    GameState s;
    economy::apply_rule_limits(s, r);
    s.cash = -282'128;
    s.min_cash = -282'128;
    s.interest_income = 40;
    s.expense_loan_interest = 1'000;
    economy::deposit_interest(s, ev, r);  // rate x |cash|: -282128 / 1000 = -282 (truncated toward zero)
    CHECK(s.cash == -282'410);
    CHECK(s.expense_loan_interest == 1'282);  // an expense, not negative income
    CHECK(s.interest_income == 40);
    CHECK(s.min_cash == 0);
    REQUIRE(ev.size() == 1);
    CHECK(ev[0].kind == EventKind::interest_paid);
    CHECK(ev[0].a == -282);

    s.min_cash = 125'000;  // positive balance: ordinary deposit interest income
    economy::deposit_interest(s, ev, r);
    CHECK(s.interest_income == 165);
    CHECK(s.expense_loan_interest == 1'282);
}

TEST_CASE("tweak.no_bankruptcy: shares are not bought with a negative balance", "[sim][rules][endless]") {
    for (const bool on : {false, true}) {
        CityFixture f;
        f.net.rules.tweak.no_bankruptcy = on;
        economy::apply_rule_limits(f.state, f.net.rules);
        f.state.day_type = 0;
        f.state.office_hours = 0;
        f.state.share_price[3] = 400;
        f.c.state.market.volume[3] = 100;
        f.state.cash = -1000;
        // The original compares unsigned, so a negative balance passes; endless play compares signed.
        CHECK((city::buy_shares(f.c, f.state, 3, 10) == city::TradeResult::no_cash) == on);
    }
}

TEST_CASE("tweak.no_takeover: an outside majority warns, no news 0x17, no game over", "[sim][rules][endless]") {
    for (const bool on : {false, true}) {
        CityFixture h;
        h.net.rules.fix.takeover_check = true;
        h.net.rules.tweak.no_takeover = on;
        h.state.shares_held[0] = 4000;
        h.c.state.market.outside_holder = 7000;  // 6,000 > half (5,000)
        city::stock_weekly(h.c, h.state);
        CHECK(h.state.takeover != on);
        CHECK(h.state.year_overflow != on);
        CHECK(has_event(h.c.events, EventKind::takeover_warning) == on);
    }
    // The news itself (fired by a mod or a script) sets no game-over bit either.
    CityFixture n;
    n.net.rules.tweak.no_takeover = true;
    (void)city::news_event(n.c, n.state, 0x17);
    CHECK_FALSE(n.state.takeover);
    CHECK_FALSE(n.state.year_overflow);
    // A save with the bits already set: check_game_end ignores the takeover, the reason stays the vanilla one.
    Events ev;
    GameState s;
    s.takeover = s.year_overflow = true;
    CHECK(economy::check_game_end(s, ev, tweak(&TweakOptions::no_takeover)) == Outcome::running);
    CHECK(economy::check_game_end(s, ev) == Outcome::lost);
    CHECK(ev.back().b == 2);
}

TEST_CASE("tweak.no_year_limit: the year stays 999, months go on, loan dates move one year closer",
          "[sim][rules][endless]") {
    const RuleOptions r = tweak(&TweakOptions::no_year_limit);
    test::CountingWorld world;
    Events events;
    GameState s;
    s.year = 999;
    s.month = 12;
    s.day = 31;
    s.hour = 23;
    s.sub_tick = 311;
    s.season = 3;
    s.loan_slots[0] = {.amount = 100, .due = pack_date(1001, 3, 10), .rate = 8};
    s.loan_slots[1] = {.amount = 200, .due = pack_date(999, 5, 2), .rate = 8};
    GameState vanilla = s;
    (void)clock::advance(vanilla, world, events);
    CHECK((vanilla.year == 1 && vanilla.year_overflow));

    (void)clock::advance(s, world, events, r);
    CHECK((s.year == 999 && s.month == 1 && s.day == 1 && s.hour == 0));
    CHECK_FALSE(s.year_overflow);
    CHECK(s.season == 3);
    CHECK(s.loan_slots[0].due == pack_date(1000, 3, 10));  // a year closer: the term still runs
    CHECK(s.loan_slots[1].due == pack_date(999, 5, 2));    // dates in year 999 stay
    CHECK_FALSE(s.validate().has_value());

    // Next turn of the year: the loan falls due in the frozen year and is repaid on its day.
    clock::freeze_year_dates(s);
    REQUIRE(s.loan_slots[0].due == pack_date(999, 3, 10));
    s.month = 3;
    s.day = 10;
    s.cash = 1000;
    bank::process_loans_11h(s, events, r);
    CHECK(s.loan_slots[0].empty());
    CHECK(s.cash == 900);

    // In the running simulation the game goes on past the turn of the year.
    GameState start;
    start.year = 999;
    start.month = 12;
    start.day = 31;
    start.hour = 23;
    start.cash = 1'000'000;
    Simulation sim{start, null_world(), Rng{}, r};
    REQUIRE(test::run_to(sim, 1, 2, 0));
    CHECK(sim.outcome() == Outcome::running);
    CHECK(sim.state().year == 999);
}

TEST_CASE("endless play: money adds saturate at the cash limits instead of wrapping", "[sim][rules][endless]") {
    Events ev;
    for (const bool endless : {false, true}) {
        RuleOptions r;
        set_endless_game(r, endless);
        GameState s;
        economy::apply_rule_limits(s, r);
        CHECK(s.limits.saturate_all == endless);
        s.cash = 1'999'999'990;
        s.min_cash = 1'000'000'000;
        economy::deposit_interest(s, ev, r);  // + 1,000,000
        CHECK(s.cash == (endless ? 2'000'000'000 : 2'000'999'990));
        s.cash = 2'000'000'000;
        CHECK(economy::cash_plain(s, 200'000'000) == (endless ? 2'000'000'000 : -2'094'967'296));
        CHECK(economy::money_add(s, kI32Max, 1) == (endless ? kI32Max : std::numeric_limits<std::int32_t>::min()));
    }
}

TEST_CASE("endless play: the balance sheet sums do not wrap", "[sim][rules][endless]") {
    for (const bool endless : {false, true}) {
        RuleOptions r;
        r.tweak.higher_cash_cap = endless;
        GameState s;
        economy::apply_rule_limits(s, r);
        s.month = 4;
        s.cash = 2'000'000'000;
        s.land = 1'000'000'000;
        economy::balance_sheet_update(s, r);
        const std::int64_t aktiva = s.aktiva[fiscal_column(4)];
        if (endless) {
            CHECK(aktiva == kI32Max);
            CHECK(s.wealth_tax == 1'000'000'000 / 20);  // the exact sum, not the clamped one
        } else {
            CHECK(aktiva < 0);                          // the original's i32 sum wraps
            CHECK(s.wealth_tax == 1'000'000'000 / 20);  // ... and wraps back when cash is subtracted
        }
    }
}

TEST_CASE("tweak.higher_cash_cap and economy.cash.max: the clamp of the cash bookings", "[sim][rules][endless]") {
    GameState s;
    s.cash = 1'999'999'990;
    economy::book_income(s, Category::trains, 100);
    CHECK(s.cash == 2'000'000'000);  // vanilla cap

    RuleOptions r;
    r.tweak.higher_cash_cap = true;
    CHECK(r.cash_max() == kI32Max);
    CHECK(r.saturating_money());
    economy::apply_rule_limits(s, r);
    economy::book_income(s, Category::trains, 100);
    CHECK(s.cash == 2'000'000'100);
    s.cash = kI32Max - 5;
    economy::book_income(s, Category::trains, 100);
    CHECK(s.cash == kI32Max);
    economy::book_expense(s, Category::trains, -100);  // a negative expense credits, still clamped
    CHECK(s.cash == kI32Max);

    // A mod's rule patch of economy.cash.max now acts on the bookings.
    RuleOptions mod;
    mod.params.cash_max = 1'000'000;
    CHECK_FALSE(mod.saturating_money());
    GameState m;
    economy::apply_rule_limits(m, mod);
    m.cash = 999'990;
    economy::book_income(m, Category::buses, 100);
    CHECK(m.cash == 1'000'000);

    // Simulation keeps the limits in step with its rules, also after the state was replaced.
    Simulation sim{GameState{}, null_world(), Rng{}, r};
    CHECK(sim.state().limits.cash_max == kI32Max);
    sim.state() = GameState{};
    (void)sim.tick();
    CHECK(sim.state().limits.cash_max == kI32Max);
}

TEST_CASE("Endlosspiel preset: all four game-end switches", "[sim][rules][endless]") {
    RuleOptions r;
    CHECK_FALSE(endless_game(r));
    CHECK_FALSE(r.saturating_money());
    set_endless_game(r, true);
    CHECK(endless_game(r));
    CHECK((r.tweak.no_win && r.tweak.no_bankruptcy && r.tweak.no_takeover && r.tweak.no_year_limit));
    CHECK(r.saturating_money());
    CHECK(active_options(r) ==
          std::vector<std::string>{"tweak.no_win", "tweak.no_bankruptcy", "tweak.no_takeover", "tweak.no_year_limit"});
    r.tweak.no_takeover = false;
    CHECK_FALSE(endless_game(r));
    set_endless_game(r, false);
    CHECK(r.vanilla());

    // Every end condition off at once: nothing ends the game.
    set_endless_game(r, true);
    Events ev;
    GameState s;
    s.cash = -1;
    s.year_overflow = s.takeover = true;
    CHECK(economy::check_game_end(s, ev, r) == Outcome::running);
    s.cash = 2'000'000'000;
    CHECK(economy::check_game_end(s, ev, r) == Outcome::running);
}
