#pragma once
// Parts of the Lua API v1 both contexts share (lua_hooks.cpp: sim, mods_ui.cpp: ui): the per-mod state, the `oa4`
// root with registration, read API, mod info, texts, logging and API version, the deprecated names, and helpers to
// call handler lists. Internal to the scripting module.

#include <lua.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/scripting/api.hpp"
#include "oa4/scripting/mod_info.hpp"
#include "oa4/scripting/sandbox.hpp"
#include "oa4/scripting/sol.hpp"
#include "oa4/sim/game_state.hpp"

namespace oa4::scripting::detail {

// NOLINTBEGIN(readability-redundant-member-init)
struct ModState {
    ModInfo info{};
    Context context = Context::sim;
    ApiConfig api{};
    std::uint32_t declared_revision = 0;
    std::unique_ptr<Sandbox> box{};
    int handlers_ref = LUA_NOREF;                 // registry table: hook name -> array of handlers
    int filters_ref = LUA_NOREF;                  // registry table: hook name -> array of filters
    int api_ref = LUA_NOREF;                      // registry: the mod's `oa4` table
    std::uint64_t mask = 0;                       // sim catalogue hooks with a handler or filter
    std::set<std::string, std::less<>> named{};   // other handlers: mod events, lifecycle, ui events
    bool registering = false;                     // the main script runs: oa4.on / oa4.filter allowed
    const sim::GameState* state = nullptr;        // read API: sim = the hook's state, ui = the snapshot
    const WorldView* world = nullptr;             // read API: the host's models (owned by the host)
    std::set<std::string, std::less<>> warned{};  // deprecated names and missing texts warned this session
    std::uint64_t deprecation_warnings = 0;
};
// NOLINTEND(readability-redundant-member-init)

inline constexpr std::string_view kLifecycleHooks[] = {"game.init", "game.migrate", "game.load", "game.save"};
inline constexpr std::string_view kUiHooks[] = {"ui.screen_opened", "ui.window_opened", "ui.message_shown"};

// Why `info` cannot run on `api` (its declared API is another MAJOR or a newer REVISION); "" if it can.
[[nodiscard]] std::string check_api(const ModInfo& info, const ApiConfig& api);
// Creates the sandbox and the handler tables, binds the shared part of `oa4` (sets m.api_ref) and returns the
// protect() result. `extra` binds the context's own functions into the `oa4` table on the stack top; afterwards the
// deprecated names are bound.
CallResult bind_mod(ModState& m, Limits limits, const std::function<void(sol::table& api)>& extra);
// Runs `main` of the mod's source with registration enabled; logs and returns the result.
CallResult run_main(ModState& m, std::string_view main);

// oa4.on / oa4.filter: checks the name for the context and appends `fn` to the handler list.
void register_hook(ModState& m, std::string_view name, const sol::function& fn, bool filter);
// Pushes the list `name` of the registry table `ref`; false (nothing pushed) when there is none.
bool push_list(lua_State* lua, int ref, std::string_view name);
// True when the mod has a handler for `name` (a lifecycle or ui hook, or a mod event).
[[nodiscard]] bool has_named(const ModState& m, std::string_view name);

const sim::GameState& need_state(const ModState& m, std::string_view what);
// The mod's text `key` formatted with `args`; a missing key gives "[key]" and one WARN per key and session.
[[nodiscard]] std::string resolve_text(ModState& m, std::string_view key, const std::vector<std::string>& args);
// Dotted names of everything bound in the mod's `oa4` table, sorted.
[[nodiscard]] std::vector<std::string> bound_names(ModState& m);

void set_integer(lua_State* lua, std::string_view key, std::int64_t value);
void set_string(lua_State* lua, std::string_view key, std::string_view value);
// The stack value at `index` as text for logs and texts (luaL_tolstring), at most `max` bytes.
[[nodiscard]] std::string to_text(lua_State* lua, int index, std::size_t max = 4096);

}  // namespace oa4::scripting::detail
