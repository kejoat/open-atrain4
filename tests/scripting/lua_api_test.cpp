// Lua API v1, sim context (M8.9): registry and bindings agree, every hook of the catalogue reaches Lua with its named
// arguments, read API, effects, storage, per-mod random generator, lifecycle with migrate, deprecations with a fake
// newer API revision, construction.price at a real tool, and the generated reference.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "lua_api_test_util.hpp"
#include "oa4/scripting/api.hpp"
#include "oa4/scripting/lua_hooks.hpp"
#include "oa4/scripting/mods_ui.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/transport/construction.hpp"

using namespace oa4;
using scripting::LuaModHooks;
using scripting::test::mod;
using sim::HookId;

namespace {

std::vector<std::string> registry_names(std::uint8_t context) {
    std::vector<std::string> out;
    for (const scripting::ApiEntry& e : scripting::api_registry()) {
        if (e.kind != scripting::ApiKind::hook && (e.contexts & context) != 0) {
            out.emplace_back(e.name);
        }
    }
    std::ranges::sort(out);
    return out;
}

std::unique_ptr<LuaModHooks> load(const std::string& id, const std::string& script, scripting::test::Files texts = {}) {
    auto hooks = std::make_unique<LuaModHooks>();
    const scripting::CallResult r = hooks->add_mod(mod(id, script, std::move(texts)));
    INFO(r.message);
    REQUIRE(r.ok());
    return hooks;
}

// The hooks with values 11, 12, 13, 14 as their arguments: an event handler that checks them and books 1, a filter
// that checks them and returns the next value (not v for the boolean economy.bank.open).
std::string all_hooks_script() {
    std::string lua;
    for (const sim::HookInfo& h : sim::hook_catalogue()) {
        if (h.id == HookId::mod_event) {
            continue;
        }
        std::string checks;
        for (std::size_t k = 0; k < h.args.size(); ++k) {
            if (!h.args[k].empty()) {
                checks += std::format("assert({}.{} == {}) ", h.kind == sim::HookKind::filter ? "ctx" : "ev", h.args[k],
                                      11 + k);
            }
        }
        if (h.kind == sim::HookKind::filter) {
            lua += std::format("oa4.filter(\"{}\", function(v, ctx) {}return {} end)\n", h.name, checks,
                               h.id == HookId::economy_bank_open ? "not v" : "v + 1");
        } else {
            lua += std::format(
                "oa4.on(\"{}\", function(ev) assert(ev.hook == \"{}\") {}oa4.economy.book(\"trains\", "
                "\"income\", 1) end)\n",
                h.name, h.name, checks);
        }
    }
    return lua;
}

}  // namespace

TEST_CASE("Lua API: the bound oa4 tables match the registry in both contexts", "[scripting][api]") {
    LuaModHooks sim;
    REQUIRE(sim.add_mod(mod("a.sim", "")).ok());
    CHECK(sim.bound_api("a.sim") == registry_names(scripting::kInSim));

    scripting::ModsUi ui({});
    REQUIRE(ui.add_mod(mod("a.ui", "", {}, "scripts/ui.lua")).ok());
    CHECK(ui.bound_api("a.ui") == registry_names(scripting::kInUi));
}

TEST_CASE("Lua API: every sim hook reaches Lua with its named arguments", "[scripting][api][hooks]") {
    auto hooks = load("all.hooks", all_hooks_script());
    hooks->set_verify_filters(true);
    sim::RuleOptions rules;
    rules.hooks = hooks.get();
    sim::GameState state;
    state.cash = 1000;
    std::int64_t expected_cash = state.cash;
    for (const sim::HookInfo& h : sim::hook_catalogue()) {
        if (h.id == HookId::mod_event) {
            continue;
        }
        INFO(h.name);
        REQUIRE(hooks->subscribed(h.id));
        if (h.kind == sim::HookKind::filter) {
            const bool boolean = h.id == HookId::economy_bank_open;
            const auto vanilla = static_cast<std::int32_t>(boolean ? 1 : h.min);
            CHECK(sim::hooks::filter(rules, h.id, vanilla, {11, 12, 13, 14}, state) == (boolean ? 0 : vanilla + 1));
        } else {
            hooks->queue({.id = h.id, .args = {11, 12, 13, 14}});
            CHECK(sim::hooks::flush(*hooks, state, rules) == 1);
            ++expected_cash;
            CHECK(state.cash == expected_cash);
        }
    }
    CHECK(hooks->sandbox("all.hooks")->error_count() == 0);
}

