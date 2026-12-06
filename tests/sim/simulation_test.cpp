// End-to-end timelines over simulated time: tick -> hour -> day -> month -> year with the jobs of the economy.
#include "oa4/sim/simulation.hpp"

#include <catch2/catch_test_macros.hpp>

#include "oa4/sim/bank.hpp"
#include "oa4/sim/economy.hpp"
#include "sim_test_util.hpp"

using namespace oa4::sim;

namespace {

constexpr std::int32_t kRowValue = 7812;  // 128 rows -> 999,936 units of land
constexpr std::int32_t kLandTotal = 128 * kRowValue;

// New game on the synthetic map: cash 12.5 million units, land 999,936, no share capital.
struct Fixture {
    test::CountingWorld world;
    GameState state;
    Fixture() {
        world.row_value = kRowValue;
        state.land_sum = kLandTotal;
        Events ev;
        economy::start_new_game(state, world, ev, {});
    }
};

std::int32_t sum_of(const Events& events, EventKind kind) {
    std::int32_t sum = 0;
    for (const Event& e : events) {
        if (e.kind == kind) {
            sum += e.a;
        }
    }
    return sum;
}

}  // namespace

TEST_CASE("a tick advances 1/312 hour and drives the hooks", "[sim][simulation]") {
    test::CountingWorld world;
    GameState s;
    s.cash = 5'000'000;
    Simulation sim{s, world};
    CHECK(sim.run_ticks(kTicksPerHour) == Outcome::running);
    CHECK(sim.state().hour == 1);
    CHECK(sim.state().sub_tick == 0);
    CHECK(world.vehicle_steps == 312);
    CHECK(world.town_growth == 4);         // sub-ticks 78, 156, 234 and 0
    CHECK(sim.state().vehicle_slot == 0);  // 312 = 6 * 52
    (void)sim.run_ticks(1);
    CHECK(sim.state().vehicle_slot == 1);
    CHECK(sim.rng().session_ticks() == kTicksPerHour + 1);  // the nominal clock's game ticks (rng.md)
}

TEST_CASE("the nominal clock continues from the generator's saved tick count", "[sim][simulation][rng]") {
    test::CountingWorld world;
    GameState s;
    s.cash = 5'000'000;
    Rng rng{1, TermSource::nominal_clock};
    rng.set_session_ticks(7488 * 3);
    Simulation sim{s, world, rng};
    (void)sim.run_ticks(7488);
    CHECK(sim.rng().session_ticks() == 7488 * 4);
    CHECK(sim.rng().term(0) == Rng::nominal_clock_term(7488 * 4));
}

TEST_CASE("start state of a new game", "[sim][simulation]") {
    Fixture f;
    CHECK(f.state.land == kLandTotal);
    CHECK(f.state.tax_due == kLandTotal / 20 + 10);  // 49,996 + 10
    CHECK(f.state.min_cash == 12'500'000);
}

