#pragma once
// News events (docs/spec/city-and-market.md section 6): news_event with its variant picker and effects, the weekly
// countdowns, the weekly random news from the 63-record pool, the calendar news and the reset on load.

#include <cstdint>

#include "oa4/sim/city/state.hpp"
#include "oa4/sim/game_state.hpp"

namespace oa4::sim::city {

// The message-box portrait flags DS:0x2556..0x2559 as bits 0..3 (ui.md 3 step 4; set and cleared by news effects).
[[nodiscard]] std::uint32_t news_portrait_flags(const City& city) noexcept;
// True for the ids news_event ignores at once (6.2 step 1).
[[nodiscard]] bool news_disabled(unsigned n) noexcept;
// news_variant (4d31:06ac): one draw rr(0, 10) for ids with variants; 0 = nothing.
[[nodiscard]] unsigned news_variant(City& city, GameState& state, unsigned n);
// news_event(n) (4d31:0852): returns the id that fired (after the variant picker), 0 if nothing happened.
unsigned news_event(City& city, GameState& state, unsigned n);
// Weekly countdowns (4d31:1318), Monday 0:00.
void news_countdown(City& city, GameState& state);
// Weekly random news (4d31:1542), Monday 0:00 after the countdown.
void news_random(City& city, GameState& state);
// pickG(p) (4d31:1408 / 1472 / 14da): true when an event fired - or when group 1 is blocked (it reports "done").
bool news_pick(City& city, GameState& state, unsigned group, int percent);
// Condition mask of the random news for the current phase and season (4d31:020a).
[[nodiscard]] std::uint8_t news_mask(const GameState& state) noexcept;
// Calendar news of sim_hourly step 9 (8:00 jobs) and of the new month (main-loop.md step 8).
void news_hourly(City& city, GameState& state);
void news_new_month(City& city, GameState& state);
// events_reset (4d31:00aa), at the start of every load: countdowns, CJ bit 7, pool cooldowns, group counters and the
// flags; economy phase 1 and A-IV price 500 (a save's AV then overwrites those two).
void news_reset(City& city, GameState& state);

}  // namespace oa4::sim::city
