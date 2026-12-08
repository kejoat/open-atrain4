#include "oa4/sim/clock.hpp"

#include <array>
#include <cstddef>

#include "oa4/core/log.hpp"
#include "oa4/sim/currency.hpp"

namespace oa4::sim::clock {

unsigned season_of_month(unsigned month) noexcept {
    const unsigned m = ((month + 11U) % 12U) + 1U;  // 13 -> 1
    if (m == 12 || m <= 2) {
        return 3;
    }
    if (m <= 6) {
        return 0;
    }
    return m <= 9 ? 1U : 2U;
}

std::uint8_t calendar_day_type(const GameState& state, bool new_year_rest) noexcept {
    // Rules in order, later ones overwrite (economy.md "Day type"). Fixed holidays: two signed day bytes per month
    // (DS:0x3296; 0 never matches): 1 January, 25 and 26 December.
    constexpr std::array<std::array<std::int8_t, 2>, 12> kHolidays{
        {{1, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {25, 26}}};
    const int m = state.month;
    const int d = state.day;
    std::uint8_t type = 0;
    if (m >= 1 && m <= 12) {
        const auto& h = kHolidays[static_cast<std::size_t>(m - 1)];
        if (d == h[0] || d == h[1]) {
            type = 2;
        }
    }
    // Monday windows: Easter (14..20 April), May Day (1..7 May), Whit (24..30 May), August bank holiday (24..30
    // August).
    if (state.weekday == 0 && ((m == 4 && d >= 14 && d <= 20) || (m == 5 && d >= 1 && d <= 7) ||
                               (m == 5 && d >= 24 && d <= 30) || (m == 8 && d >= 24 && d <= 30))) {
        type = 2;
    }
    if (state.weekday == 6) {
        type = 1;
    } else if (state.weekday == 5) {
        type = 6;
    }
    // The US CD has no New Year rest (#280): 2 to 3 January and 27 to 31 December are working days there.
    if (new_year_rest && ((m == 1 && d <= 3) || (m == 12 && d >= 26))) {
        type = 4;
    }
    return type;
}

std::uint8_t calendar_day_type(const GameState& state, const RuleOptions& rules) noexcept {
    return calendar_day_type(state, currency_rules(rules.params.currency).new_year_rest);
}

void freeze_year_dates(GameState& s) noexcept {
    for (Loan& loan : s.loan_slots) {
        if (!loan.empty() && (loan.due >> 16U) > 999U) {
            loan.due -= 1U << 16U;
        }
    }
}

bool advance(GameState& s, World& world, Events& events, const RuleOptions& rules) {
    ++s.sub_tick;
    if (s.sub_tick >= kTicksPerHour) {
        s.sub_tick = 0;
        ++s.hour;
        if (s.hour >= 24) {
            s.hour = 0;
        }
    }
    if (s.sub_tick != 0) {
        return false;
    }
    s.office_hours = s.hour >= 17 ? 1 : (s.hour < 9 ? 2 : 0);
    OA4_LOG_TRACE("sim", "clock: new hour {} (day {} month {} year {} weekday {} office_hours {})", s.hour, s.day,
                  s.month, s.year, s.weekday, s.office_hours);
    if (s.hour != 0) {
        return true;
    }

    // New day. The weekly jobs run before the day is incremented.
    ++s.weekday;
    if (s.weekday > 6) {
        s.weekday = 0;
        world.on_weekly(s);
    }
    ++s.day;
    if (s.day > days_in_month(s.year, s.month)) {
        s.day = 1;
        ++s.month;
        const unsigned season = season_of_month(s.month);
        world.on_new_month(s);
        if (season != s.season) {
            OA4_LOG_DEBUG("sim", "clock: season {} -> {} (month {})", s.season, season, s.month);
            s.season = static_cast<std::uint16_t>(season);
            events.push_back({EventKind::season_changed, static_cast<std::int32_t>(season), 0});
            world.on_season_changed(s);
        }
    }
    if (s.month > 12) {
        s.month = 1;
        if (s.year >= 999 && rules.tweak.no_year_limit) {
            // #58: the 3-digit year stays 999; the loan and news dates (year << 16 compares) move one year closer.
            OA4_LOG_INFO("sim", "clock: tweak.no_year_limit, year {} stays at the turn of the year", s.year);
            s.year = 999;
            freeze_year_dates(s);
            world.on_year_frozen(s);
        } else if (++s.year > 999) {
            OA4_LOG_WARN("sim", "clock: year overflow, year 999 rolled over; game over flag set (year {} -> 1)",
                         s.year);
            s.year = 1;
            s.year_overflow = true;
        }
    }
    OA4_LOG_DEBUG("sim", "clock: new day {}-{:02}-{:02} weekday {} season {}", s.year, s.month, s.day, s.weekday,
                  s.season);
    return true;
}

}  // namespace oa4::sim::clock
