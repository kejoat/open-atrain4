#include "oa4/sim/simulation.hpp"

#include <algorithm>
#include <type_traits>
#include <utility>
#include <variant>

#include "oa4/core/log.hpp"
#include "oa4/sim/clock.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim {

Simulation::Simulation(GameState state, World& world, Rng rng, RuleOptions rules)
    : state_(std::move(state)), world_(&world), rng_(rng), rules_(rules) {
    economy::apply_rule_limits(state_, rules_);
    if (rules_.tweak.real_time_rng) {
        rng_.set_source(TermSource::real_time);
        OA4_LOG_INFO("sim", "tweak.real_time_rng: random numbers follow the real-time clock (not reproducible)");
    }
}

Events Simulation::take_events() {
    return std::exchange(events_, {});
}

void Simulation::set_hooks(ModHooks* hooks) noexcept {
    rules_.hooks = hooks;
    if (net_ != nullptr) {
        net_->rules.hooks = hooks;
    }
}

void Simulation::set_modern_construction(bool on) noexcept {
    rules_.modern_construction = on;
    if (net_ != nullptr) {
        net_->rules.modern_construction = on;
    }
}

void Simulation::attach(transport::Network* net, city::City* city) noexcept {
    net_ = net;
    city_ = city;
    if (net_ != nullptr) {
        net_->rules = rules_;  // the transport and city rules read the options there
        net_->map.unlimited_catalogue = rules_.tweak.unlimited_catalogue;
    }
}

cmd::Target Simulation::target() noexcept {
    economy::apply_rule_limits(state_, rules_);  // the state may have been replaced since the last tick (a load)
    return {
        .state = &state_, .rules = &rules_, .net = net_, .city = city_, .controls = &controls_, .edit_rules = &rules_};
}

cmd::RuleLock Simulation::rule_lock(const cmd::SetRule& c) {
    return cmd::rule_lock(c, target());
}

void Simulation::submit(const cmd::Command& command, bool free) {
    if (input_locked_) {
        OA4_LOG_DEBUG("cmd", "replay: command {} ignored", cmd::to_string(command));
        return;
    }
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
    if (rules_.hooks != nullptr && r.ok() && !issued.free) {
        queue_command_events(issued.command, r);
    }
    return r;
}

void Simulation::queue_command_events(const cmd::Command& command, const cmd::Result& result) {
    // The command layer itself stays hook-free: check() runs it on copies, whose events must not reach the queue.
    std::visit(
        [this, &result, &command](const auto& c) {
            using T = std::remove_cvref_t<decltype(c)>;
            const auto index = static_cast<std::int64_t>(command.index());
            if constexpr (std::is_same_v<T, cmd::LoanTake>) {
                hooks::emit(rules_, HookId::economy_loan_taken, {result.index, c.amount, result.amount});
            } else if constexpr (std::is_same_v<T, cmd::VehicleBuy>) {
                hooks::emit(rules_, HookId::vehicle_bought, {c.slot, c.model, result.amount});
            } else if constexpr (std::is_same_v<T, cmd::VehicleSell>) {
                hooks::emit(rules_, HookId::vehicle_sold, {c.slot, result.amount});
            } else if constexpr (std::is_same_v<T, cmd::TrackDrag> || std::is_same_v<T, cmd::TrackSlope> ||
                                 std::is_same_v<T, cmd::StationTool>) {
                // Screen cell (x, ys) at the view level -> map cell (x, ys + 2 L).
                const HookId id = c.remove != 0 ? HookId::construction_removed : HookId::construction_built;
                hooks::emit(rules_, id, {index, c.x, c.ys + 2 * c.view_level, result.amount});
            } else if constexpr (std::is_same_v<T, cmd::BuildingPlace> || std::is_same_v<T, cmd::BuildingReplace>) {
                hooks::emit(rules_, HookId::construction_built, {index, c.x, c.ys + 2 * c.view_level, result.amount});
            } else if constexpr (std::is_same_v<T, cmd::BuildingRemove> || std::is_same_v<T, cmd::BuildingDemolish>) {
                hooks::emit(rules_, HookId::construction_removed, {index, c.x, c.ys + 2 * c.view_level, result.amount});
            } else if constexpr (std::is_same_v<T, cmd::Demolish>) {
                hooks::emit(rules_, HookId::construction_removed, {index, c.x, c.y, result.amount});
            } else if constexpr (std::is_same_v<T, cmd::PortalBuild>) {
                const HookId id = c.remove != 0 ? HookId::construction_removed : HookId::construction_built;
                hooks::emit(rules_, id, {index, c.x, c.y, result.amount});
            }
        },
        command);
}

void Simulation::queue_time_events(std::uint16_t season_before) {
    const GameState& s = state_;
    hooks::emit(rules_, HookId::time_hour, {s.year, s.month, s.day, s.hour});
    if (s.hour != 0) {
        return;
    }
    if (s.weekday == 0) {
        hooks::emit(rules_, HookId::time_week, {s.year, s.month, s.day});
    }
    hooks::emit(rules_, HookId::time_day, {s.year, s.month, s.day, s.weekday});
    if (s.day == 1) {
        hooks::emit(rules_, HookId::time_month, {s.year, s.month});
        if (s.season != season_before) {
            hooks::emit(rules_, HookId::time_season, {s.season});
        }
        if (s.month == 4) {
            hooks::emit(rules_, HookId::time_fiscal_year, {s.year});
        }
    }
}

