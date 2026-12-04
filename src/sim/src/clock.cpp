#include "oa4/sim/clock.hpp"

#include "oa4/core/log.hpp"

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

std::uint8_t calendar_day_type(const GameState& state) noexcept {
    if ((state.month == 1 && state.day <= 3) || (state.month == 12 && state.day >= 26)) {
        return 4;
    }
    if (state.weekday == 5) {
        return 6;
    }
    if (state.weekday == 6) {
        return 1;
    }
    return 0;
}

bool advance(GameState& s, World& world, Events& events) {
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
        ++s.year;
        if (s.year > 999) {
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
