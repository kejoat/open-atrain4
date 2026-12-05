#pragma once
// Mod errors as the log shows them (design docs/design/mod-api.md 9.3, ADR 0003, roadmap M8.12, owner decision D5).
//
// Log modules: "mods" (packages, resolver, loading and the session's mods), "mods.lua" (the Lua runtime: sandboxes
// and every hook call at TRACE) and "mods.<id>" per mod (its print/oa4.log output, its errors, its suspension), so
// `--log-level info,mods.monthly_subsidy=trace` (or OPENA4_LOG) follows one mod without a rebuild.
//
// Every failed call logs one ERROR record in "mods.<id>" (format_mod_error):
//
//   mod 'demo' 1.2.0 (sim) hook 'time.month' at 001-05-01 00:00 tick 0: error 1 of 3: scripts/main.lua:4: boom
//     arguments: year=1 month=5
//     counters: 2000 of 10000000 instructions, 61234 of 67108864 bytes
//     stack traceback:
//     	[C]: in function 'error'
//     	...

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "oa4/scripting/sandbox.hpp"

namespace oa4::sim {
struct GameState;
struct HookEvent;
struct HookInfo;
}  // namespace oa4::sim

namespace oa4::scripting {

// "mods.<id>"; characters a log module name cannot hold become '_' (an empty id gives "mods._").
[[nodiscard]] std::string mod_log_name(std::string_view mod_id);
// The handle of mod_log_name(mod_id) (lives until program exit).
[[nodiscard]] log::Module& mod_log(std::string_view mod_id);

// NOLINTBEGIN(readability-redundant-member-init)
struct ModErrorRecord {
    std::string_view mod{};
    std::string_view version{};
    Context context = Context::sim;
    std::string_view hook{};
    Outcome outcome = Outcome::error;
    std::string_view message{};
    std::string_view traceback{};
    CallDetails details{};
    int errors = 0;      // script errors counted including this one
    int max_errors = 0;  // Limits::max_errors
    std::uint64_t instructions = 0;
    std::uint64_t budget = 0;
    std::size_t memory = 0;
    std::size_t memory_cap = 0;
};
// NOLINTEND(readability-redundant-member-init)

// The record's text: the first line names mod, version, context, hook, date, outcome and message; then the
// arguments, the counters and the Lua traceback, each indented by two spaces (see the header comment).
[[nodiscard]] std::string format_mod_error(const ModErrorRecord& record);

// "001-05-01 00:00 tick 0": game date, hour and sub-tick of the state.
[[nodiscard]] std::string game_date_text(const sim::GameState& state);
// "year=1 month=5": the hook's named arguments ("" without any).
[[nodiscard]] std::string hook_args_text(const sim::HookInfo& info, std::span<const std::int64_t> values);
// The arguments of an event: the named ones, or "name=<event> data=[a, b, c, d]" for a mod event.
[[nodiscard]] std::string event_args_text(const sim::HookEvent& event);

}  // namespace oa4::scripting
