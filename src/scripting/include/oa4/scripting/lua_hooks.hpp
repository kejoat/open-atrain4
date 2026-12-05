#pragma once
// Binds sandboxed Lua mod states (sim context, one Sandbox per mod) to the simulation's hook dispatch
// (oa4/sim/mod_hooks.hpp; design docs/design/mod-api.md sections 5 and 6.3, roadmap M8.8). Mods run in the order they
// were added (load order). This is the minimal API the dispatch needs; the full Lua API v1 is M8.9.
//
//   oa4.on(hook, fn)          event handler fn(ev): ev.hook and the hook's payload by name (hook catalogue);
//                             a mod event "<mod_id>.<name>" gets ev.hook = name, ev.data = {4 integers}
//   oa4.filter(hook, fn)      filter fn(value, ctx) -> value: integer (economy.bank.open: boolean); ctx holds the
//                             hook's context integers by name. Filters are pure: effects raise an error inside them.
//   oa4.date()                {year, month, day, hour, weekday, season}
//   oa4.cash()                cash in units of 10 DM
//   effects (event handlers only; validated and applied per handler as one transaction):
//   oa4.economy.book(category, kind, amount)  "trains" | "buses" | "subsidiaries", "income" | "expense", 0..1e9-1
//   oa4.economy.set_index(value)              clamped to the economy index range
//   oa4.bank.set_closed(closed)               boolean
//   oa4.events.emit(name, ...)                "<mod_id>.<name>", up to 4 integers, dispatched in the same flush
//
// oa4.on and oa4.filter work only while the mod's main script runs (the subscriber set is fixed afterwards).

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/scripting/sandbox.hpp"
#include "oa4/sim/mod_hooks.hpp"

namespace oa4::scripting {

class LuaModHooks final : public sim::ModHooks {
public:
    explicit LuaModHooks(Limits limits = {});
    LuaModHooks(const LuaModHooks&) = delete;
    LuaModHooks& operator=(const LuaModHooks&) = delete;
    LuaModHooks(LuaModHooks&&) = delete;
    LuaModHooks& operator=(LuaModHooks&&) = delete;
    ~LuaModHooks() override;

    // Creates the mod's sim-context sandbox, binds the API and runs `main` (a file of `source`). On failure the mod
    // is left out and the result says why (a missing main script is an error too).
    CallResult add_mod(std::string mod_id, ScriptSource source, std::string_view main = "scripts/main.lua");

    [[nodiscard]] std::int64_t run_filter(sim::HookId id, std::int64_t value, std::span<const std::int64_t> args,
                                          const sim::GameState& state) override;
    void run_event(const sim::HookEvent& event, const sim::GameState& state, sim::EffectSink& sink) override;

    [[nodiscard]] std::size_t mod_count() const noexcept { return mods_.size(); }
    // The sandbox of a loaded mod (nullptr if there is none with that id).
    [[nodiscard]] const Sandbox* sandbox(std::string_view mod_id) const noexcept;
    // Effect transactions refused (invalid effect) since construction, over all mods.
    [[nodiscard]] std::uint64_t refused_transactions() const noexcept { return refused_; }

    struct Mod;

private:
    Limits limits_;
    std::vector<std::unique_ptr<Mod>> mods_;
    std::uint64_t refused_ = 0;
};

}  // namespace oa4::scripting
