#pragma once
// Helpers shared by the sim tests: worlds with counters and a "run until date" loop.

#include <cstdint>

#include "oa4/sim/simulation.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::sim::test {

// Land rows worth `row_value` each; counts the hook calls.
class CountingWorld final : public World {
public:
    std::int32_t row_value = 0;
    std::uint16_t price = 1000;
    std::int32_t subsidiary_total = 0;
    std::vector<SubsidiaryMonth> month_results{};
    int weekly = 0;
    int vehicle_steps = 0;
    int town_growth = 0;
    int new_months = 0;

    std::int32_t land_row_value(unsigned /*row*/) override { return row_value; }
    std::uint16_t vehicle_price(std::uint8_t /*model*/) override { return price; }
    std::int32_t subsidiary_value_total() override { return subsidiary_total; }
    void subsidiary_month_results(std::vector<SubsidiaryMonth>& out) override { out = month_results; }
    void on_weekly(GameState& /*state*/) override { ++weekly; }
    void on_new_month(GameState& /*state*/) override { ++new_months; }
    void on_vehicle_step(GameState& /*state*/, unsigned /*slot*/) override { ++vehicle_steps; }
    void on_town_growth(GameState& /*state*/) override { ++town_growth; }
};

// Ticks until the clock shows month/day/hour at sub-tick 0 (the hour's jobs have run). Returns false if the game
// ended or `limit` ticks passed first.
inline bool run_to(Simulation& sim, unsigned month, unsigned day, unsigned hour, std::uint64_t limit = 4'000'000) {
    for (std::uint64_t i = 0; i < limit; ++i) {
        const GameState& s = sim.state();
        if (s.month == month && s.day == day && s.hour == hour && s.sub_tick == 0) {
            return true;
        }
        if (sim.tick() != Outcome::running) {
            return false;
        }
    }
    return false;
}

}  // namespace oa4::sim::test