TEST_CASE("April: deposit interest on day 24, land valuation days 20-25", "[sim][simulation]") {
    Fixture f;
    f.world.row_value = 1;  // so the finished valuation (127 rows) differs from the start value
    Simulation sim{f.state, f.world};

    REQUIRE(test::run_to(sim, 4, 20, 1));  // first row at day 20, 1:00
    CHECK(sim.state().land_valuation_active);
    CHECK(sim.state().land == kLandTotal);
    REQUIRE(test::run_to(sim, 4, 25, 6));  // rows 0..125 done after 6:00 on day 25
    CHECK(sim.state().land_valuation_active);
    CHECK(sim.state().land == kLandTotal);
    REQUIRE(test::run_to(sim, 4, 25, 7));  // row 126 at 7:00 completes the valuation (row 127 never)
    CHECK_FALSE(sim.state().land_valuation_active);
    CHECK(sim.state().land == 127);

    // Day 24, 11:00: 0.1 % of the lowest midnight cash (12,500,000) -> 12,500. Rerun to check just before/after.
    Fixture g;
    Simulation s2{g.state, g.world};
    REQUIRE(test::run_to(s2, 4, 24, 10));
    CHECK(s2.state().cash == 12'500'000);
    REQUIRE(test::run_to(s2, 4, 24, 11));
    CHECK(s2.state().cash == 12'512'500);
    CHECK(s2.state().interest_income == 12'500);
    CHECK(s2.state().min_cash == 0);
    const Events ev = s2.take_events();
    CHECK(sum_of(ev, EventKind::interest_paid) == 12'500);
    // The next midnight records the new cash; 24 May pays 0.1 % of that.
    REQUIRE(test::run_to(s2, 5, 24, 11));
    CHECK(s2.state().cash == 12'512'500 + 12'512);
}

TEST_CASE("1 June 09:00: the tax fixed on 1 April is paid", "[sim][simulation]") {
    Fixture f;
    Simulation sim{f.state, f.world};
    REQUIRE(test::run_to(sim, 6, 1, 8));
    const std::int32_t cash_before = sim.state().cash;
    CHECK(cash_before == 12'500'000 + 12'500 + 12'512);
    CHECK(sim.state().tax_due == 49'996 + 10);
    (void)sim.take_events();
    REQUIRE(test::run_to(sim, 6, 1, 9));
    CHECK(sim.state().cash == cash_before - 50'006);
    CHECK(sim.state().tax_due == 0);
    CHECK(sum_of(sim.take_events(), EventKind::tax_paid) == 50'006);
}

TEST_CASE("rule option no_tax skips the June payment", "[sim][simulation]") {
    Fixture f;
    Simulation sim{f.state, f.world, Rng{}, {.tweak = {.no_tax = true}}};
    REQUIRE(test::run_to(sim, 6, 1, 8));
    const std::int32_t cash_before = sim.state().cash;
    REQUIRE(test::run_to(sim, 6, 1, 10));
    CHECK(sim.state().cash == cash_before);
    CHECK(sim.state().tax_due == 0);
}

TEST_CASE("a one-year loan: paid out with up-front interest, reminder 14 days before, repaid at 11:00",
          "[sim][simulation]") {
    Fixture f;
    f.state.economy_index = 131;  // 9 %
    Simulation sim{f.state, f.world};
    REQUIRE(test::run_to(sim, 4, 7, 10));  // Monday-Friday check below
    // 1 April year 1 is a Tuesday, so 7 April is a Monday: working day, 10:00
    REQUIRE(sim.state().day_type == 0);
    const auto opening = bank::open(sim.state(), sim.rules());
    REQUIRE(opening.refusal == bank::Refusal::none);
    CHECK(opening.rate == 9);
    const std::int32_t cash0 = sim.state().cash;
    const auto loan = bank::take_loan(sim.state(), 1'000'000, 1);
    REQUIRE(loan.result == bank::LoanResult::ok);
    CHECK(loan.interest == 90'000);
    CHECK(sim.state().cash == cash0 + 910'000);
    CHECK(sim.state().loan_slots[0].due == pack_date(2, 4, 7));
    (void)sim.take_events();

    // 14 days before 7 April year 2 is 24 March year 2, 11:00
    REQUIRE(test::run_to(sim, 3, 24, 11));
    CHECK(sim.state().year == 2);
    bool reminded = false;
    for (const Event& e : sim.take_events()) {
        reminded = reminded || e.kind == EventKind::loan_reminder;
    }
    CHECK(reminded);
    CHECK_FALSE(sim.state().loan_slots[0].empty());

    REQUIRE(test::run_to(sim, 4, 7, 10));
    CHECK_FALSE(sim.state().loan_slots[0].empty());  // 10:00: still outstanding
    const std::int32_t cash_10h = sim.state().cash;
    REQUIRE(test::run_to(sim, 4, 7, 11));
    CHECK(sim.state().cash == cash_10h - 1'000'000);
    CHECK(sim.state().loan_slots[0].empty());
    CHECK(sim.state().loans == 0);
}

TEST_CASE("a full fiscal year: annual report, tax due from the closed year, payment on 1 June", "[sim][simulation]") {
    Fixture f;
    Simulation sim{f.state, f.world};
    REQUIRE(test::run_to(sim, 4, 10, 12));
    economy::book_income(sim.state(), Category::trains, 4000);
    (void)sim.take_events();

    REQUIRE(test::run_to(sim, 3, 31, 23, 4'000'000));
    const std::int32_t interest = sum_of(sim.take_events(), EventKind::interest_paid);  // 24 April .. 24 March
    CHECK(interest > 0);
    CHECK(sim.state().year == 2);

    // Midnight 1 April year 2: the daily job closes the year.
    REQUIRE(test::run_to(sim, 4, 1, 1));
    const Events year = sim.take_events();
    std::int32_t report = -1;
    int reports = 0;
    for (const Event& e : year) {
        if (e.kind == EventKind::annual_report) {
            report = e.a;
            ++reports;
        }
    }
    CHECK(reports == 1);
    CHECK(report == 4000 + interest);  // booked income plus the year's deposit interest
    const GameState& s = sim.state();
    CHECK(s.income[0][2][1] == 4000);  // closed year moved to age 1
    CHECK(s.interest_income == 0);
    CHECK(s.ytd_profit == 0);
    // The land value now comes from the monthly valuations: 127 rows (row 127 is never valued).
    CHECK(s.tax_due == report / 2 + 10 + (kLandTotal - kRowValue) / 20);
    for (std::size_t c = 0; c < 11; ++c) {
        CHECK(s.revenue_col[c] == 0);
    }

    // The new amount is paid on 1 June, year 2.
    REQUIRE(test::run_to(sim, 6, 1, 8));
    const std::int32_t due = sim.state().tax_due;
    const std::int32_t cash_before = sim.state().cash;
    REQUIRE(test::run_to(sim, 6, 1, 9));
    CHECK(sim.state().cash == cash_before - due);
}

TEST_CASE("bankruptcy is detected at the start of the next hour", "[sim][simulation]") {
    GameState s;
    s.cash = 0;
    Simulation sim{s};
    CHECK(sim.run_ticks(311) == Outcome::running);  // not at the start of an hour yet
    CHECK(sim.run_ticks(1) == Outcome::lost);
    const Events ev = sim.take_events();
    REQUIRE_FALSE(ev.empty());
    CHECK(ev.back().kind == EventKind::game_lost);
    CHECK(sim.tick() == Outcome::lost);  // stays ended
}

TEST_CASE("winning at 19 billion DM", "[sim][simulation]") {
    GameState s;
    s.cash = 1'900'000'000;
    Simulation sim{s};
    CHECK(sim.run_ticks(kTicksPerHour) == Outcome::won);
}

TEST_CASE("year 999 rolling over ends the game in the same tick", "[sim][simulation]") {
    GameState s;
    s.year = 999;
    s.month = 12;
    s.day = 31;
    s.hour = 23;
    s.sub_tick = 311;
    s.weekday = 3;
    s.cash = 5'000'000;
    Simulation sim{s};
    CHECK(sim.tick() == Outcome::lost);
    CHECK(sim.state().year == 1);
    CHECK(sim.state().year_overflow);
}

TEST_CASE("hour 0 computes the day type before the daily job", "[sim][simulation]") {
    GameState s;
    s.cash = 5'000'000;
    s.month = 4;
    s.day = 3;
    s.weekday = 4;  // Friday 3 April -> Saturday
    s.hour = 23;
    s.sub_tick = 311;
    Simulation sim{s};
    (void)sim.tick();
    CHECK(sim.state().weekday == 5);
    CHECK(sim.state().day_type == 6);
}
