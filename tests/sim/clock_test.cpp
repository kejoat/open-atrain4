#include "oa4/sim/clock.hpp"

#include <catch2/catch_test_macros.hpp>

#include "sim_test_util.hpp"

using namespace oa4::sim;

namespace {

GameState at(unsigned year, unsigned month, unsigned day, unsigned hour, unsigned sub_tick, unsigned weekday) {
    GameState s;
    s.year = static_cast<std::uint16_t>(year);
    s.month = static_cast<std::uint16_t>(month);
    s.day = static_cast<std::uint16_t>(day);
    s.hour = static_cast<std::uint16_t>(hour);
    s.sub_tick = static_cast<std::uint16_t>(sub_tick);
    s.weekday = static_cast<std::uint16_t>(weekday);
    s.season = static_cast<std::uint16_t>(clock::season_of_month(month));
    return s;
}

}  // namespace

TEST_CASE("days per month and the leap rule (year & 3, no century rule)", "[sim][clock]") {
    CHECK(days_in_month(1, 2) == 28);
    CHECK(days_in_month(4, 2) == 29);
    CHECK(days_in_month(100, 2) == 29);  // 100 & 3 == 0: no century exception
    CHECK(days_in_month(999, 2) == 28);
    CHECK(days_in_month(4, 1) == 31);
    CHECK(days_in_month(4, 4) == 30);
    CHECK(days_in_month(4, 12) == 31);
}

TEST_CASE("fiscal column: April = 11 ... March = 0", "[sim][clock]") {
    CHECK(fiscal_column(4) == 11);
    CHECK(fiscal_column(5) == 10);
    CHECK(fiscal_column(12) == 3);
    CHECK(fiscal_column(1) == 2);
    CHECK(fiscal_column(3) == 0);
}

TEST_CASE("season by month", "[sim][clock]") {
    CHECK(clock::season_of_month(12) == 3);
    CHECK(clock::season_of_month(1) == 3);
    CHECK(clock::season_of_month(2) == 3);
    CHECK(clock::season_of_month(3) == 0);
    CHECK(clock::season_of_month(6) == 0);
    CHECK(clock::season_of_month(7) == 1);
    CHECK(clock::season_of_month(9) == 1);
    CHECK(clock::season_of_month(10) == 2);
    CHECK(clock::season_of_month(11) == 2);
    CHECK(clock::season_of_month(13) == 3);  // January of the next year
}

TEST_CASE("312 ticks make an hour, 7488 a day", "[sim][clock]") {
    test::CountingWorld world;
    Events events;
    GameState s;  // 1 April year 1, 0:00, Tuesday
    for (unsigned i = 1; i < kTicksPerHour; ++i) {
        CHECK_FALSE(clock::advance(s, world, events));
    }
    CHECK(s.sub_tick == 311);
    CHECK(clock::advance(s, world, events));
    CHECK(s.hour == 1);
    CHECK(s.sub_tick == 0);
    for (unsigned i = kTicksPerHour; i < kTicksPerDay; ++i) {
        (void)clock::advance(s, world, events);
    }
    CHECK(s.day == 2);
    CHECK(s.hour == 0);
    CHECK(s.weekday == 2);
}

TEST_CASE("office hours flag: 2 before 9:00, 0 from 9:00 to 16:59, 1 from 17:00", "[sim][clock]") {
    test::CountingWorld world;
    Events events;
    GameState s = at(1, 4, 1, 7, 311, 1);
    (void)clock::advance(s, world, events);  // 8:00
    CHECK(s.office_hours == 2);
    s = at(1, 4, 1, 8, 311, 1);
    (void)clock::advance(s, world, events);  // 9:00
    CHECK(s.office_hours == 0);
    s = at(1, 4, 1, 16, 311, 1);
    (void)clock::advance(s, world, events);  // 17:00
    CHECK(s.office_hours == 1);
    s = at(1, 4, 1, 23, 311, 1);
    (void)clock::advance(s, world, events);  // 0:00
    CHECK(s.office_hours == 2);
}

TEST_CASE("weekday wraps after Sunday and runs the weekly jobs first", "[sim][clock]") {
    test::CountingWorld world;
    Events events;
    GameState s = at(1, 4, 10, 23, 311, 6);  // Sunday 23:59
    (void)clock::advance(s, world, events);
    CHECK(s.weekday == 0);
    CHECK(s.day == 11);
    CHECK(world.weekly == 1);
    s.hour = 23;
    s.sub_tick = 311;
    (void)clock::advance(s, world, events);
    CHECK(s.weekday == 1);
    CHECK(world.weekly == 1);
}

