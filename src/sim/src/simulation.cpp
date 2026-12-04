#include "oa4/sim/simulation.hpp"

#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/sim/clock.hpp"
#include "oa4/sim/economy.hpp"

namespace oa4::sim {

Simulation::Simulation(GameState state, World& world, Rng rng, RuleOptions rules)
    : state_(std::move(state)), world_(&world), rng_(rng), rules_(rules) {}

Events Simulation::take_events() {
    return std::exchange(events_, {});
}

Outcome Simulation::tick() {
    if (outcome_ != Outcome::running) {
        return outcome_;
    }
    GameState& s = state_;
    const bool new_hour = clock::advance(s, *world_, events_);
    if (new_hour) {
        if (const auto error = s.validate()) {
            OA4_LOG_FATAL("sim", "invalid game state: {} (cash {} date {}-{}-{} {}:00)", *error, s.cash, s.year,
                          s.month, s.day, s.hour);
            outcome_ = Outcome::invalid_state;
            return outcome_;
        }
        economy::hourly(s, *world_, rng_, events_, rules_);
        if (s.hour == 0) {
            economy::daily(s, *world_, events_);
        }
    }
    world_->on_vehicle_step(s, s.vehicle_slot);
    if (s.sub_tick % 78 == 0) {
        world_->on_town_growth(s);
    }
    s.vehicle_slot = static_cast<std::uint8_t>((s.vehicle_slot + 1U) % kVehicleSlots);
    if (s.sub_tick == 0) {
        outcome_ = economy::check_game_end(s, events_);
    }
    return outcome_;
}

Outcome Simulation::run_ticks(std::uint64_t count) {
    for (std::uint64_t i = 0; i < count && outcome_ == Outcome::running; ++i) {
        (void)tick();
    }
    return outcome_;
}

}  // namespace oa4::sim
