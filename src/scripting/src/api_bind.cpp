#include "api_bind.hpp"

#include <algorithm>
#include <format>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/scripting/convert.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/mod_hooks.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/map_layers.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::scripting::detail {

namespace {

constexpr std::size_t kMaxEventName = 128;
constexpr std::size_t kMaxTextKeyShown = 64;  // longer text keys are cut in the "[key]" fallback
constexpr std::size_t kMaxWarned = 256;       // entries of ModState::warned (one WARN each)

std::uint64_t bit(sim::HookId id) noexcept {
    return std::uint64_t{1} << static_cast<unsigned>(id);
}

bool listed(std::span<const std::string_view> list, std::string_view name) {
    return std::ranges::find(list, name) != list.end();
}

ModState& mod_of(lua_State* lua) {
    return *static_cast<ModState*>(lua_touserdata(lua, lua_upvalueindex(1)));
}

const WorldView& world_of(const ModState& m) {
    static const WorldView kNone{};
    return m.world != nullptr ? *m.world : kNone;
}

// oa4.log.<level>(...): the arguments as text, separated by spaces.
int lua_log(lua_State* lua) {
    ModState& m = mod_of(lua);
    const auto level = static_cast<log::Level>(lua_tointeger(lua, lua_upvalueindex(2)));
    std::string text;
    const int n = lua_gettop(lua);
    for (int i = 1; i <= n && text.size() < 4096; ++i) {
        if (i > 1) {
            text += ' ';
        }
        text += to_text(lua, i);
    }
    text = log::untrusted(text, 4096);  // one log line, no forged ones
    // In the mod's own module "mods.<id>"; oa4.log.error is the mod's message, not a script error (not counted).
    OA4_LOG_TO(level < log::Level::error ? level : log::Level::error, m.box->log_module(), "{}", text);
    return 0;
}

// oa4.text(key, ...)
int lua_text(lua_State* lua) {
    ModState& m = mod_of(lua);
    const std::string key = luaL_checkstring(lua, 1);
    std::vector<std::string> args;
    const int n = lua_gettop(lua);
    for (int i = 2; i <= n; ++i) {
        args.push_back(to_text(lua, i));
    }
    const std::string text = resolve_text(m, key, args);
    lua_pushlstring(lua, text.data(), text.size());
    return 1;
}

// A deprecated name: warns once per mod and session, then calls the replacement with all arguments.
int lua_deprecated(lua_State* lua) {
    ModState& m = mod_of(lua);
    const std::string old_name = lua_tostring(lua, lua_upvalueindex(3));
    if (m.warned.insert("deprecated:" + old_name).second) {
        ++m.deprecation_warnings;
        OA4_LOG_TO(log::Level::warn, m.box->log_module(),
                   "mod '{}' (declares API {}.{}) uses '{}', deprecated in API {}.{}: use '{}'", m.info.id, kApiMajor,
                   m.declared_revision, old_name, kApiMajor, lua_tointeger(lua, lua_upvalueindex(5)),
                   lua_tostring(lua, lua_upvalueindex(4)));
    }
    const int n = lua_gettop(lua);
    lua_pushvalue(lua, lua_upvalueindex(2));
    lua_insert(lua, 1);
    lua_call(lua, n, LUA_MULTRET);
    return lua_gettop(lua);
}

// Pushes the value at dotted `path` below the table at `index` (nil if a part is missing).
void push_path(lua_State* lua, int index, std::string_view path) {
    lua_pushvalue(lua, index);
    while (!path.empty()) {
        const auto dot = path.find('.');
        const std::string_view part = path.substr(0, dot);
        if (lua_type(lua, -1) != LUA_TTABLE) {
            lua_pop(lua, 1);
            lua_pushnil(lua);
            return;
        }
        lua_pushlstring(lua, part.data(), part.size());
        lua_rawget(lua, -2);
        lua_remove(lua, -2);
        path = dot == std::string_view::npos ? std::string_view{} : path.substr(dot + 1);
    }
}

void bind_deprecations(ModState& m, lua_State* lua, int api_index) {
    for (const Deprecation& d : m.api.deprecations) {
        // Only for mods written against an older revision, and only once this build has deprecated the name.
        if (d.revision > m.api.revision || m.declared_revision >= d.revision) {
            continue;
        }
        if (!d.name.starts_with("oa4.") || !d.replacement.starts_with("oa4.")) {
            throw std::logic_error(
                std::format("deprecation '{}' -> '{}': names must start with oa4.", d.name, d.replacement));
        }
        push_path(lua, api_index, d.replacement.substr(4));
        if (lua_type(lua, -1) != LUA_TFUNCTION) {
            throw std::logic_error(
                std::format("deprecation '{}': replacement '{}' is not bound", d.name, d.replacement));
        }
        const int fn = lua_gettop(lua);
        // Parent table of the old name (created if missing).
        std::string_view rest = d.name.substr(4);
        lua_pushvalue(lua, api_index);
        for (auto dot = rest.find('.'); dot != std::string_view::npos; dot = rest.find('.')) {
            const std::string_view part = rest.substr(0, dot);
            lua_pushlstring(lua, part.data(), part.size());
            if (lua_rawget(lua, -2) != LUA_TTABLE) {
                lua_pop(lua, 1);
                lua_newtable(lua);
                lua_pushlstring(lua, part.data(), part.size());
                lua_pushvalue(lua, -2);
                lua_rawset(lua, -4);
            }
            lua_remove(lua, -2);
            rest = rest.substr(dot + 1);
        }
        lua_pushlstring(lua, rest.data(), rest.size());
        lua_pushlightuserdata(lua, &m);
        lua_pushvalue(lua, fn);
        lua_pushlstring(lua, d.name.data(), d.name.size());
        lua_pushlstring(lua, d.replacement.data(), d.replacement.size());
        lua_pushinteger(lua, d.revision);
        lua_pushcclosure(lua, lua_deprecated, 5);
        lua_rawset(lua, -3);
        lua_pop(lua, 2);  // parent, replacement
    }
}

void walk(lua_State* lua, int index, const std::string& prefix, std::vector<std::string>& out, int depth) {
    std::vector<std::string> keys;
    lua_pushnil(lua);
    while (lua_next(lua, index) != 0) {
        lua_pop(lua, 1);
        if (lua_type(lua, -1) == LUA_TSTRING) {
            keys.emplace_back(lua_tostring(lua, -1));
        }
    }
    std::ranges::sort(keys);
    for (const std::string& key : keys) {
        const std::string name = prefix + "." + key;
        lua_pushlstring(lua, key.data(), key.size());
        const int type = lua_rawget(lua, index);
        if (name == "oa4.commands") {
            out.emplace_back("oa4.commands.<name>");
        } else if (type == LUA_TTABLE && name != "oa4.mod.settings" && name != "oa4.storage" && depth < 4) {
            walk(lua, lua_gettop(lua), name, out, depth + 1);
        } else {
            out.push_back(name);
        }
        lua_pop(lua, 1);
    }
}

sim::Category category_of(std::string_view name, std::string_view what) {
    if (name == "trains") {
        return sim::Category::trains;
    }
    if (name == "buses") {
        return sim::Category::buses;
    }
    if (name == "subsidiaries") {
        return sim::Category::subsidiaries;
    }
    throw std::invalid_argument(std::format("{}: category '{}' is not trains, buses or subsidiaries", what, name));
}

sol::table stop_list(sol::state_view view, const sim::transport::StopTable& tab) {
    sol::table out = view.create_table();
    int n = 0;
    for (std::size_t i = 0; i < tab.count(); ++i) {
        if (!tab.active(i)) {
            continue;
        }
        sol::table t = view.create_table();
        t["index"] = static_cast<std::int64_t>(i);
        t["x"] = tab.x(i);
        t["y"] = tab.y(i);
        t["level"] = static_cast<int>(tab.level(i));
        t["size"] = static_cast<int>(tab.size_class(i));
        t["growth"] = static_cast<int>(tab.stat(i, sim::transport::kStatGrowth));
        t["passengers"] = static_cast<int>(tab.stat(i, sim::transport::kStatPassengers));
        t["revenue"] = static_cast<int>(tab.stat(i, sim::transport::kStatRevenue));
        t["freight"] = static_cast<int>(tab.stat(i, sim::transport::kStatFreight));
        out[++n] = t;
    }
    return out;
}

// The read API (design 6.2); every function returns copies.
void bind_read_api(ModState& m, sol::state_view state, sol::table& api) {
    ModState* mp = &m;
    api.set_function("date", [mp](sol::this_state ts) {
        const sim::GameState& s = need_state(*mp, "oa4.date");
        sol::table t = sol::state_view(ts).create_table();
        t["year"] = s.year;
        t["month"] = s.month;
        t["day"] = s.day;
        t["hour"] = s.hour;
        t["weekday"] = s.weekday;
        t["season"] = s.season;
        t["day_type"] = static_cast<int>(s.day_type);
        return t;
    });
    api.set_function("cash", [mp]() -> std::int64_t { return need_state(*mp, "oa4.cash").cash; });
    api.set_function("loans", [mp](sol::this_state ts) {
        const sim::GameState& s = need_state(*mp, "oa4.loans");
        sol::state_view view(ts);
        sol::table out = view.create_table();
        int n = 0;
        for (std::size_t k = 0; k < s.loan_slots.size(); ++k) {
            const sim::Loan& l = s.loan_slots[k];
            if (l.empty()) {
                continue;
            }
            sol::table t = view.create_table();
            t["slot"] = static_cast<std::int64_t>(k);
            t["amount"] = l.amount;
            t["rate"] = l.rate;
            t["due_year"] = static_cast<int>(l.due >> 16U);
            t["due_month"] = static_cast<int>((l.due >> 8U) & 0xFFU);
            t["due_day"] = static_cast<int>(l.due & 0xFFU);
            out[++n] = t;
        }
        return out;
    });
    api.set_function("accounts", [mp](std::string_view period, std::string_view category, const sol::object& age,
                                      sol::this_state ts) {
        const sim::GameState& s = need_state(*mp, "oa4.accounts");
        int p = 0;
        if (period == "day") {
            p = 0;
        } else if (period == "month") {
            p = 1;
        } else if (period == "year") {
            p = 2;
        } else {
            throw std::invalid_argument(std::format("oa4.accounts: period '{}' is not day, month or year", period));
        }
        const auto c = static_cast<std::size_t>(category_of(category, "oa4.accounts"));
        const std::int64_t a =
            age.valid() && age.get_type() != sol::type::lua_nil ? checked_integer(age, 0, 11, "oa4.accounts: age") : 0;
        sol::table t = sol::state_view(ts).create_table();
        t["income"] = s.income[c][static_cast<std::size_t>(p)][static_cast<std::size_t>(a)];
        t["expense"] = s.expense[c][static_cast<std::size_t>(p)][static_cast<std::size_t>(a)];
        return t;
    });

    sol::table rules = state.create_table();
    rules.set_function("get", [mp](std::string_view key) -> std::int64_t {
        const sim::RuleSet* set = world_of(*mp).rules;
        if (set == nullptr) {
            throw std::runtime_error("oa4.rules.get: no rule set attached");
        }
        const std::optional<std::int64_t> v = set->get(key);
        if (!v) {
            throw std::invalid_argument(std::format("oa4.rules.get: unknown rule key '{}'", key));
        }
        return *v;
    });
    api["rules"] = rules;

    sol::table options = state.create_table();
    options.set_function("get", [mp](std::string_view id, sol::this_state ts) -> sol::object {
        const sim::OptionInfo* info = sim::find_option(id);
        if (info == nullptr) {
            throw std::invalid_argument(std::format("oa4.options.get: unknown rule option '{}'", id));
        }
        static const sim::RuleOptions kVanilla{};
        const sim::RuleOptions& o = world_of(*mp).options != nullptr ? *world_of(*mp).options : kVanilla;
        if (info->is_switch()) {
            return sol::make_object(ts, sim::option_flag(o, *info));
        }
        return sol::make_object(ts, static_cast<std::int64_t>(sim::option_number(o, *info)));
    });
    api["options"] = options;

    api.set_function("stations", [mp](sol::this_state ts) {
        const sim::transport::Network* net = world_of(*mp).net;
        return net == nullptr ? sol::state_view(ts).create_table() : stop_list(sol::state_view(ts), net->stations);
    });
    api.set_function("bus_stops", [mp](sol::this_state ts) {
        const sim::transport::Network* net = world_of(*mp).net;
        return net == nullptr ? sol::state_view(ts).create_table() : stop_list(sol::state_view(ts), net->bus_stops);
    });
    api.set_function("vehicles", [mp](sol::this_state ts) {
        sol::state_view view(ts);
        sol::table out = view.create_table();
        const sim::transport::Network* net = world_of(*mp).net;
        if (net == nullptr) {
            return out;
        }
        int n = 0;
        for (std::size_t k = 0; k < net->vehicles.size(); ++k) {
            const sim::transport::Vehicle& v = net->vehicles[k];
            if (v.model == 0) {
                continue;
            }
            sol::table t = view.create_table();
            t["slot"] = static_cast<std::int64_t>(k);
            t["model"] = static_cast<int>(v.model);
            t["cars"] = static_cast<int>(v.n());
            t["on_map"] = v.on_map();
            t["x"] = static_cast<int>(v.cars[0].x);
            t["y"] = static_cast<int>(v.cars[0].y);
            t["load"] = static_cast<int>(v.load);
            t["station"] = static_cast<int>(v.station);
            out[++n] = t;
        }
        return out;
    });
    api.set_function("cell", [mp](const sol::object& xo, const sol::object& yo, sol::this_state ts) {
        const sim::transport::Network* net = world_of(*mp).net;
        if (net == nullptr) {
            throw std::runtime_error("oa4.cell: no map attached");
        }
        const auto x = static_cast<int>(checked_integer(xo, 0, sim::transport::kMapSize - 1, "oa4.cell: x"));
        const auto y = static_cast<int>(checked_integer(yo, 0, sim::transport::kMapSize - 1, "oa4.cell: y"));
        sol::table t = sol::state_view(ts).create_table();
        t["ground_level"] = net->map.ground_level(x, y);
        t["height"] = static_cast<int>(net->map.height_raw(x, y));
        t["landclass"] = net->map.landclass(x, y);
        t["track"] = static_cast<int>(net->map.track_entry(x, y));
        return t;
    });
    api.set_function("stocks", [mp](sol::this_state ts) {
        const sim::GameState& s = need_state(*mp, "oa4.stocks");
        sol::state_view view(ts);
        sol::table out = view.create_table();
        for (std::size_t i = 0; i < s.share_price.size(); ++i) {
            sol::table t = view.create_table();
            t["company"] = static_cast<std::int64_t>(i);
            t["price"] = s.share_price[i];
            t["last_price"] = s.share_price2[i];
            t["held"] = s.shares_held[i];
            out[i + 1] = t;
        }
        return out;
    });
    api.set_function("subsidiaries", [mp](sol::this_state ts) {
        sol::state_view view(ts);
        sol::table out = view.create_table();
        const sim::city::City* city = world_of(*mp).city;
        if (city == nullptr) {
            return out;
        }
        const sim::city::Subsidiaries& subs = city->state.subs;
        int n = 0;
        for (unsigned c = 0; c < subs.count.size(); ++c) {
            const unsigned first = subs.first(c);
            for (unsigned k = first; k < first + subs.count[c] && k < subs.x.size(); ++k) {
                sol::table t = view.create_table();
                t["category"] = c;
                t["index"] = k;
                t["x"] = static_cast<int>(subs.x[k]);
                t["y"] = static_cast<int>(subs.y[k]);
                t["counter"] = static_cast<int>(subs.counter[k]);
                t["last"] = static_cast<int>(subs.last[k]);
                out[++n] = t;
            }
        }
        return out;
    });
    sol::table economy = state.create_table();
    economy.set_function("status", [mp](sol::this_state ts) {
        const sim::GameState& s = need_state(*mp, "oa4.economy.status");
        sol::table t = sol::state_view(ts).create_table();
        t["index"] = static_cast<int>(s.economy_index);
        t["phase"] = static_cast<int>(s.economy_phase);
        t["bank_rate"] = s.bank_rate;
        t["bank_closed"] = s.flag_bank_closed;
        t["surcharge"] = s.flag_loan_surcharge;
        return t;
    });
    api["economy"] = economy;
}

void bind_common(ModState& m, lua_State* lua, sol::table& api) {
    sol::state_view state(lua);
    ModState* mp = &m;
    api["API_MAJOR"] = kApiMajor;
    api["API_REVISION"] = m.api.revision;
    api.set_function("on",
                     [mp](std::string_view name, const sol::function& fn) { register_hook(*mp, name, fn, false); });

    sol::table mod = state.create_table();
    mod["id"] = m.info.id;
    mod["version"] = m.info.version;
    sol::table settings = state.create_table();
    for (const auto& [id, value] : m.info.settings) {
        std::visit([&settings, &id](const auto& v) { settings[id] = v; }, value);
    }
    mod["settings"] = settings;
    api["mod"] = mod;

    api.push();
    lua_pushliteral(lua, "text");
    lua_pushlightuserdata(lua, mp);
    lua_pushcclosure(lua, lua_text, 1);
    lua_rawset(lua, -3);
    lua_pushliteral(lua, "log");
    lua_newtable(lua);
    constexpr std::pair<const char*, log::Level> kLevels[] = {{"trace", log::Level::trace},
                                                              {"debug", log::Level::debug},
                                                              {"info", log::Level::info},
                                                              {"warn", log::Level::warn},
                                                              {"error", log::Level::error}};
    for (const auto& [name, level] : kLevels) {
        lua_pushstring(lua, name);
        lua_pushlightuserdata(lua, mp);
        lua_pushinteger(lua, static_cast<lua_Integer>(level));
        lua_pushcclosure(lua, lua_log, 2);
        lua_rawset(lua, -3);
    }
    lua_rawset(lua, -3);
    lua_pop(lua, 1);

    bind_read_api(m, state, api);
}

}  // namespace