TEST_CASE("month ends incl. leap February", "[sim][clock]") {
    test::CountingWorld world;
    Events events;
    GameState s = at(1, 4, 30, 23, 311, 0);
    (void)clock::advance(s, world, events);
    CHECK((s.month == 5 && s.day == 1));
    CHECK(world.new_months == 1);

    s = at(5, 2, 28, 23, 311, 0);  // non-leap
    (void)clock::advance(s, world, events);
    CHECK((s.month == 3 && s.day == 1));

    s = at(4, 2, 28, 23, 311, 0);  // leap year 4
    (void)clock::advance(s, world, events);
    CHECK((s.month == 2 && s.day == 29));
    s.hour = 23;
    s.sub_tick = 311;
    (void)clock::advance(s, world, events);
    CHECK((s.month == 3 && s.day == 1));
}

TEST_CASE("season change is reported once at the month change", "[sim][clock]") {
    test::CountingWorld world;
    Events events;
    GameState s = at(1, 6, 30, 23, 311, 0);  // June -> July: season 0 -> 1
    REQUIRE(s.season == 0);
    (void)clock::advance(s, world, events);
    CHECK(s.season == 1);
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == EventKind::season_changed);
    CHECK(events[0].a == 1);

    events.clear();
    s = at(1, 8, 31, 23, 311, 0);  // August -> September: same season
    (void)clock::advance(s, world, events);
    CHECK(s.season == 1);
    CHECK(events.empty());
}

TEST_CASE("year change, and year 999 overflow sets the game-over flag", "[sim][clock]") {
    test::CountingWorld world;
    Events events;
    GameState s = at(7, 12, 31, 23, 311, 3);
    (void)clock::advance(s, world, events);
    CHECK((s.year == 8 && s.month == 1 && s.day == 1));
    CHECK(s.season == 3);
    CHECK_FALSE(s.year_overflow);

    s = at(999, 12, 31, 23, 311, 3);
    (void)clock::advance(s, world, events);
    CHECK(s.year == 1);
    CHECK(s.year_overflow);
}

TEST_CASE("calendar day type", "[sim][clock]") {
    CHECK(clock::calendar_day_type(at(1, 4, 5, 0, 0, 0)) == 0);   // Monday
    CHECK(clock::calendar_day_type(at(1, 4, 9, 0, 0, 4)) == 0);   // Friday
    CHECK(clock::calendar_day_type(at(1, 4, 10, 0, 0, 5)) == 6);  // Saturday
    CHECK(clock::calendar_day_type(at(1, 4, 11, 0, 0, 6)) == 1);  // Sunday
    CHECK(clock::calendar_day_type(at(1, 1, 2, 0, 0, 2)) == 4);   // New Year period
    CHECK(clock::calendar_day_type(at(1, 12, 26, 0, 0, 2)) == 4);
    // Fixed holidays (economy.md "Day type" rule 2): 1 January is New Year anyway, 25 December a holiday.
    CHECK(clock::calendar_day_type(at(1, 12, 25, 0, 0, 2)) == 2);
    CHECK(clock::calendar_day_type(at(1, 12, 24, 0, 0, 2)) == 0);
    // Monday windows (rule 3): Easter 14..20 April, May Day 1..7 May, Whit 24..30 May, August 24..30.
    CHECK(clock::calendar_day_type(at(1, 4, 14, 0, 0, 0)) == 2);
    CHECK(clock::calendar_day_type(at(1, 4, 20, 0, 0, 0)) == 2);
    CHECK(clock::calendar_day_type(at(1, 4, 21, 0, 0, 0)) == 0);
    CHECK(clock::calendar_day_type(at(1, 4, 13, 0, 0, 0)) == 0);
    CHECK(clock::calendar_day_type(at(1, 4, 15, 0, 0, 1)) == 0);  // a Tuesday in the window
    CHECK(clock::calendar_day_type(at(1, 5, 7, 0, 0, 0)) == 2);
    CHECK(clock::calendar_day_type(at(1, 5, 8, 0, 0, 0)) == 0);
    CHECK(clock::calendar_day_type(at(1, 5, 24, 0, 0, 0)) == 2);
    CHECK(clock::calendar_day_type(at(1, 8, 30, 0, 0, 0)) == 2);
    CHECK(clock::calendar_day_type(at(1, 6, 24, 0, 0, 0)) == 0);
    // Weekend and New Year overwrite a holiday (rules 4, 5).
    CHECK(clock::calendar_day_type(at(1, 12, 25, 0, 0, 6)) == 1);
    CHECK(clock::calendar_day_type(at(1, 12, 26, 0, 0, 5)) == 4);
}

TEST_CASE("invalid state is detected and stops the simulation", "[sim][clock]") {
    GameState s;
    s.day = 31;  // April has 30 days
    CHECK(s.validate().has_value());
    s.day = 30;
    CHECK_FALSE(s.validate().has_value());

    GameState bad;
    bad.month = 13;
    bad.sub_tick = 311;
    Simulation sim{bad};
    CHECK(sim.tick() == Outcome::invalid_state);
    CHECK(sim.tick() == Outcome::invalid_state);  // stays stopped
}
