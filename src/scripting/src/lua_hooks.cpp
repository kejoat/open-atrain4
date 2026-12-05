#include "oa4/scripting/lua_hooks.hpp"

#include <format>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/scripting/convert.hpp"
#include "oa4/scripting/sol.hpp"

namespace oa4::scripting {

namespace {

constexpr std::int64_t kMaxBooking = 999'999'999;
constexpr std::size_t kMaxEventName = 128;

std::uint64_t bit(sim::HookId id) noexcept {
    return std::uint64_t{1} << static_cast<unsigned>(id);
}

void set_integer(lua_State* lua, std::string_view key, std::int64_t value) {
    lua_pushlstring(lua, key.data(), key.size());
    lua_pushinteger(lua, value);
    lua_rawset(lua, -3);
}

void set_string(lua_State* lua, std::string_view key, std::string_view value) {
    lua_pushlstring(lua, key.data(), key.size());
    lua_pushlstring(lua, value.data(), value.size());
    lua_rawset(lua, -3);
}

// Table of the hook's named integers (event payload or filter context).
void push_named(lua_State* lua, const sim::HookInfo& info, std::span<const std::int64_t> values) {
    lua_createtable(lua, 0, static_cast<int>(sim::kHookArgs) + 1);
    for (std::size_t k = 0; k < sim::kHookArgs && k < values.size(); ++k) {
        if (!info.args[k].empty()) {
            set_integer(lua, info.args[k], values[k]);
        }
    }
}

void push_event(lua_State* lua, const sim::HookEvent& event) {
    if (event.id == sim::HookId::mod_event) {
        lua_createtable(lua, 0, 2);
        set_string(lua, "hook", event.name);
        lua_pushliteral(lua, "data");
        lua_createtable(lua, static_cast<int>(sim::kHookArgs), 0);
        for (std::size_t k = 0; k < sim::kHookArgs; ++k) {
            lua_pushinteger(lua, event.args[k]);
            lua_rawseti(lua, -2, static_cast<lua_Integer>(k + 1));
        }
        lua_rawset(lua, -3);
        return;
    }
    const sim::HookInfo& info = sim::hook_info(event.id);
    push_named(lua, info, event.args);
    set_string(lua, "hook", info.name);
}

// Pushes the handler list `name` of the registry table `ref`; false (nothing pushed) when there is none.
bool push_list(lua_State* lua, int ref, std::string_view name) {
    lua_rawgeti(lua, LUA_REGISTRYINDEX, ref);
    lua_pushlstring(lua, name.data(), name.size());
    if (lua_rawget(lua, -2) != LUA_TTABLE) {
        lua_pop(lua, 2);
        return false;
    }
    lua_remove(lua, -2);
    return true;
}

// The value a filter function returned (top of the stack); raises a Lua error for a wrong type or range.
std::int64_t filter_result(lua_State* lua, const sim::HookInfo& info, bool boolean) {
    std::int64_t out = 0;
    if (boolean && lua_type(lua, -1) == LUA_TBOOLEAN) {
        out = lua_toboolean(lua, -1) != 0 ? 1 : 0;
    } else if (lua_isinteger(lua, -1) != 0) {
        out = lua_tointeger(lua, -1);
    } else {
        luaL_error(lua, "filter '%s' must return %s, got %s", std::string(info.name).c_str(),
                   boolean ? "a boolean" : "an integer", luaL_typename(lua, -1));
    }
    if (out < info.min || out > info.max) {
        const std::string text =
            std::format("filter '{}' returned {} outside [{}, {}]", info.name, out, info.min, info.max);
        luaL_error(lua, "%s", text.c_str());
    }
    return out;
}

}  // namespace

struct LuaModHooks::Mod {
    std::string id;
    std::unique_ptr<Sandbox> box;
    int handlers_ref = LUA_NOREF;               // registry table: hook name -> array of event handlers
    int filters_ref = LUA_NOREF;                // registry table: hook name -> array of filters
    std::uint64_t mask = 0;                     // catalogue hooks with a handler or filter
    std::set<std::string, std::less<>> custom;  // mod events ("<mod_id>.<name>") with a handler
    bool registering = false;                   // the main script runs: oa4.on / oa4.filter allowed
    // Call context (valid only during a call).
    const sim::GameState* state = nullptr;
    std::vector<sim::Effect>* effects = nullptr;  // set only inside an event handler
    bool in_filter = false;
};

namespace {

using Mod = LuaModHooks::Mod;

const sim::GameState& need_state(const Mod& m, std::string_view what) {
    if (m.state == nullptr) {
        throw std::runtime_error(std::format("{}: no game state outside a hook call", what));
    }
    return *m.state;
}

std::vector<sim::Effect>& need_effects(Mod& m, std::string_view what) {
    if (m.effects == nullptr) {
        throw std::runtime_error(std::format("{}: {}", what,
                                             m.in_filter ? "effects are not allowed in filters (filters are pure)"
                                                         : "effects are only allowed in event handlers"));
    }
    return *m.effects;
}

void register_function(Mod& m, std::string_view name, const sol::function& fn, bool filter) {
    const std::string_view api = filter ? "oa4.filter" : "oa4.on";
    if (!m.registering) {
        throw std::runtime_error(
            std::format("{}('{}'): hooks can only be registered while the main script runs", api, name));
    }
    if (!fn.valid()) {
        throw std::invalid_argument(std::format("{}('{}'): the second argument must be a function", api, name));
    }
    const sim::HookInfo* info = sim::find_hook(name);
    if (filter) {
        if (info == nullptr || info->kind != sim::HookKind::filter) {
            throw std::invalid_argument(std::format("{}: '{}' is not a filter hook", api, name));
        }
        m.mask |= bit(info->id);
    } else if (info != nullptr) {
        if (info->kind != sim::HookKind::event || info->id == sim::HookId::mod_event) {
            throw std::invalid_argument(
                std::format("{}: '{}' is not an event hook (filters use oa4.filter)", api, name));
        }
        m.mask |= bit(info->id);
    } else {
        // Any other name is a mod event "<mod_id>.<name>" (this mod's or another's).
        const auto dot = name.find('.');
        if (dot == std::string_view::npos || dot == 0 || dot + 1 == name.size() || name.size() > kMaxEventName) {
            throw std::invalid_argument(
                std::format("{}: unknown hook '{}' (mod events are named '<mod_id>.<name>')", api, name));
        }
        m.custom.emplace(name);
        m.mask |= bit(sim::HookId::mod_event);
    }
    lua_State* lua = fn.lua_state();
    if (!push_list(lua, filter ? m.filters_ref : m.handlers_ref, name)) {
        lua_rawgeti(lua, LUA_REGISTRYINDEX, filter ? m.filters_ref : m.handlers_ref);
        lua_pushlstring(lua, name.data(), name.size());
        lua_newtable(lua);
        lua_rawset(lua, -3);
        lua_pop(lua, 1);
        (void)push_list(lua, filter ? m.filters_ref : m.handlers_ref, name);
    }
    const lua_Integer n = luaL_len(lua, -1);
    fn.push(lua);
    lua_rawseti(lua, -2, n + 1);
    lua_pop(lua, 1);
}

sim::Category category_of(std::string_view name) {
    if (name == "trains") {
        return sim::Category::trains;
    }
    if (name == "buses") {
        return sim::Category::buses;
    }
    if (name == "subsidiaries") {
        return sim::Category::subsidiaries;
    }
    throw std::invalid_argument(
        std::format("oa4.economy.book: category '{}' is not trains, buses or subsidiaries", name));
}

void bind_api(Mod& m, lua_State* lua) {
    sol::state_view state(lua);
    lua_newtable(lua);
    m.handlers_ref = luaL_ref(lua, LUA_REGISTRYINDEX);
    lua_newtable(lua);
    m.filters_ref = luaL_ref(lua, LUA_REGISTRYINDEX);

    Mod* mp = &m;
    sol::table api = state.create_named_table("oa4");
    api.set_function("on",
                     [mp](std::string_view name, const sol::function& fn) { register_function(*mp, name, fn, false); });
    api.set_function("filter",
                     [mp](std::string_view name, const sol::function& fn) { register_function(*mp, name, fn, true); });
    api.set_function("date", [mp](sol::this_state ts) {
        const sim::GameState& s = need_state(*mp, "oa4.date");
        sol::state_view view(ts);
        sol::table t = view.create_table();
        t["year"] = s.year;
        t["month"] = s.month;
        t["day"] = s.day;
        t["hour"] = s.hour;
        t["weekday"] = s.weekday;
        t["season"] = s.season;
        return t;
    });
    api.set_function("cash", [mp]() -> std::int64_t { return need_state(*mp, "oa4.cash").cash; });

    sol::table economy = state.create_table();
    economy.set_function("book", [mp](std::string_view category, std::string_view kind, const sol::object& amount) {
        auto& effects = need_effects(*mp, "oa4.economy.book");
        const sim::Category cat = category_of(category);
        if (kind != "income" && kind != "expense") {
            throw std::invalid_argument(std::format("oa4.economy.book: kind '{}' is not income or expense", kind));
        }
        const std::int64_t value = checked_integer(amount, 0, kMaxBooking, "oa4.economy.book: amount");
        effects.push_back({.kind = sim::EffectKind::book,
                           .args = {static_cast<std::int64_t>(cat), kind == "income" ? 0 : 1, value, 0}});
    });
    economy.set_function("set_index", [mp](const sol::object& value) {
        auto& effects = need_effects(*mp, "oa4.economy.set_index");
        const std::int64_t v = checked_integer(value, std::numeric_limits<std::int32_t>::min(),
                                               std::numeric_limits<std::int32_t>::max(), "oa4.economy.set_index");
        effects.push_back({.kind = sim::EffectKind::set_economy_index, .args = {v, 0, 0, 0}});
    });
    api["economy"] = economy;

    sol::table bank = state.create_table();
    bank.set_function("set_closed", [mp](const sol::object& closed) {
        auto& effects = need_effects(*mp, "oa4.bank.set_closed");
        if (closed.get_type() != sol::type::boolean) {
            throw std::invalid_argument("oa4.bank.set_closed: argument must be a boolean");
        }
        effects.push_back({.kind = sim::EffectKind::set_bank_closed, .args = {closed.as<bool>() ? 1 : 0, 0, 0, 0}});
    });
    api["bank"] = bank;

    sol::table events = state.create_table();
    events.set_function("emit", [mp](std::string_view name, sol::variadic_args data) {
        auto& effects = need_effects(*mp, "oa4.events.emit");
        if (!name.starts_with(mp->id) || name.size() <= mp->id.size() + 1 || name[mp->id.size()] != '.' ||
            name.size() > kMaxEventName) {
            throw std::invalid_argument(
                std::format("oa4.events.emit: event name '{}' must be '{}.<name>' (at most {} characters)", name,
                            mp->id, kMaxEventName));
        }
        if (data.size() > sim::kHookArgs) {
            throw std::invalid_argument(
                std::format("oa4.events.emit: at most {} data values, got {}", sim::kHookArgs, data.size()));
        }
        sim::Effect e{.kind = sim::EffectKind::emit, .name = std::string(name)};
        std::size_t k = 0;
        for (const auto& value : data) {
            const auto object = value.get<sol::object>();
            e.args[k++] = checked_integer(object, std::numeric_limits<std::int64_t>::min() / 2,
                                          std::numeric_limits<std::int64_t>::max() / 2, "oa4.events.emit: data");
        }
        effects.push_back(std::move(e));
    });
    api["events"] = events;
}

}  // namespace

LuaModHooks::LuaModHooks(Limits limits) : limits_(limits) {}

LuaModHooks::~LuaModHooks() = default;

CallResult LuaModHooks::add_mod(std::string mod_id, ScriptSource source, std::string_view main) {
    OA4_LOG_SCOPE("LuaModHooks::add_mod", "mod={} main={}", mod_id, main);
    for (const auto& m : mods_) {
        if (m->id == mod_id) {
            return {.outcome = Outcome::error, .message = std::format("mod '{}' is already loaded", mod_id)};
        }
    }
    auto mod = std::make_unique<Mod>();
    mod->id = mod_id;
    try {
        mod->box = std::make_unique<Sandbox>(
            SandboxConfig{.mod_id = mod_id, .context = Context::sim, .limits = limits_, .source = source});
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("mods", "mod '{}': {}", mod_id, e.what());
        return {.outcome = Outcome::error, .message = e.what()};
    }
    Mod* mp = mod.get();
    CallResult result = mod->box->protect("<api>", [mp](lua_State* lua) { bind_api(*mp, lua); });
    if (!result.ok()) {
        return result;
    }
    const std::optional<std::string> text = source ? source(main) : std::nullopt;
    if (!text) {
        const std::string message = std::format("mod '{}': main script '{}' not found", mod_id, main);
        OA4_LOG_ERROR("mods", "{}", message);
        return {.outcome = Outcome::error, .message = message};
    }
    mod->registering = true;
    result = mod->box->run(main, *text);
    mod->registering = false;
    if (!result.ok()) {
        OA4_LOG_ERROR("mods", "mod '{}': main script '{}' failed: {}; the mod is not loaded", mod_id, main,
                      result.message);
        return result;
    }
    std::string hooks;
    for (std::size_t i = 0; i < sim::kHookCount; ++i) {
        const auto id = static_cast<sim::HookId>(i);
        if ((mod->mask & bit(id)) != 0) {
            subscribe(id);
            hooks += std::format("{}{}", hooks.empty() ? "" : " ", sim::to_string(id));
        }
    }
    for (const std::string& name : mod->custom) {
        hooks += std::format(" {}", name);
    }
    OA4_LOG_INFO("mods", "mod '{}' loaded (load order {}): hooks {}", mod_id, mods_.size() + 1,
                 hooks.empty() ? "none" : hooks);
    mods_.push_back(std::move(mod));
    return result;
}

const Sandbox* LuaModHooks::sandbox(std::string_view mod_id) const noexcept {
    for (const auto& m : mods_) {
        if (m->id == mod_id) {
            return m->box.get();
        }
    }
    return nullptr;
}

std::int64_t LuaModHooks::run_filter(sim::HookId id, std::int64_t value, std::span<const std::int64_t> args,
                                     const sim::GameState& state) {
    const sim::HookInfo& info = sim::hook_info(id);
    const bool boolean = id == sim::HookId::economy_bank_open;
    for (const auto& mp : mods_) {
        Mod& m = *mp;
        if ((m.mask & bit(id)) == 0) {
            continue;
        }
        std::int64_t out = value;
        m.state = &state;
        m.in_filter = true;
        const CallResult result = m.box->protect(info.name, [&m, &out, &info, args, boolean](lua_State* lua) {
            if (!push_list(lua, m.filters_ref, info.name)) {
                return;
            }
            const lua_Integer n = luaL_len(lua, -1);
            for (lua_Integer i = 1; i <= n; ++i) {
                lua_rawgeti(lua, -1, i);
                if (boolean) {
                    lua_pushboolean(lua, out != 0 ? 1 : 0);
                } else {
                    lua_pushinteger(lua, out);
                }
                push_named(lua, info, args);
                lua_call(lua, 2, 1);
                out = filter_result(lua, info, boolean);
                lua_pop(lua, 1);
            }
        });
        m.state = nullptr;
        m.in_filter = false;
        if (result.ok()) {
            value = out;
        }  // else: logged by the sandbox; this mod's filter is skipped, the value goes on unchanged
    }
    return value;
}

void LuaModHooks::run_event(const sim::HookEvent& event, const sim::GameState& state, sim::EffectSink& sink) {
    const bool custom = event.id == sim::HookId::mod_event;
    const std::string_view name = custom ? std::string_view(event.name) : sim::hook_info(event.id).name;
    for (const auto& mp : mods_) {
        Mod& m = *mp;
        if (custom ? !m.custom.contains(name) : (m.mask & bit(event.id)) == 0) {
            continue;
        }
        std::vector<sim::Effect> effects;
        m.state = &state;
        m.effects = &effects;
        const CallResult result = m.box->protect(name, [&m, &event, name](lua_State* lua) {
            if (!push_list(lua, m.handlers_ref, name)) {
                return;
            }
            const lua_Integer n = luaL_len(lua, -1);
            for (lua_Integer i = 1; i <= n; ++i) {
                lua_rawgeti(lua, -1, i);
                push_event(lua, event);
                lua_call(lua, 1, 0);
            }
        });
        m.state = nullptr;
        m.effects = nullptr;
        if (!result.ok()) {
            if (!effects.empty()) {
                OA4_LOG_WARN("mods", "mod '{}' handler '{}' failed: its {} effects are discarded", m.id, name,
                             effects.size());
            }
            continue;
        }
        if (effects.empty()) {
            continue;
        }
        std::string error;
        if (!sink.commit(m.id, effects, error)) {
            ++refused_;
            OA4_LOG_ERROR("mods", "mod '{}' handler '{}' ({}-{}-{} {}:00): effects refused, none applied: {}", m.id,
                          name, state.year, state.month, state.day, state.hour, error);
        }
    }
}

}  // namespace oa4::scripting