Outcome Simulation::game_end_hooks(Outcome vanilla) {
    GameState& s = state_;
    Outcome result = vanilla;
    if (rules_.hooks->subscribed(HookId::game_end_check)) {
        const std::int32_t v = hooks::filter(rules_, HookId::game_end_check, static_cast<std::int32_t>(vanilla),
                                             {s.cash, s.year_overflow ? 1 : 0}, s);
        result = static_cast<Outcome>(v);
        if (result != vanilla) {
            OA4_LOG_INFO("mods", "game.end_check: outcome {} -> {} (cash {})", static_cast<int>(vanilla), v, s.cash);
            // check_game_end pushed game_won / game_lost last; replace it by the filtered outcome's event.
            if (vanilla != Outcome::running && !events_.empty() &&
                (events_.back().kind == EventKind::game_won || events_.back().kind == EventKind::game_lost)) {
                events_.pop_back();
            }
            if (result == Outcome::won) {
                events_.push_back({EventKind::game_won, clamp_i32(s.cash), 0});
            } else if (result == Outcome::lost) {
                events_.push_back({EventKind::game_lost, clamp_i32(s.cash), kLostByMod});
            }
        }
    }
    if (result == Outcome::won) {
        hooks::emit(rules_, HookId::game_won, {s.cash});
    } else if (result == Outcome::lost) {
        const std::int32_t reason =
            !events_.empty() && events_.back().kind == EventKind::game_lost ? events_.back().b : 0;
        hooks::emit(rules_, HookId::game_lost, {s.cash, reason});
    }
    if (rules_.hooks->pending()) {
        (void)hooks::flush(*rules_.hooks, s, rules_,
                           {.net = net_, .city = city_});  // game.won / game.lost at once; the game ends after them
    }
    return result;
}

cmd::Result Simulation::execute_now(const cmd::Command& command, bool free) {
    if (input_locked_) {
        OA4_LOG_DEBUG("cmd", "replay: command {} refused", cmd::to_string(command));
        cmd::Result locked;
        locked.reason = cmd::Reason::replay_locked;
        return locked;
    }
    return execute({.tick = ticks_, .free = free, .command = command});
}

cmd::Result Simulation::check(const cmd::Command& command, bool free) {
    const ModHooks::Mute mute(rules_.hooks);        // the dry run must not queue events
    return cmd::validate(command, target(), free);  // works on a copy
}

cmd::Result Simulation::preview(const cmd::Command& command, bool free,
                                const std::function<void(const cmd::Target& after)>& inspect) {
    const ModHooks::Mute mute(rules_.hooks);
    return cmd::preview(command, target(), free, inspect);
}

void Simulation::run_due_commands() {
    while (!queue_.empty() && queue_.front().tick <= ticks_) {
        const cmd::Issued issued = queue_.front();
        queue_.pop_front();
        (void)execute(issued);
    }
}

std::vector<Simulation::Executed> Simulation::take_results() {
    return std::exchange(results_, {});
}

Outcome Simulation::tick() {
    if (outcome_ != Outcome::running) {
        return outcome_;
    }
    GameState& s = state_;
    economy::apply_rule_limits(s, rules_);  // not saved: follows the rules even after the state was replaced
    // Step 1: in fast-forward mode every tick counts as an action of the random mix (rng.md).
    if (s.fast_forward) {
        rng_.note_action();
    }
    // Step 6: dispatch of the player's commands.
    run_due_commands();
    const std::uint16_t season_before = s.season;
    const bool new_hour = clock::advance(s, *world_, events_, rules_);
    if (new_hour && rules_.hooks != nullptr) {
        queue_time_events(season_before);
    }
    if (new_hour) {
        if (const auto error = s.validate()) {
            OA4_LOG_FATAL("sim", "invalid game state: {} (cash {} date {}-{}-{} {}:00)", *error, s.cash, s.year,
                          s.month, s.day, s.hour);
            outcome_ = Outcome::invalid_state;
            ++ticks_;
            rng_.advance_session_tick();
            return outcome_;
        }
        economy::hourly(s, *world_, rng_, events_, rules_);
        if (s.hour == 0) {
            economy::daily(s, *world_, events_, rules_);
        }
    }
    world_->on_vehicle_step(s, s.vehicle_slot);
    world_->on_planes(s);          // step 12
    world_->on_ships(s);           // step 13
    world_->on_super_projects(s);  // steps 14 / 15
    if (s.sub_tick % 78 == 0) {
        world_->on_town_growth(s);
    }
    // Step 16b: the mods' flush point, before the game-end check (a tax_paid handler can still save the game).
    if (rules_.hooks != nullptr && rules_.hooks->pending()) {
        (void)hooks::flush(*rules_.hooks, s, rules_, {.net = net_, .city = city_});
    }
    s.vehicle_slot = static_cast<std::uint8_t>((s.vehicle_slot + 1U) % kVehicleSlots);
    if (s.sub_tick == 0) {
        outcome_ = economy::check_game_end(s, events_, rules_, world_);
        if (rules_.hooks != nullptr) {
            outcome_ = game_end_hooks(outcome_);
        }
    }
    ++ticks_;
    rng_.advance_session_tick();  // the nominal clock's game ticks (rng.md "Nominal clock")
    return outcome_;
}

Outcome Simulation::run_ticks(std::uint64_t count) {
    for (std::uint64_t i = 0; i < count && outcome_ == Outcome::running; ++i) {
        (void)tick();
    }
    return outcome_;
}

}  // namespace oa4::sim
