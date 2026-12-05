#pragma once
// Subsidiaries ("Filialen", docs/spec/city-and-market.md section 3): building -> category, yearly turnover with the
// news flags, value, the monthly result (economy.md 4) and the monthly asset value (economy.md 6). Trading
// subsidiaries (the 5388 windows) is not specified yet and not modelled.

#include <cstdint>
#include <vector>

#include "oa4/sim/city/state.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::sim::city {

struct CategoryInfo {
    int category = -1;  // -1: no subsidiary building (turnover 0)
    int factor = 0;     // size factor in percent
};

// Table 3.2 for the sprite at max(L0, 3) of cell (x, y); the multi-cell buildings 0xAA..0xB2 count only on the piece
// the footprint test 152e:2b36 names.
[[nodiscard]] CategoryInfo classify(const City& city, int x, int y);
// Yearly turnover T of 1bba:0a3a for cell (x, y); `category` receives the category the building gives.
[[nodiscard]] std::int32_t turnover(const City& city, const GameState& state, int x, int y, int& category);
// 1bba:135e for categories 11 and 20. PROVISIONAL: the spec gives only "same base, factor 100 / 492 and the
// tower-complete term" (3.3, open); this uses V x factor / 100 (category 20 with the tower term), then / 4.
[[nodiscard]] std::int32_t turnover_fixed(const City& city, const GameState& state, int x, int y, unsigned category);
// Value 2142:11f4(c, 5, N, P) (3.4), before the phase adjustment: N = this fiscal year's counter (negative -> 1),
// P = last year's counter (negative -> 0); category > 20 counts as 14.
[[nodiscard]] std::int32_t value(const City& city, const GameState& state, int category, std::int16_t counter,
                                 std::int16_t last_counter);
// Monthly result of every object (day 1): counter += m + 1, out = {m, r} for T >= 0.
void month_results(City& city, const GameState& state, std::vector<SubsidiaryMonth>& out);
// Sum of 25 x phase-adjusted value over all objects (saturating), from the counters 6a1a:9364 / 9764.
[[nodiscard]] std::int32_t value_total(const City& city, const GameState& state);
// 1 April: last year's counters = this year's, then cleared (economy.md 7).
void fiscal_year_close(City& city);

}  // namespace oa4::sim::city