TEST_CASE("Lua API: read functions in the sim context", "[scripting][api]") {
    sim::test::BuildWorld w;
    namespace tr = sim::transport;
    w.net.stations.set_byte(0, tr::kStopX, 10);
    w.net.stations.set_byte(0, tr::kStopY, 12);
    w.net.stations.set_byte(0, tr::kStopLevel, 3);
    w.net.stations.set_stat(0, tr::kStatGrowth, 7);
    w.net.bus_stops.set_byte(2, tr::kStopX, 20);
    w.net.vehicles[31].model = 44;
    w.net.vehicles[31].cars[0].x = 50;
    w.state.loan_slots[1] = {.amount = 5000, .due = sim::pack_date(2, 4, 1), .rate = 7};
    w.state.income[1][1][0] = 77;
    w.state.expense[0][2][1] = 88;
    w.state.share_price[0] = 321;
    w.state.shares_held[0] = 9;
    w.state.economy_index = 123;
    REQUIRE(w.c.state.subs.alloc(2, 5, 6) >= 0);
    const sim::RuleSet set = sim::RuleSet::vanilla(&w.net.tables, &w.c.tables);
    const sim::RuleDef& rule = sim::RuleSet::catalogue().front();
    const sim::OptionInfo* option = nullptr;
    for (const sim::OptionInfo& o : sim::option_catalogue()) {
        if (o.is_switch() && option == nullptr) {
            option = &o;
        }
    }
    REQUIRE(option != nullptr);
    sim::RuleOptions options;
    option->flag(options) = true;

    const std::string script = std::format(R"lua(
oa4.on("game.init", function()
  local d = oa4.date()
  assert(d.year == 1 and d.month == 4 and d.day == 1 and d.hour == 10 and d.weekday == 1 and d.season == 0)
  assert(d.day_type == 0)
  assert(oa4.cash() == 10000000)
  local l = oa4.loans()
  assert(#l == 1 and l[1].slot == 1 and l[1].amount == 5000 and l[1].rate == 7)
  assert(l[1].due_year == 2 and l[1].due_month == 4 and l[1].due_day == 1)
  assert(oa4.accounts("month", "buses").income == 77)
  assert(oa4.accounts("year", "trains", 1).expense == 88)
  assert(not pcall(oa4.accounts, "week", "trains"))
  assert(oa4.rules.get("{0}") == {1})
  assert(not pcall(oa4.rules.get, "no.such.key"))
  assert(oa4.options.get("{2}") == true)
  assert(not pcall(oa4.options.get, "fix.nothing"))
  local st = oa4.stations()
  assert(#st == 1 and st[1].index == 0 and st[1].x == 10 and st[1].y == 12 and st[1].level == 3 and st[1].growth == 7)
  local bs = oa4.bus_stops()
  assert(#bs == 1 and bs[1].index == 2 and bs[1].x == 20)
  local v = oa4.vehicles()
  assert(#v == 1 and v[1].slot == 31 and v[1].model == 44 and v[1].x == 50 and v[1].on_map == false)
  local c = oa4.cell(40, 40)
  assert(c.ground_level == 3)
  assert(not pcall(oa4.cell, 128, 0))
  local k = oa4.stocks()
  assert(#k == 36 and k[1].company == 0 and k[1].price == 321 and k[1].held == 9)
  local e = oa4.economy.status()
  assert(e.index == 123 and e.bank_closed == false)
  local s = oa4.subsidiaries()
  assert(#s == 1 and s[1].category == 2 and s[1].x == 5 and s[1].y == 6)
  oa4.storage.ok = true
end)
)lua",
                                           rule.key, set.get(rule.key).value_or(-1), option->id);
    auto hooks = load("read.api", script);
    hooks->attach({.net = &w.net, .city = &w.c, .options = &options, .rules = &set});
    hooks->game_init(w.state, 1);
    CHECK(hooks->storage("read.api") == R"({"s:ok":true})");
    CHECK(hooks->sandbox("read.api")->error_count() == 0);

    // Without models: lists are empty, cell() and rules.get() are errors; outside a call there is no state.
    auto bare = load("read.bare", R"lua(
assert(not pcall(oa4.cash))
oa4.on("game.init", function()
  assert(#oa4.stations() == 0 and #oa4.bus_stops() == 0 and #oa4.vehicles() == 0 and #oa4.subsidiaries() == 0)
  assert(not pcall(oa4.cell, 1, 1))
  assert(not pcall(oa4.rules.get, "x"))
  oa4.storage.ok = true
end)
)lua");
    bare->game_init(w.state, 1);
    CHECK(bare->storage("read.bare") == R"({"s:ok":true})");
}

TEST_CASE("Lua API: mod info, texts, logging and the API version", "[scripting][api]") {
    scripting::ModInfo info = mod("info.mod", R"lua(
assert(oa4.mod.id == "info.mod" and oa4.mod.version == "1.0.0")
assert(oa4.mod.settings.amount == 5 and oa4.mod.settings.on == true and oa4.mod.settings.mode == "fast")
assert(oa4.API_MAJOR == 1 and oa4.API_REVISION == 0)
assert(oa4.text("hello", 5, "X", true) == "HELLO 5 X true 100%")
assert(oa4.text("missing") == "[missing]")
oa4.log.trace("t") oa4.log.debug("d") oa4.log.info("i", 1, nil, {}) oa4.log.warn("w") oa4.log.error("e")
)lua",
                                  {{"hello", "HELLO %1 %2 %3 100%%"}});
    info.settings = {{"amount", std::int64_t{5}}, {"on", true}, {"mode", std::string("fast")}};
    LuaModHooks hooks;
    const scripting::CallResult r = hooks.add_mod(std::move(info));
    INFO(r.message);
    CHECK(r.ok());

    // make_mod_info: defaults from the manifest, overrides checked against type and range.
    mods::ModManifest manifest;
    manifest.id = "m";
    manifest.settings.push_back(
        {.id = "amount", .type = mods::Setting::Type::integer, .default_int = 5, .min = 0, .max = 10});
    manifest.settings.push_back({.id = "on", .type = mods::Setting::Type::boolean, .default_bool = true});
    const auto made = scripting::make_mod_info(manifest, {}, {}, {{"amount", std::int64_t{11}}, {"on", false}});
    REQUIRE(made.settings.size() == 2);
    CHECK(std::get<std::int64_t>(made.settings[0].second) == 5);  // 11 is outside 0..10
    CHECK(std::get<bool>(made.settings[1].second) == false);
    CHECK(scripting::format_text("%1-%2-%9-%%-%x", {"a", "b"}) == "a-b--%-%x");
}

TEST_CASE("Lua API: effects - messages, growth budget, news; refused without their model", "[scripting][api]") {
    sim::test::BuildWorld w;
    w.net.stations.set_byte(0, sim::transport::kStopX, 10);
    w.net.stations.set_stat(0, sim::transport::kStatGrowth, 7);
    unsigned disabled = 0;
    for (unsigned n = 1; n <= 149 && disabled == 0; ++n) {
        disabled = sim::city::news_disabled(n) ? n : 0;
    }
    auto hooks = load("fx",
                      std::format(R"lua(
oa4.on("time.day", function()
  oa4.messages.show("hello", 5, 6)
  oa4.city.add_growth_budget(0, 100)
  oa4.news.fire({})
  assert(not pcall(oa4.messages.show, "", 1))
  assert(not pcall(oa4.city.add_growth_budget, 100, 1))
  assert(not pcall(oa4.news.fire, 150))
end)
)lua",
                                  disabled == 0 ? 1 : disabled),
                      {{"hello", "HELLO %1 %2"}});
    sim::RuleOptions rules;
    hooks->queue({.id = HookId::time_day});
    (void)sim::hooks::flush(*hooks, w.state, rules, {.net = &w.net, .city = &w.c});
    CHECK(w.net.stations.stat(0, sim::transport::kStatGrowth) == 107);
    const std::vector<scripting::UiMessage> shown = hooks->take_ui_messages();
    REQUIRE(shown.size() == 1);
    CHECK(shown[0].text == "HELLO 5 6");
    CHECK(hooks->refused_transactions() == 0);

    // No network and no city: the whole transaction is refused, the message too.
    hooks->queue({.id = HookId::time_day});
    (void)sim::hooks::flush(*hooks, w.state, rules);
    CHECK(hooks->refused_transactions() == 1);
    CHECK(hooks->take_ui_messages().empty());
    CHECK(w.net.stations.stat(0, sim::transport::kStatGrowth) == 107);
}

TEST_CASE("Lua API: storage is canonical, checked and survives save and load", "[scripting][api][storage]") {
    auto hooks = load("st", R"lua(
oa4.on("game.init", function()
  oa4.storage = {b = 1, a = 2, [2] = true, [1] = "\0\255\"x", [-5] = {deep = {n = -3}}}
end)
)lua");
    sim::GameState state;
    hooks->game_init(state, 1);
    const std::string text = hooks->storage("st");
    const std::string escaped = std::string(1, '\\') + "u0000" + std::string(1, '\\') + "u00ff";
    const std::string expected =
        std::string(R"({"i:-5":{"s:deep":{"s:n":-3}},"i:1":")") + escaped + R"(\"x","i:2":true,"s:a":2,"s:b":1})";
    CHECK(text == expected);
    const std::vector<scripting::ModRecord> saved = hooks->game_save(state);
    REQUIRE(saved.size() == 1);
    CHECK(saved[0].storage == text);
    auto again = load("st", "");
    again->game_load(state, saved, 1);
    CHECK(again->storage("st") == text);

    // Values that may not be stored: the save keeps the last good storage.
    for (const char* bad : {"1.5", "function() end", "setmetatable({}, {})", "{[{}] = 1}", "{[1.5] = 1}"}) {
        INFO(bad);
        auto h = load("bad", std::format(R"lua(oa4.on("game.init", function() oa4.storage.x = {} end))lua", bad));
        h->game_init(state, 1);
        CHECK(h->storage("bad").empty());
        CHECK(h->game_save(state)[0].storage == "{}");
    }
    auto deep = load("deep", R"lua(oa4.on("game.init", function()
  local t = oa4.storage
  for i = 1, 20 do t.next = {} t = t.next end
end))lua");
    deep->game_init(state, 1);
    CHECK(deep->storage("deep").empty());
    // A broken record loads as empty storage.
    auto broken = load("st", "");
    broken->game_load(state, std::vector<scripting::ModRecord>{{.mod = "st", .version = "1.0.0", .storage = "nope"}},
                      1);
    CHECK(broken->storage("st") == "{}");
}

TEST_CASE("Lua API: lifecycle - init, save, load (no storage changes), migrate, new mods", "[scripting][api]") {
    constexpr std::string_view kScript = R"lua(
oa4.on("game.init", function(ctx)
  oa4.storage.v = ctx.version
  oa4.storage.roll = oa4.random(1, 1000000)
end)
oa4.on("game.save", function() oa4.storage.saves = (oa4.storage.saves or 0) + 1 end)
oa4.on("game.load", function() cache = oa4.storage.saves; oa4.storage.tamper = true end)
oa4.on("game.migrate", function(ctx, from, s) s.from = from; s.now = ctx.version; return s end)
oa4.on("time.day", function() oa4.storage.draw = oa4.random(6) end)
)lua";
    const auto make = [&](std::string version) {
        auto hooks = std::make_unique<LuaModHooks>();
        scripting::ModInfo info = mod("life", std::string(kScript));
        info.version = std::move(version);
        REQUIRE(hooks->add_mod(std::move(info)).ok());
        return hooks;
    };
    sim::GameState state;
    sim::RuleOptions rules;
    auto first = make("2.0.0");
    first->game_init(state, 42);
    const std::string init = first->storage("life");
    CHECK(init.find(R"("s:v":"2.0.0")") != std::string::npos);
    const std::vector<scripting::ModRecord> saved = first->game_save(state);
    REQUIRE(saved.size() == 1);
    CHECK(saved[0].storage.find(R"("s:saves":1)") != std::string::npos);

    // Same version: storage restored, game.load's change undone; the generator goes on from the saved state.
    auto second = make("2.0.0");
    second->game_load(state, saved, 999);
    CHECK(second->storage("life") == saved[0].storage);
    first->queue({.id = HookId::time_day});
    second->queue({.id = HookId::time_day});
    (void)sim::hooks::flush(*first, state, rules);
    (void)sim::hooks::flush(*second, state, rules);
    CHECK(first->storage("life") == second->storage("life"));

    // Another version: game.migrate converts the stored data.
    auto third = make("3.0.0");
    third->game_load(state, saved, 42);
    const std::string migrated = third->storage("life");
    CHECK(migrated.find(R"("s:from":"2.0.0")") != std::string::npos);
    CHECK(migrated.find(R"("s:now":"3.0.0")") != std::string::npos);

    // No record: the mod is new to the save and gets game.init with the same seed -> the same roll.
    auto fresh = make("2.0.0");
    fresh->game_load(state, {}, 42);
    CHECK(fresh->storage("life") == init);
    auto other_seed = make("2.0.0");
    other_seed->game_init(state, 43);
    CHECK(other_seed->storage("life") != init);
}

TEST_CASE("Lua API: per-mod random generator", "[scripting][api]") {
    scripting::ModRng a(scripting::ModRng::seed_for(7, "a"));
    scripting::ModRng a2(scripting::ModRng::seed_for(7, "a"));
    scripting::ModRng b(scripting::ModRng::seed_for(7, "b"));
    bool differs = false;
    for (int i = 0; i < 100; ++i) {
        const std::int64_t x = a.range(-3, 3);
        CHECK(x == a2.range(-3, 3));
        CHECK((x >= -3 && x <= 3));
        differs = differs || x != b.range(-3, 3);
    }
    CHECK(differs);
    CHECK(a.range(5, 5) == 5);
    (void)a.range(INT64_MIN, INT64_MAX);

    auto hooks = load("rng", R"lua(
assert(not pcall(oa4.random, 6))  -- main script: no draws
oa4.filter("economy.bank.rate", function(v) return v + oa4.random(1) end)
oa4.on("time.day", function()
  assert(not pcall(oa4.random, 0))
  assert(not pcall(oa4.random, 5, 4))
  local x = oa4.random(1, 6)
  assert(x >= 1 and x <= 6)
end)
)lua");
    sim::RuleOptions rules;
    rules.hooks = hooks.get();
    sim::GameState state;
    CHECK(sim::hooks::filter(rules, HookId::economy_bank_rate, 7, {100, 0}, state) == 7);  // draw refused
    CHECK(hooks->sandbox("rng")->error_count() == 1);
    hooks->queue({.id = HookId::time_day});
    (void)sim::hooks::flush(*hooks, state, rules);
    CHECK(hooks->sandbox("rng")->error_count() == 1);
}

TEST_CASE("Lua API: a filter that writes storage is refused when filters are verified", "[scripting][api]") {
    auto hooks = load("pure", R"lua(
oa4.on("game.init", function() oa4.storage.n = 0 end)
oa4.filter("economy.bank.rate", function(v) oa4.storage.n = oa4.storage.n + 1; return v + 1 end)
)lua");
    sim::GameState state;
    hooks->game_init(state, 1);
    hooks->set_verify_filters(true);
    sim::RuleOptions rules;
    rules.hooks = hooks.get();
    CHECK(sim::hooks::filter(rules, HookId::economy_bank_rate, 7, {100, 0}, state) == 7);
    CHECK(hooks->storage("pure") == R"({"s:n":0})");
}

TEST_CASE("Lua API: API revisions and the deprecation path (fake newer revision)", "[scripting][api]") {
    constexpr scripting::Deprecation kFake[] = {
        {.name = "oa4.money", .replacement = "oa4.cash", .revision = 2},
        {.name = "oa4.old.status", .replacement = "oa4.economy.status", .revision = 3}};
    const scripting::ApiConfig fake{.revision = 3, .deprecations = kFake};
    const auto declared = [](std::uint32_t revision, std::string script) {
        scripting::ModInfo info = mod("dep", std::move(script));
        info.api = mods::ApiVersion{.major = 1, .revision = revision};
        return info;
    };
    sim::GameState state;
    state.cash = 4321;

    // A mod written for 1.0 keeps the old names; each warns once per session.
    LuaModHooks old_mod({}, fake);
    REQUIRE(old_mod
                .add_mod(declared(0, R"lua(
assert(oa4.API_REVISION == 3)
oa4.on("game.init", function()
  assert(oa4.money() == 4321 and oa4.money() == oa4.cash())
  assert(oa4.old.status().index == oa4.economy.status().index)
  oa4.storage.ok = true
end)
)lua"))
                .ok());
    old_mod.game_init(state, 1);
    CHECK(old_mod.storage("dep") == R"({"s:ok":true})");
    CHECK(old_mod.deprecation_warnings("dep") == 2);

    // A mod written for 1.2 has oa4.money no more (deprecated in 1.2), but still oa4.old.status (deprecated in 1.3).
    LuaModHooks newer({}, fake);
    REQUIRE(newer.add_mod(declared(2, "assert(oa4.money == nil and oa4.old.status ~= nil)")).ok());
    LuaModHooks newest({}, fake);
    REQUIRE(newest.add_mod(declared(3, "assert(oa4.money == nil and oa4.old == nil)")).ok());

    // Newer than the game, or another major version: not loaded.
    LuaModHooks game({}, fake);
    CHECK_FALSE(game.add_mod(declared(4, "")).ok());
    scripting::ModInfo major2 = mod("m2", "");
    major2.api = mods::ApiVersion{.major = 2, .revision = 0};
    CHECK_FALSE(game.add_mod(std::move(major2)).ok());
    // This build (revision 0, no deprecations): no old names.
    LuaModHooks real;
    REQUIRE(real.add_mod(declared(0, "assert(oa4.money == nil)")).ok());
}

TEST_CASE("construction.price: a Lua filter changes the price of a real tool", "[scripting][api][hooks]") {
    sim::test::BuildWorld w;
    auto hooks = load("price", R"lua(
oa4.filter("construction.price", function(price, ctx)
  assert(ctx.tool == 0 and ctx.cells == 5 and ctx.level == 3 and ctx.remove == 0)
  return price * 2
end)
)lua");
    w.net.rules.hooks = hooks.get();
    const sim::transport::DragResult r = sim::transport::track_drag(w.net, w.state,
                                                                    {.tool = sim::transport::TrackTool::rail,
                                                                     .remove = false,
                                                                     .x = 40,
                                                                     .ys = 34,
                                                                     .view_level = 3,
                                                                     .tunnel_level = 0,
                                                                     .dir = 5,
                                                                     .steps = 4},
                                                                    false, true);
    REQUIRE(r.ok());
    CHECK(r.price.shown() == 2 * 1'010);
    CHECK(r.booked == 2 * 1'010);
    CHECK(w.state.cash == 10'000'000 - 2 * 1'010);
    CHECK(hooks->sandbox("price")->error_count() == 0);
}

TEST_CASE("Lua API reference: every function, value and hook has an entry", "[scripting][api]") {
    const std::string md = scripting::api_markdown();
    for (const scripting::ApiEntry& e : scripting::api_registry()) {
        INFO(e.name);
        CHECK(md.find(std::format("`{}`", e.name)) != std::string::npos);
        CHECK_FALSE(e.summary.empty());
    }
    for (const sim::HookInfo& h : sim::hook_catalogue()) {
        if (h.id != HookId::mod_event) {
            INFO(h.name);
            CHECK(md.find(std::format("| `{}` |", h.name)) != std::string::npos);
        }
    }
    for (const std::string_view name : sim::cmd::mod_command_names()) {
        CHECK(md.find(std::format("| `{}` |", name)) != std::string::npos);
    }
    CHECK(scripting::api_text().find("oa4.economy.book") != std::string::npos);
}

// Every registry entry is exercised by a test of this file, mods_ui_test.cpp or monthly_subsidy_test.cpp (the hooks of
// the sim catalogue by "every sim hook reaches Lua"). Adding an entry without a test fails here.
TEST_CASE("Lua API: every registry entry has a test", "[scripting][api]") {
    const std::set<std::string_view> tested{
        // this file
        "oa4.API_MAJOR", "oa4.API_REVISION", "oa4.on", "oa4.filter", "oa4.mod.id", "oa4.mod.version",
        "oa4.mod.settings", "oa4.text", "oa4.log.trace", "oa4.log.debug", "oa4.log.info", "oa4.log.warn",
        "oa4.log.error", "oa4.date", "oa4.cash", "oa4.loans", "oa4.accounts", "oa4.rules.get", "oa4.options.get",
        "oa4.stations", "oa4.bus_stops", "oa4.vehicles", "oa4.cell", "oa4.stocks", "oa4.economy.status",
        "oa4.subsidiaries", "oa4.storage", "oa4.random", "oa4.economy.book", "oa4.messages.show", "oa4.news.fire",
        "oa4.city.add_growth_budget", "game.init", "game.migrate", "game.load", "game.save",
        // lua_hooks_test.cpp (M8.8)
        "oa4.economy.set_index", "oa4.bank.set_closed", "oa4.events.emit",
        // mods_ui_test.cpp
        "oa4.ui.message", "oa4.ui.extras_entry", "oa4.ui.dialog", "oa4.commands.<name>", "ui.screen_opened",
        "ui.window_opened", "ui.message_shown"};
    for (const scripting::ApiEntry& e : scripting::api_registry()) {
        INFO(e.name);
        CHECK(tested.contains(e.name));
    }
}
