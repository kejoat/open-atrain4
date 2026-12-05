#pragma once
// The sim context of the Lua API v1 (design docs/design/mod-api.md sections 5, 6.1-6.6; roadmap M8.8, M8.9):
// sandboxed Lua states, one per mod, bound to the simulation's hook dispatch (oa4/sim/mod_hooks.hpp). Mods run in
// the order they were added (load order). The functions are listed in the API registry (oa4/scripting/api.hpp) and
// in the generated reference docs/modding/lua-api.md; in short:
//
//   registration   oa4.on(hook, fn), oa4.filter(hook, fn) - only while the main script runs
//   read API       oa4.date(), oa4.cash(), oa4.loans(), oa4.accounts(), oa4.rules.get(), oa4.options.get(),
//                  oa4.stations(), oa4.bus_stops(), oa4.vehicles(), oa4.cell(), oa4.stocks(),
//                  oa4.economy.status(), oa4.subsidiaries(), oa4.mod.*, oa4.text(), oa4.log.*, oa4.API_REVISION
//   effects        oa4.economy.book/set_index, oa4.bank.set_closed, oa4.messages.show, oa4.news.fire,
//                  oa4.city.add_growth_budget, oa4.events.emit - event handlers only, one transaction per handler
//   state          oa4.storage (saved), oa4.random(lo, hi) (per-mod generator; event handlers and game.init only)
//   lifecycle      game.init, game.migrate, game.load, game.save (game_init / game_load / game_save below)
//
// Filters are pure: effects and random draws raise an error inside them; with set_verify_filters() a filter that
// changes oa4.storage is refused too.

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/scripting/api.hpp"
#include "oa4/scripting/mod_info.hpp"
#include "oa4/scripting/sandbox.hpp"
#include "oa4/sim/mod_hooks.hpp"

namespace oa4::scripting {

class LuaModHooks final : public sim::ModHooks {
public:
    explicit LuaModHooks(Limits limits = {}, ApiConfig api = default_api());
    LuaModHooks(const LuaModHooks&) = delete;
    LuaModHooks& operator=(const LuaModHooks&) = delete;
    LuaModHooks(LuaModHooks&&) = delete;
    LuaModHooks& operator=(LuaModHooks&&) = delete;
    ~LuaModHooks() override;

    // Creates the mod's sim-context sandbox, binds the API and runs `main` (a file of info.source). On failure the
    // mod is left out and the result says why (a missing main script, an API revision newer than this build's).
    CallResult add_mod(ModInfo info, std::string_view main = "scripts/main.lua");
    CallResult add_mod(std::string mod_id, ScriptSource source, std::string_view main = "scripts/main.lua");

    // The models the read API reads besides the hook's GameState (not owned).
    void attach(const WorldView& world) noexcept { world_ = world; }

    // --- lifecycle (design 6.1) ---
    // New game, after set-up and before the first tick: seeds every mod's generator from `game_seed`, empties
    // oa4.storage and runs game.init (storage writes and random draws allowed, no effects).
    void game_init(const sim::GameState& state, std::uint64_t game_seed);
    // Before the sidecar is written: runs game.save (storage writes only), then returns one record per mod. A mod
    // whose storage cannot be serialised keeps the record of its last good save (error logged).
    [[nodiscard]] std::vector<ModRecord> game_save(const sim::GameState& state);
    // After a save is loaded: restores every mod's storage and generator from its record; a record written by
    // another version of the mod runs game.migrate(ctx, from_version, storage) first; then game.load (which must not
    // change storage). A mod without a record is new to this save: game_init for it alone. A record with a suspension
    // suspends the mod again (no game.load), so the reloaded game takes the same course (D5).
    void game_load(const sim::GameState& state, std::span<const ModRecord> records, std::uint64_t game_seed);

    [[nodiscard]] std::int64_t run_filter(sim::HookId id, std::int64_t value, std::span<const std::int64_t> args,
                                          const sim::GameState& state) override;
    void run_event(const sim::HookEvent& event, const sim::GameState& state, sim::EffectSink& sink) override;

    // Message boxes the mods' effects asked for, with their texts resolved (the UI shows them).
    [[nodiscard]] std::vector<UiMessage> take_ui_messages();
    // Mods suspended since the last call (D5: after Limits::max_errors script errors, or at once on a budget or
    // memory abort), for the UI's message box; not the ones a save restored as suspended.
    [[nodiscard]] std::vector<ModSuspension> take_suspensions();

    [[nodiscard]] std::size_t mod_count() const noexcept { return mods_.size(); }
    // The sandbox of a loaded mod (nullptr if there is none with that id).
    [[nodiscard]] const Sandbox* sandbox(std::string_view mod_id) const noexcept;
    // Effect transactions refused (invalid effect) since construction, over all mods.
    [[nodiscard]] std::uint64_t refused_transactions() const noexcept { return refused_; }
    // Deprecated names the mod used this session (each warned once).
    [[nodiscard]] std::uint64_t deprecation_warnings(std::string_view mod_id) const noexcept;
    // Dotted names of everything bound in the mod's `oa4` table (for the registry test).
    [[nodiscard]] std::vector<std::string> bound_api(std::string_view mod_id);
    // The mod's oa4.storage as canonical text now (tests, diagnostics); "" if it cannot be serialised.
    [[nodiscard]] std::string storage(std::string_view mod_id);

    struct Mod;

private:
    Mod* find(std::string_view mod_id) const noexcept;
    void init_one(Mod& m, const sim::GameState& state, std::uint64_t game_seed);

    Limits limits_;
    ApiConfig api_;
    WorldView world_{};
    std::vector<std::unique_ptr<Mod>> mods_;
    std::uint64_t refused_ = 0;
};

}  // namespace oa4::scripting
