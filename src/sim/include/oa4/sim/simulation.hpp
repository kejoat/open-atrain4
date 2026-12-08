#pragma once
// The tick driver: one call = one pass of the original's main loop as far as the simulation is concerned
// (main-loop.md "Order of work inside one tick": fast-forward counter, command dispatch, clock, hourly jobs incl. the
// daily job at 0:00, vehicle step, town growth, game-end check at the start of an hour).
//
// Player commands (commands/command.hpp) run at step 6, the original's dispatch of input events: submitted commands
// execute at the start of the next tick, in submission order. execute_now() runs a command between two ticks (the
// game's modal windows, during which no tick runs); that is the same as submitting it as the first command of the
// next tick, so the journal records it with that tick. Replaying the journal on the same start state reproduces the
// run bit-exactly.
//
// Mod hooks (mod_hooks.hpp, set_hooks()): time events are queued after the clock step (7), command events after each
// executed command (6), the rest at their call points; the queue is flushed at step 16b, before check_game_end (17),
// which runs the game.end_check filter and dispatches game.won / game.lost at once. Without hooks, or without
// subscribers, nothing of this runs.

#include <cstdint>
#include <deque>
#include <vector>

#include "oa4/sim/commands/command.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/mod_hooks.hpp"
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
    // The mods' hooks (not owned; nullptr = none). Also reaches the attached transport and city models.
    void set_hooks(ModHooks* hooks) noexcept;
    // RuleOptions::modern_construction of this run (the game's Modern / Classic choice), also on the attached network.
    void set_modern_construction(bool on) noexcept;
    [[nodiscard]] ModHooks* hooks() const noexcept { return rules_.hooks; }
    // Events since the last take_events(); the UI turns them into messages.
    [[nodiscard]] Events take_events();
    [[nodiscard]] Outcome outcome() const noexcept { return outcome_; }
    // Ticks completed since construction (the tick index of the next tick).
    [[nodiscard]] std::uint64_t ticks() const noexcept { return ticks_; }

    // --- player commands ---
    // The transport and city models commands act on (may be null: such commands are refused as unavailable).
    void attach(transport::Network* net, city::City* city) noexcept;
    // The attached city model for reading (stock volumes and shares outstanding, building footprints); null when none.
    [[nodiscard]] const city::City* city() const noexcept { return city_; }
    // Queues a command for step 6 of the next tick.
    void submit(const cmd::Command& command, bool free = false);
    // Queues a recorded command for step 6 of tick `issued.tick` (replays); false (and an error log) when that tick
    // has already run.
    bool schedule(const cmd::Issued& issued);
    // Executes a command now, between ticks (see the header comment); returns its result.
    cmd::Result execute_now(const cmd::Command& command, bool free = false);
    // Replay viewer (#266): while locked, submit() and execute_now() change nothing (execute_now answers
    // Reason::replay_locked, nothing is journaled); only schedule()d commands run, so no input can alter the replayed
    // game.
    void set_input_locked(bool locked) noexcept { input_locked_ = locked; }
    [[nodiscard]] bool input_locked() const noexcept { return input_locked_; }
    // Runs the queued commands that are due at the current tick without running a tick: what a recorded game's
    // execute_now() calls after its last tick did, so a replay reaches the same state at that point.
    void run_due_commands();
    // Why set_rule `c` would be refused by the state now (cmd::rule_lock; the rule pages dim such a rule). Cheap: no
    // copy. A running game changes its options only through set_rule (issue #148), so the journal replays them.
    [[nodiscard]] cmd::RuleLock rule_lock(const cmd::SetRule& c);
    // The result the command would have now, computed on a copy (nothing changes, nothing is recorded).
    [[nodiscard]] cmd::Result check(const cmd::Command& command, bool free = false);
    // check() that hands the copy after the command to `inspect` (the remake's ghost preview, cmd::preview).
    cmd::Result preview(const cmd::Command& command, bool free,
                        const std::function<void(const cmd::Target& after)>& inspect);
    // Every executed command in execution order with its tick (the replay journal).
    [[nodiscard]] const std::vector<cmd::Issued>& journal() const noexcept { return journal_; }
    struct Executed {
        cmd::Issued issued;
        cmd::Result result;
    };
    // Results of the commands executed since the last call (the UI shows their messages).
    [[nodiscard]] std::vector<Executed> take_results();
    [[nodiscard]] cmd::Controls& controls() noexcept { return controls_; }
    [[nodiscard]] std::size_t pending_commands() const noexcept { return queue_.size(); }

private:
    [[nodiscard]] cmd::Target target() noexcept;
    cmd::Result execute(const cmd::Issued& issued);
    void queue_command_events(const cmd::Command& command, const cmd::Result& result);
    void queue_time_events(std::uint16_t season_before);
    Outcome game_end_hooks(Outcome vanilla);

    GameState state_;
    World* world_;
    Rng rng_;
    RuleOptions rules_;
    Events events_;
    Outcome outcome_ = Outcome::running;
    std::uint64_t ticks_ = 0;
    transport::Network* net_ = nullptr;
    city::City* city_ = nullptr;
    cmd::Controls controls_{};
    bool input_locked_ = false;
    std::deque<cmd::Issued> queue_;
    std::vector<cmd::Issued> journal_;
    std::vector<Executed> results_;
};

}  // namespace oa4::sim
