#pragma once
// sim_clock_advance (main-loop.md): one tick = 1/312 game hour; hour -> day -> month -> year with the leap rule,
// season change and the year-overflow game-over flag.

#include "oa4/sim/game_state.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::sim::clock {

// Season by month: Dec-Feb 3, Mar-Jun 0, Jul-Sep 1, Oct-Nov 2 (month may be 13 = January of the next year).
[[nodiscard]] unsigned season_of_month(unsigned month) noexcept;

// Day type of the current date (calendar_day_type 1177:244c -> 5c31:0xDDB4, economy.md "Day type"): 2 holiday (1 Jan,
// 25/26 Dec and the Monday windows in April, May and August), then 1 Sunday, 6 Saturday, and 4 New Year (Jan 1-3,
// Dec 26-31) over everything; else 0 (working day). `new_year_rest` = false is the US CD's rule (no type 4; issue #280,
// CurrencyRules::new_year_rest): 1 January and 26 December stay holidays, the other days of that period are normal
// days.
[[nodiscard]] std::uint8_t calendar_day_type(const GameState& state, bool new_year_rest = true) noexcept;
// The same with the imported edition's rule (economy.currency).
[[nodiscard]] std::uint8_t calendar_day_type(const GameState& state, const RuleOptions& rules) noexcept;

// Advances one tick. Returns true when a new hour started (sub-tick 0). Weekly jobs, month news and season change
// are reported to `world` / `events` exactly where the original runs them. With tweak.no_year_limit the year stays
// 999 at the turn of the year (no rollover, no game-over flag) and dates beyond it move one year closer
// (freeze_year_dates, World::on_year_frozen; #58).
bool advance(GameState& state, World& world, Events& events, const RuleOptions& rules = {});

// The year-999 turn of the year with tweak.no_year_limit: every loan due date after year 999 moves one year closer, so
// a loan still runs its term although the calendar no longer counts years.
void freeze_year_dates(GameState& state) noexcept;

}  // namespace oa4::sim::clock