std::string check_api(const ModInfo& info, const ApiConfig& api) {
    if (!info.api) {
        return {};
    }
    if (info.api->major != kApiMajor || info.api->revision > api.revision) {
        return std::format("mod '{}' needs Lua API {}.{}, this OpenA4 provides {}.{}", info.id, info.api->major,
                           info.api->revision, kApiMajor, api.revision);
    }
    return {};
}

CallResult bind_mod(ModState& m, Limits limits, const std::function<void(sol::table& api)>& extra) {
    if (std::string why = check_api(m.info, m.api); !why.empty()) {
        OA4_LOG_ERROR("mods", "{}; the mod is not loaded", why);
        return {.outcome = Outcome::error, .message = why};
    }
    m.declared_revision = m.info.api ? m.info.api->revision : m.api.revision;
    try {
        m.box = std::make_unique<Sandbox>(SandboxConfig{.mod_id = m.info.id,
                                                        .version = m.info.version,
                                                        .context = m.context,
                                                        .limits = limits,
                                                        .source = m.info.source,
                                                        .print = {}});
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("mods", "mod '{}': {}", m.info.id, e.what());
        return {.outcome = Outcome::error, .message = e.what()};
    }
    ModState* mp = &m;
    return m.box->protect("<api>", [mp, &extra](lua_State* lua) {
        lua_newtable(lua);
        mp->handlers_ref = luaL_ref(lua, LUA_REGISTRYINDEX);
        lua_newtable(lua);
        mp->filters_ref = luaL_ref(lua, LUA_REGISTRYINDEX);
        sol::state_view state(lua);
        sol::table api = state.create_named_table("oa4");
        bind_common(*mp, lua, api);
        if (extra) {
            extra(api);
        }
        api.push();
        const int index = lua_gettop(lua);
        bind_deprecations(*mp, lua, index);
        lua_pushvalue(lua, index);
        mp->api_ref = luaL_ref(lua, LUA_REGISTRYINDEX);
        lua_settop(lua, index - 1);
    });
}

