#include "oa4/scripting/lua_hooks.hpp"

#include <format>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

#include "api_bind.hpp"
#include "oa4/core/log.hpp"
#include "oa4/scripting/convert.hpp"
#include "oa4/scripting/mod_errors.hpp"
#include "oa4/scripting/sol.hpp"
#include "oa4/scripting/storage.hpp"

namespace oa4::scripting {

struct LuaModHooks::Mod : detail::ModState {
    // Call context of the sim (valid only during a call).
    std::vector<sim::Effect>* effects = nullptr;  // set only inside an event handler
    bool in_filter = false;
    bool random_allowed = false;  // event handlers and game.init
    ModRng rng;
    std::string last_storage = "{}";  // canonical text of the last good save / load / init
    std::string suspended_at{};       // game date when the sandbox was suspended ("" = running)
};

namespace {

using Mod = LuaModHooks::Mod;
using detail::push_list;

constexpr std::int64_t kMaxBooking = 999'999'999;
constexpr std::size_t kMaxEventName = 128;
constexpr std::size_t kMaxTextKey = 64;
constexpr std::int64_t kMaxPayload = std::numeric_limits<std::int64_t>::max() / 2;

// Notes the game date of a suspension the moment it happens (the sidecar keeps it, design 9.3).
void note_suspension(Mod& m, const sim::GameState& state) {
    if (m.box->suspended() && m.suspended_at.empty()) {
        m.suspended_at = std::format("{:03}-{:02}-{:02} {:02}:00", state.year, state.month, state.day, state.hour);
    }
}

// Error-record details of a lifecycle call (no arguments besides `args`).
CallDetails lifecycle_details(const sim::GameState& state, std::string args = {}) {
    return {.args = std::move(args), .date = game_date_text(state)};
}

std::uint64_t bit(sim::HookId id) noexcept {
    return std::uint64_t{1} << static_cast<unsigned>(id);
}

// Table of the hook's named integers (event payload or filter context).
void push_named(lua_State* lua, const sim::HookInfo& info, std::span<const std::int64_t> values) {
    lua_createtable(lua, 0, static_cast<int>(sim::kHookArgs) + 1);
    for (std::size_t k = 0; k < sim::kHookArgs && k < values.size(); ++k) {
        if (!info.args[k].empty()) {
            detail::set_integer(lua, info.args[k], values[k]);
        }
    }
}

void push_event(lua_State* lua, const sim::HookEvent& event) {
    if (event.id == sim::HookId::mod_event) {
        lua_createtable(lua, 0, 2);
        detail::set_string(lua, "hook", event.name);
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
    detail::set_string(lua, "hook", info.name);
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

std::vector<sim::Effect>& need_effects(Mod& m, std::string_view what) {
    if (m.effects == nullptr) {
        throw std::runtime_error(std::format("{}: {}", what,
                                             m.in_filter ? "effects are not allowed in filters (filters are pure)"
                                                         : "effects are only allowed in event handlers"));
    }
    // Refused here already, so a loop cannot fill host memory (outside the Lua memory cap) before the commit.
    if (m.effects->size() >= sim::kMaxEffectsPerCall) {
        throw std::runtime_error(
            std::format("{}: more than {} effects in one handler call", what, sim::kMaxEffectsPerCall));
    }
    return *m.effects;
}

// The lifecycle context table: {version = "<the mod's version>"}.
void push_ctx(lua_State* lua, const Mod& m) {
    lua_createtable(lua, 0, 1);
    detail::set_string(lua, "version", m.info.version);
}

void push_storage_field(lua_State* lua, const Mod& m) {
    lua_rawgeti(lua, LUA_REGISTRYINDEX, m.api_ref);
    lua_pushliteral(lua, "storage");
    lua_rawget(lua, -2);
    lua_remove(lua, -2);
}

// oa4.storage = the value on the stack top (popped).
void set_storage_field(lua_State* lua, const Mod& m) {
    lua_rawgeti(lua, LUA_REGISTRYINDEX, m.api_ref);
    lua_pushliteral(lua, "storage");
    lua_pushvalue(lua, -3);
    lua_rawset(lua, -3);
    lua_pop(lua, 2);
}

std::string current_storage(lua_State* lua, const Mod& m) {
    push_storage_field(lua, m);
    std::string text = storage_text(lua, -1);
    lua_pop(lua, 1);
    return text;
}

// Calls every handler of the list `name` with the lifecycle context (no results).
void call_lifecycle(lua_State* lua, const Mod& m, std::string_view name) {
    if (!push_list(lua, m.handlers_ref, name)) {
        return;
    }
    const lua_Integer n = luaL_len(lua, -1);
    for (lua_Integer i = 1; i <= n; ++i) {
        lua_rawgeti(lua, -1, i);
        push_ctx(lua, m);
        lua_call(lua, 1, 0);
    }
    lua_pop(lua, 1);
}

std::optional<std::string> serialize(Mod& m) {
    std::optional<std::string> out;
    (void)m.box->protect("<storage>", [&m, &out](lua_State* lua) { out = current_storage(lua, m); });
    return out;
}

void bind_sim(Mod& m, lua_State* lua, sol::table& api) {
    sol::state_view state(lua);
    Mod* mp = &m;
    api.set_function(
        "filter", [mp](std::string_view name, const sol::function& fn) { detail::register_hook(*mp, name, fn, true); });
    api["storage"] = state.create_table();
    api.set_function("random", [mp](const sol::object& a, const sol::object& b) -> std::int64_t {
        if (!mp->random_allowed) {
            throw std::runtime_error(mp->in_filter ? "oa4.random: random draws are not allowed in filters (filters "
                                                     "are pure)"
                                                   : "oa4.random: only in event handlers and game.init");
        }
        constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
        constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
        std::int64_t lo = 1;
        std::int64_t hi = 0;
        if (b.valid() && b.get_type() != sol::type::lua_nil) {
            lo = checked_integer(a, kMin, kMax, "oa4.random: lo");
            hi = checked_integer(b, kMin, kMax, "oa4.random: hi");
        } else {
            hi = checked_integer(a, 1, kMax, "oa4.random: n");
        }
        if (lo > hi) {
            throw std::invalid_argument(std::format("oa4.random: lo {} is greater than hi {}", lo, hi));
        }
        return mp->rng.range(lo, hi);
    });

    auto economy = api.get<sol::table>("economy");
    economy.set_function("book", [mp](std::string_view category, std::string_view kind, const sol::object& amount) {
        auto& effects = need_effects(*mp, "oa4.economy.book");
        std::int64_t cat = 0;
        if (category == "trains") {
            cat = 0;
        } else if (category == "buses") {
            cat = 1;
        } else if (category == "subsidiaries") {
            cat = 2;
        } else {
            throw std::invalid_argument(
                std::format("oa4.economy.book: category '{}' is not trains, buses or subsidiaries", category));
        }
        if (kind != "income" && kind != "expense") {
            throw std::invalid_argument(std::format("oa4.economy.book: kind '{}' is not income or expense", kind));
        }
        const std::int64_t value = checked_integer(amount, 0, kMaxBooking, "oa4.economy.book: amount");
        effects.push_back({.kind = sim::EffectKind::book, .args = {cat, kind == "income" ? 0 : 1, value, 0}});
    });
    economy.set_function("set_index", [mp](const sol::object& value) {
        auto& effects = need_effects(*mp, "oa4.economy.set_index");
        const std::int64_t v = checked_integer(value, std::numeric_limits<std::int32_t>::min(),
                                               std::numeric_limits<std::int32_t>::max(), "oa4.economy.set_index");
        effects.push_back({.kind = sim::EffectKind::set_economy_index, .args = {v, 0, 0, 0}});
    });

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
        const std::string& id = mp->info.id;
        if (!name.starts_with(id) || name.size() <= id.size() + 1 || name[id.size()] != '.' ||
            name.size() > kMaxEventName) {
            throw std::invalid_argument(
                std::format("oa4.events.emit: event name '{}' must be '{}.<name>' (at most {} characters)", name, id,
                            kMaxEventName));
        }
        if (data.size() > sim::kHookArgs) {
            throw std::invalid_argument(
                std::format("oa4.events.emit: at most {} data values, got {}", sim::kHookArgs, data.size()));
        }
        sim::Effect e{.kind = sim::EffectKind::emit, .name = std::string(name)};
        std::size_t k = 0;
        for (const auto& value : data) {
            e.args[k++] = checked_integer(value.get<sol::object>(), -kMaxPayload, kMaxPayload, "oa4.events.emit: data");
        }
        effects.push_back(std::move(e));
    });
    api["events"] = events;

    sol::table messages = state.create_table();
    messages.set_function("show", [mp](std::string_view key, sol::variadic_args data) {
        auto& effects = need_effects(*mp, "oa4.messages.show");
        if (key.empty() || key.size() > kMaxTextKey) {
            throw std::invalid_argument(
                std::format("oa4.messages.show: text key '{}' must have 1..{} characters", key, kMaxTextKey));
        }
        if (data.size() > sim::kHookArgs) {
            throw std::invalid_argument(
                std::format("oa4.messages.show: at most {} values, got {}", sim::kHookArgs, data.size()));
        }
        sim::Effect e{.kind = sim::EffectKind::message, .name = std::string(key)};
        std::size_t k = 0;
        for (const auto& value : data) {
            e.args[k++] =
                checked_integer(value.get<sol::object>(), -kMaxPayload, kMaxPayload, "oa4.messages.show: value");
        }
        effects.push_back(std::move(e));
    });
    api["messages"] = messages;

    sol::table news = state.create_table();
    news.set_function("fire", [mp](const sol::object& id) {
        auto& effects = need_effects(*mp, "oa4.news.fire");
        const std::int64_t n = checked_integer(id, 1, 149, "oa4.news.fire: news id");
        effects.push_back({.kind = sim::EffectKind::news_fire, .args = {n, 0, 0, 0}});
    });
    api["news"] = news;

    sol::table city = state.create_table();
    city.set_function("add_growth_budget", [mp](const sol::object& site, const sol::object& amount) {
        auto& effects = need_effects(*mp, "oa4.city.add_growth_budget");
        const std::int64_t k = checked_integer(site, 0, 99, "oa4.city.add_growth_budget: site");
        const std::int64_t n = checked_integer(amount, -30'000, 30'000, "oa4.city.add_growth_budget: amount");
        effects.push_back({.kind = sim::EffectKind::growth_budget, .args = {k, n, 0, 0}});
    });
    api["city"] = city;
}

}  // namespace

LuaModHooks::LuaModHooks(Limits limits, ApiConfig api) : limits_(limits), api_(api) {}

LuaModHooks::~LuaModHooks() = default;

CallResult LuaModHooks::add_mod(std::string mod_id, ScriptSource source, std::string_view main) {
    return add_mod(ModInfo{.id = std::move(mod_id),
                           .version = "0.0.0",
                           .api = std::nullopt,
                           .settings = {},
                           .text = {},
                           .source = std::move(source)},
                   main);
}

CallResult LuaModHooks::add_mod(ModInfo info, std::string_view main) {
    OA4_LOG_SCOPE("LuaModHooks::add_mod", "mod={} version={} main={}", info.id, info.version, main);
    if (find(info.id) != nullptr) {
        return {.outcome = Outcome::error, .message = std::format("mod '{}' is already loaded", info.id)};
    }
    auto mod = std::make_unique<Mod>();
    mod->info = std::move(info);
    mod->context = Context::sim;
    mod->api = api_;
    mod->world = &world_;
    Mod* mp = mod.get();
    CallResult result = detail::bind_mod(*mod, limits_, [mp](sol::table& api) { bind_sim(*mp, api.lua_state(), api); });
    if (!result.ok()) {
        return result;
    }
    result = detail::run_main(*mod, main);
    if (!result.ok()) {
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
    for (const std::string& name : mod->named) {
        hooks += std::format(" {}", name);
    }
    OA4_LOG_INFO("mods", "mod '{}' {} loaded (sim, load order {}): hooks {}", mod->info.id, mod->info.version,
                 mods_.size() + 1, hooks.empty() ? "none" : hooks);
    mods_.push_back(std::move(mod));
    return result;
}

LuaModHooks::Mod* LuaModHooks::find(std::string_view mod_id) const noexcept {
    for (const auto& m : mods_) {
        if (m->info.id == mod_id) {
            return m.get();
        }
    }
    return nullptr;
}

const Sandbox* LuaModHooks::sandbox(std::string_view mod_id) const noexcept {
    const Mod* m = find(mod_id);
    return m == nullptr ? nullptr : m->box.get();
}

std::uint64_t LuaModHooks::deprecation_warnings(std::string_view mod_id) const noexcept {
    const Mod* m = find(mod_id);
    return m == nullptr ? 0 : m->deprecation_warnings;
}

std::vector<std::string> LuaModHooks::bound_api(std::string_view mod_id) {
    Mod* m = find(mod_id);
    return m == nullptr ? std::vector<std::string>{} : detail::bound_names(*m);
}

std::string LuaModHooks::storage(std::string_view mod_id) {
    Mod* m = find(mod_id);
    if (m == nullptr) {
        return {};
    }
    return serialize(*m).value_or("");
}

void LuaModHooks::init_one(Mod& m, const sim::GameState& state, std::uint64_t game_seed) {
    m.rng.set_state(ModRng::seed_for(game_seed, m.info.id));
    m.state = &state;
    m.random_allowed = true;
    const CallResult r = m.box->protect(
        "game.init",
        [&m](lua_State* lua) {
            lua_newtable(lua);
            set_storage_field(lua, m);
            call_lifecycle(lua, m, "game.init");
        },
        [&state, game_seed] { return lifecycle_details(state, std::format("seed={}", game_seed)); });
    m.random_allowed = false;
    m.state = nullptr;
    note_suspension(m, state);
    if (!r.ok()) {
        OA4_LOG_TO(log::Level::error, m.box->log_module(), "mod '{}': game.init failed: {}", m.info.id, r.message);
    }
    m.last_storage = serialize(m).value_or("{}");
}

void LuaModHooks::game_init(const sim::GameState& state, std::uint64_t game_seed) {
    OA4_LOG_SCOPE("LuaModHooks::game_init", "mods={} seed={}", mods_.size(), game_seed);
    for (const auto& m : mods_) {
        init_one(*m, state, game_seed);
    }
}

std::vector<ModRecord> LuaModHooks::game_save(const sim::GameState& state) {
    std::vector<ModRecord> out;
    for (const auto& mp : mods_) {
        Mod& m = *mp;
        if (!m.box->suspended()) {
            m.state = &state;
            (void)m.box->protect(
                "game.save", [&m](lua_State* lua) { call_lifecycle(lua, m, "game.save"); },
                [&state] { return lifecycle_details(state); });
            m.state = nullptr;
            note_suspension(m, state);
        }
        if (m.box->suspended()) {  // no calls any more: the last good storage stays
            out.push_back({.mod = m.info.id,
                           .version = m.info.version,
                           .storage = m.last_storage,
                           .rng = m.rng.state(),
                           .suspended = m.box->suspend_reason(),
                           .suspended_at = m.suspended_at,
                           .errors = m.box->error_count()});
            continue;
        }
        if (std::optional<std::string> text = serialize(m)) {
            m.last_storage = std::move(*text);
        } else {
            OA4_LOG_TO(log::Level::error, m.box->log_module(),
                       "mod '{}': oa4.storage cannot be saved; the save keeps its last good storage", m.info.id);
        }
        out.push_back({.mod = m.info.id,
                       .version = m.info.version,
                       .storage = m.last_storage,
                       .rng = m.rng.state(),
                       .suspended = {},
                       .suspended_at = {},
                       .errors = m.box->error_count()});
    }
    return out;
}

void LuaModHooks::game_load(const sim::GameState& state, std::span<const ModRecord> records, std::uint64_t game_seed) {
    OA4_LOG_SCOPE("LuaModHooks::game_load", "mods={} records={}", mods_.size(), records.size());
    for (const auto& mp : mods_) {
        Mod& m = *mp;
        const ModRecord* rec = nullptr;
        for (const ModRecord& r : records) {
            if (r.mod == m.info.id) {
                rec = &r;
            }
        }
        if (rec == nullptr) {
            OA4_LOG_INFO("mods", "mod '{}' is new to this save: game.init", m.info.id);
            init_one(m, state, game_seed);
            continue;
        }
        m.rng.set_state(rec->rng);
        m.box->set_error_count(rec->errors);  // the count goes on where the saved game left it (D5)
        m.state = &state;
        const bool migrate = rec->version != m.info.version && detail::has_named(m, "game.migrate");
        const auto migrate_details = [&state, rec] {
            return lifecycle_details(state, std::format("from_version={}", log::untrusted(rec->version, 64)));
        };
        CallResult r = m.box->protect(
            "game.migrate",
            [&m, rec, migrate](lua_State* lua) {
                push_storage(lua, rec->storage);
                if (migrate && push_list(lua, m.handlers_ref, "game.migrate")) {
                    const lua_Integer n = luaL_len(lua, -1);
                    for (lua_Integer i = 1; i <= n; ++i) {
                        lua_rawgeti(lua, -1, i);
                        push_ctx(lua, m);
                        lua_pushlstring(lua, rec->version.data(), rec->version.size());
                        lua_pushvalue(lua, -5);  // the storage table below the list
                        lua_call(lua, 3, 1);
                        if (lua_type(lua, -1) != LUA_TTABLE) {
                            luaL_error(lua, "game.migrate must return the storage table, got %s",
                                       luaL_typename(lua, -1));
                        }
                        lua_replace(lua, -3);
                    }
                    lua_pop(lua, 1);
                }
                set_storage_field(lua, m);
            },
            migrate_details);
        if (!r.ok()) {
            OA4_LOG_TO(log::Level::error, m.box->log_module(),
                       "mod '{}': loading its storage (version {} -> {}) failed: {}; stored data kept as is", m.info.id,
                       log::untrusted(rec->version, 64), m.info.version, r.message);
            r = m.box->protect("<storage>", [&m, rec](lua_State* lua) {
                push_storage(lua, rec->storage);
                set_storage_field(lua, m);
            });
            if (!r.ok()) {
                (void)m.box->protect("<storage>", [&m](lua_State* lua) {
                    lua_newtable(lua);
                    set_storage_field(lua, m);
                });
            }
        } else if (migrate) {
            OA4_LOG_TO(log::Level::info, m.box->log_module(), "mod '{}': storage migrated from version {} to {}",
                       m.info.id, log::untrusted(rec->version, 64), m.info.version);
        }
        if (!rec->suspended.empty()) {
            // Suspended when the game was saved: stays suspended, so the reload takes the same course (D5).
            m.box->suspend(rec->suspended);
            m.suspended_at = rec->suspended_at;
            m.state = nullptr;
            m.last_storage = rec->storage;
            continue;
        }
        const std::optional<std::string> before = serialize(m);
        (void)m.box->protect(
            "game.load", [&m](lua_State* lua) { call_lifecycle(lua, m, "game.load"); },
            [&state] { return lifecycle_details(state); });
        const std::optional<std::string> after = serialize(m);
        if (before && after != before) {
            OA4_LOG_TO(log::Level::error, m.box->log_module(),
                       "mod '{}': game.load changed oa4.storage (not allowed); the change is undone", m.info.id);
            (void)m.box->protect("<storage>", [&m, &before](lua_State* lua) {
                push_storage(lua, *before);
                set_storage_field(lua, m);
            });
        }
        m.state = nullptr;
        note_suspension(m, state);
        m.last_storage = before.value_or("{}");
    }
}

std::int64_t LuaModHooks::run_filter(sim::HookId id, std::int64_t value, std::span<const std::int64_t> args,
                                     const sim::GameState& state) {
    const sim::HookInfo& info = sim::hook_info(id);
    const bool boolean = id == sim::HookId::economy_bank_open;
    const bool verify = verify_filters();
    for (const auto& mp : mods_) {
        Mod& m = *mp;
        if ((m.mask & bit(id)) == 0) {
            continue;
        }
        std::int64_t out = value;
        m.state = &state;
        m.in_filter = true;
        const auto details = [&info, &state, value, args] {
            const std::string named = hook_args_text(info, args);
            return CallDetails{.args = std::format("value={}{}{}", value, named.empty() ? "" : " ", named),
                               .date = game_date_text(state)};
        };
        const CallResult result = m.box->protect(
            info.name,
            [&m, &out, &info, args, boolean, verify](lua_State* lua) {
                if (!push_list(lua, m.filters_ref, info.name)) {
                    return;
                }
                const std::string before = verify ? current_storage(lua, m) : std::string{};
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
                if (verify && current_storage(lua, m) != before) {
                    push_storage(lua, before);
                    set_storage_field(lua, m);
                    luaL_error(lua, "filter '%s' changed oa4.storage (filters are pure)",
                               std::string(info.name).c_str());
                }
            },
            details);
        m.state = nullptr;
        m.in_filter = false;
        note_suspension(m, state);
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
        if (custom ? !detail::has_named(m, name) : (m.mask & bit(event.id)) == 0) {
            continue;
        }
        std::vector<sim::Effect> effects;
        m.state = &state;
        m.effects = &effects;
        m.random_allowed = true;
        const auto details = [&event, &state] {
            return CallDetails{.args = event_args_text(event), .date = game_date_text(state)};
        };
        const CallResult result = m.box->protect(
            name,
            [&m, &event, name](lua_State* lua) {
                if (!push_list(lua, m.handlers_ref, name)) {
                    return;
                }
                const lua_Integer n = luaL_len(lua, -1);
                for (lua_Integer i = 1; i <= n; ++i) {
                    lua_rawgeti(lua, -1, i);
                    push_event(lua, event);
                    lua_call(lua, 1, 0);
                }
            },
            details);
        m.state = nullptr;
        m.effects = nullptr;
        m.random_allowed = false;
        note_suspension(m, state);
        if (!result.ok()) {
            if (!effects.empty()) {
                OA4_LOG_TO(log::Level::warn, m.box->log_module(),
                           "mod '{}' handler '{}' failed: its {} effects are discarded", m.info.id, name,
                           effects.size());
            }
            continue;
        }
        if (effects.empty()) {
            continue;
        }
        std::string error;
        if (!sink.commit(m.info.id, effects, error)) {
            ++refused_;
            OA4_LOG_TO(log::Level::error, m.box->log_module(),
                       "mod '{}' handler '{}' at {}: effects refused, none applied: {}\n  arguments: {}", m.info.id,
                       name, game_date_text(state), error, event_args_text(event));
        }
    }
}

std::vector<ModSuspension> LuaModHooks::take_suspensions() {
    std::vector<ModSuspension> out;
    for (const auto& m : mods_) {
        if (std::optional<ModSuspension> s = m->box->take_suspension()) {
            out.push_back(std::move(*s));
        }
    }
    return out;
}

std::vector<UiMessage> LuaModHooks::take_ui_messages() {
    std::vector<UiMessage> out;
    for (const sim::ModMessage& msg : take_messages()) {
        std::vector<std::string> args;
        for (const std::int64_t a : msg.args) {
            args.push_back(std::to_string(a));
        }
        Mod* m = find(msg.mod);
        out.push_back({.mod = msg.mod,
                       .key = msg.key,
                       .text = m != nullptr ? detail::resolve_text(*m, msg.key, args) : std::format("[{}]", msg.key)});
    }
    return out;
}

}  // namespace oa4::scripting
