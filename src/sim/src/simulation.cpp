#include "oa4/sim/simulation.hpp"

#include <algorithm>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/sim/clock.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim {

Simulation::Simulation(GameState state, World& world, Rng rng, RuleOptions rules)
    : state_(std::move(state)), world_(&world), rng_(rng), rules_(rules) {
    if (rules_.tweak.real_time_rng) {
        rng_.set_source(TermSource::real_time);
        OA4_LOG_INFO("sim", "tweak.real_time_rng: random numbers follow the real-time clock (not reproducible)");
    }
}

Events Simulation::take_events() {
    return std::exchange(events_, {});
}

void Simulation::attach(transport::Network* net, city::City* city) noexcept {
    net_ = net;
    city_ = city;
    if (net_ != nullptr) {
        net_->rules = rules_;  // the transport and city rules read the options there
    }
}

cmd::Target Simulation::target() noexcept {
    return {.state = &state_, .rules = &rules_, .net = net_, .city = city_, .controls = &controls_};
}

void Simulation::submit(const cmd::Command& command, bool free) {
    queue_.push_back({.tick = ticks_, .free = free, .command = command});
}

bool Simulation::schedule(const cmd::Issued& issued) {
    if (issued.tick < ticks_) {
        OA4_LOG_ERROR("cmd", "cannot schedule {} for tick {}: tick {} is already running",
                      cmd::to_string(issued.command), issued.tick, ticks_);
        return false;
    }
    // Keep the queue ordered by tick; commands of the same tick keep their order.
    const auto at = std::upper_bound(queue_.begin(), queue_.end(), issued.tick,
                                     [](std::uint64_t t, const cmd::Issued& q) { return t < q.tick; });
    queue_.insert(at, issued);
    return true;
}

cmd::Result Simulation::execute(const cmd::Issued& issued) {
    const cmd::Result r = cmd::apply(issued.command, target(), issued.free);
    journal_.push_back({.tick = ticks_, .free = issued.free, .command = issued.command});
    results_.push_back({.issued = journal_.back(), .result = r});
    return r;
}

cmd::Result Simulation::execute_now(const cmd::Command& command, bool free) {
    return execute({.tick = ticks_, .free = free, .command = command});
}

cmd::Result Simulation::check(const cmd::Command& command, bool free) {
    return cmd::validate(command, target(), free);  // works on a copy
}

std::vector<Simulation::Executed> Simulation::take_results() {
    return std::exchange(results_, {});
}

Outcome Simulation::tick() {
    if (outcome_ != Outcome::running) {
        return outcome_;
    }
    GameState& s = state_;
    // Step 1: in fast-forward mode every tick counts as an action of the random mix (rng.md).
    if (s.fast_forward) {
        rng_.note_action();
    }
    // Step 6: dispatch of the player's commands.
    while (!queue_.empty() && queue_.front().tick <= ticks_) {
        const cmd::Issued issued = queue_.front();
        queue_.pop_front();
        (void)execute(issued);
    }
    const bool new_hour = clock::advance(s, *world_, events_);
    if (new_hour) {
        if (const auto error = s.validate()) {
            OA4_LOG_FATAL("sim", "invalid game state: {} (cash {} date {}-{}-{} {}:00)", *error, s.cash, s.year,
                          s.month, s.day, s.hour);
            outcome_ = Outcome::invalid_state;
            ++ticks_;
            return outcome_;
        }
        economy::hourly(s, *world_, rng_, events_, rules_);
        if (s.hour == 0) {
            economy::daily(s, *world_, events_, rules_);
        }
    }
    world_->on_vehicle_step(s, s.vehicle_slot);
    if (s.sub_tick % 78 == 0) {
        world_->on_town_growth(s);
    }
    s.vehicle_slot = static_cast<std::uint8_t>((s.vehicle_slot + 1U) % kVehicleSlots);
    if (s.sub_tick == 0) {
        outcome_ = economy::check_game_end(s, events_, rules_);
    }
    ++ticks_;
    return outcome_;
}

Outcome Simulation::run_ticks(std::uint64_t count) {
    for (std::uint64_t i = 0; i < count && outcome_ == Outcome::running; ++i) {
        (void)tick();
    }
    return outcome_;
}

}  // namespace oa4::sim