CallResult run_main(ModState& m, std::string_view main) {
    const std::optional<std::string> text = m.info.source ? m.info.source(main) : std::nullopt;
    if (!text) {
        const std::string message = std::format("mod '{}': main script '{}' not found", m.info.id, main);
        OA4_LOG_ERROR("mods", "{}", message);
        return {.outcome = Outcome::error, .message = message};
    }
    m.registering = true;
    CallResult result = m.box->run(main, *text);
    m.registering = false;
    if (!result.ok()) {
        OA4_LOG_ERROR("mods", "mod '{}': main script '{}' failed: {}; the mod is not loaded", m.info.id, main,
                      result.message);
    }
    return result;
}

void register_hook(ModState& m, std::string_view name, const sol::function& fn, bool filter) {
    const std::string_view api = filter ? "oa4.filter" : "oa4.on";
    if (!m.registering) {
        throw std::runtime_error(
            std::format("{}('{}'): hooks can only be registered while the main script runs", api, name));
    }
    if (!fn.valid() || fn.get_type() != sol::type::function) {
        throw std::invalid_argument(std::format("{}('{}'): the second argument must be a function", api, name));
    }
    const sim::HookInfo* info = sim::find_hook(name);
    if (m.context == Context::ui) {
        if (!listed(kUiHooks, name)) {
            throw std::invalid_argument(std::format(
                "{}: '{}' is not a ui hook (ui.screen_opened, ui.window_opened, ui.message_shown)", api, name));
        }
        m.named.emplace(name);
    } else if (filter) {
        if (info == nullptr || info->kind != sim::HookKind::filter) {
            throw std::invalid_argument(std::format("{}: '{}' is not a filter hook", api, name));
        }
        m.mask |= bit(info->id);
    } else if (listed(kLifecycleHooks, name)) {
        m.named.emplace(name);
    } else if (info != nullptr) {
        if (info->kind != sim::HookKind::event || info->id == sim::HookId::mod_event) {
            throw std::invalid_argument(
                std::format("{}: '{}' is not an event hook (filters use oa4.filter)", api, name));
        }
        m.mask |= bit(info->id);
    } else {
        // Any other name is a mod event "<mod_id>.<name>" (this mod's or another's).
        const auto dot = name.find('.');
        if (dot == std::string_view::npos || dot == 0 || dot + 1 == name.size() || name.size() > kMaxEventName ||
            name.starts_with("ui.") || name.starts_with("game.")) {
            throw std::invalid_argument(
                std::format("{}: unknown hook '{}' (mod events are named '<mod_id>.<name>')", api, name));
        }
        m.named.emplace(name);
        m.mask |= bit(sim::HookId::mod_event);
    }
    lua_State* lua = fn.lua_state();
    const int ref = filter ? m.filters_ref : m.handlers_ref;
    if (!push_list(lua, ref, name)) {
        lua_rawgeti(lua, LUA_REGISTRYINDEX, ref);
        lua_pushlstring(lua, name.data(), name.size());
        lua_newtable(lua);
        lua_rawset(lua, -3);
        lua_pop(lua, 1);
        (void)push_list(lua, ref, name);
    }
    const lua_Integer n = luaL_len(lua, -1);
    fn.push(lua);
    lua_rawseti(lua, -2, n + 1);
    lua_pop(lua, 1);
}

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

