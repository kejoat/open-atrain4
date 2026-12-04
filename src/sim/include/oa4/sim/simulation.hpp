#pragma once
// The tick driver: one call = one pass of the original's main loop as far as the simulation is concerned
// (main-loop.md "Order of work inside one tick": clock, hourly jobs incl. the daily job at 0:00, vehicle step, town
// growth, game-end check at the start of an hour).

#include <cstdint>

#include "oa4/sim/game_state.hpp"
#include "oa4/sim/rng.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::sim {

class Simulation {
public:
    explicit Simulation(GameState state = {}, World& world = null_world(), Rng rng = Rng{}, RuleOptions rules = {});

    // Advances one tick. Returns the game outcome; after won/lost/invalid_state the caller should stop ticking.
    Outcome tick();
    // Runs ticks until `count` are done or the game ends; returns the last outcome.
    Outcome run_ticks(std::uint64_t count);

    [[nodiscard]] GameState& state() noexcept { return state_; }
    [[nodiscard]] const GameState& state() const noexcept { return state_; }
    [[nodiscard]] Rng& rng() noexcept { return rng_; }
    [[nodiscard]] const RuleOptions& rules() const noexcept { return rules_; }
    // Events since the last take_events(); the UI turns them into messages.
    [[nodiscard]] Events take_events();
    [[nodiscard]] Outcome outcome() const noexcept { return outcome_; }

private:
    GameState state_;
    World* world_;
    Rng rng_;
    RuleOptions rules_;
    Events events_;
    Outcome outcome_ = Outcome::running;
};

}  // namespace oa4::sim