bool has_named(const ModState& m, std::string_view name) {
    return m.named.contains(name);
}

const sim::GameState& need_state(const ModState& m, std::string_view what) {
    if (m.state == nullptr) {
        throw std::runtime_error(std::format("{}: no game state here (outside a hook call, or no snapshot yet)", what));
    }
    return *m.state;
}

std::string resolve_text(ModState& m, std::string_view key, const std::vector<std::string>& args) {
    // The key comes from the script: any bytes, any length. Long keys cannot name a text anyway.
    const std::string_view shown = key.substr(0, kMaxTextKeyShown);
    std::optional<std::string> text = m.info.text && key.size() <= kMaxTextKeyShown ? m.info.text(key) : std::nullopt;
    if (!text) {
        // One WARN per key, for a bounded number of keys (a loop over generated keys must not grow the set forever).
        if (m.warned.size() < kMaxWarned && m.warned.insert("text:" + std::string(shown)).second) {
            OA4_LOG_TO(log::Level::warn, m.box->log_module(),
                       "mod '{}': no text '{}' in its texts/<lang>.json (\"mod\" member)", m.info.id,
                       log::untrusted(shown));
        }
        return std::format("[{}]", shown);
    }
    return format_text(*text, args);
}

std::vector<std::string> bound_names(ModState& m) {
    std::vector<std::string> out;
    if (m.box == nullptr) {
        return out;
    }
    (void)m.box->protect("<bound-api>", [&m, &out](lua_State* lua) {
        lua_rawgeti(lua, LUA_REGISTRYINDEX, m.api_ref);
        walk(lua, lua_gettop(lua), "oa4", out, 0);
        lua_pop(lua, 1);
    });
    std::ranges::sort(out);
    return out;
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

std::string to_text(lua_State* lua, int index, std::size_t max) {
    std::size_t length = 0;
    const char* text = luaL_tolstring(lua, index, &length);
    std::string out(text, std::min(length, max));
    lua_pop(lua, 1);
    return out;
}

}  // namespace oa4::scripting::detail
