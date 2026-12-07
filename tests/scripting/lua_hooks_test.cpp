// Lua mods on the simulation's hook dispatch (M8.8): a test mod with filters, handlers, effects and a mod event runs
// 14 game months twice with identical results, also when the game is saved (AV.DAT) and loaded in the middle and the
// mod's Lua state is rebuilt; filters are pure; failing handlers change nothing.
#include "oa4/scripting/lua_hooks.hpp"

#include <catch2/catch_test_macros.hpp>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "../sim/sim_test_util.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/simulation.hpp"

using namespace oa4;
using scripting::LuaModHooks;
using sim::HookId;

namespace {

constexpr std::string_view kModId = "test.hooks";

constexpr std::string_view kTestMod = R"lua(
local M = "test.hooks"
oa4.filter("economy.bank.rate", function(v, ctx) return math.min(v + ctx.surcharge + 1, 99) end)
oa4.filter("economy.tax.pay", function(due, ctx) return due // 2 end)
oa4.filter("economy.deposit_interest", function(v, ctx) return v + 7 end)
oa4.on("time.day", function(ev)
  if ev.day % 5 == 0 then oa4.economy.book("subsidiaries", "income", ev.day * 13 + ev.month) end
  if ev.weekday == 6 then oa4.economy.book("trains", "expense", 250) end
end)
oa4.on("time.month", function(ev) oa4.events.emit(M .. ".month", ev.month, ev.year) end)
oa4.on(M .. ".month", function(ev)
  local d = oa4.date()
  oa4.economy.set_index(90 + ev.data[1] * 3 + d.day)
  oa4.bank.set_closed(ev.data[1] == 12)
end)
oa4.on("economy.tax_paid", function(ev) oa4.economy.book("buses", "income", ev.amount // 10) end)
oa4.on("economy.interest_paid", function(ev)
  if oa4.cash() > 0 then oa4.economy.book("buses", "expense", 3) end
end)
oa4.filter("game.end_check", function(outcome, ctx) return outcome end)
)lua";

scripting::ScriptSource files(std::map<std::string, std::string, std::less<>> content) {
    return [content = std::move(content)](std::string_view path) -> std::optional<std::string> {
        const auto found = content.find(path);
        if (found == content.end()) {
            return std::nullopt;
        }
        return found->second;
    };
}

std::unique_ptr<LuaModHooks> load_mod(std::string_view text) {
    auto hooks = std::make_unique<LuaModHooks>();
    const scripting::CallResult r =
        hooks->add_mod(std::string(kModId), files({{"scripts/main.lua", std::string(text)}}));
    INFO(r.message);
    REQUIRE(r.ok());
    return hooks;
}

std::string fingerprint(const sim::GameState& s, const sim::Rng& rng) {
    std::string out =
        std::format("{}-{}-{} {}:{} wd {} cash {} min {} idx {} closed {} tax {} rate {} rng {} {} |", s.year, s.month,
                    s.day, s.hour, s.sub_tick, s.weekday, s.cash, s.min_cash, s.economy_index, s.flag_bank_closed,
                    s.tax_due, s.bank_rate, rng.state(), rng.action_counter());
    for (const auto& h : s.income) {
        out += std::format(" i{}/{}", h[0][0], h[2][0]);
    }
    for (const auto& h : s.expense) {
        out += std::format(" e{}/{}", h[0][0], h[2][0]);
    }
    for (const std::int64_t v : s.aktiva) {
        out += std::format(" a{}", v);
    }
    return out;
}

void record(std::string& log, sim::Simulation& sim) {
    for (const sim::Event& e : sim.take_events()) {
        log += std::format("[{} {} {}]", static_cast<int>(e.kind), e.a, e.b);
    }
}

struct Game {
    sim::test::CountingWorld world;
    sim::GameState state;
    Game() {
        world.row_value = 7812;
        state.land_sum = 128 * 7812;
        sim::Events ev;
        sim::economy::start_new_game(state, world, ev, {});
    }
};

// Runs until `year`-`month`-`day` 5:00, opening the bank on the 3rd of every month at 10:00.
void run_until(sim::Simulation& sim, unsigned year, unsigned month, unsigned day, std::string& log) {
    while (true) {
        const sim::GameState& s = sim.state();
        if (s.year == year && s.month == month && s.day == day && s.hour == 5 && s.sub_tick == 0) {
            return;
        }
        if (s.day == 3 && s.hour == 10 && s.sub_tick == 0) {
            sim.submit(sim::cmd::BankOpen{});
        }
        if (sim.tick() != sim::Outcome::running) {
            FAIL("the game ended on " << s.year << "-" << s.month << "-" << s.day);
        }
        record(log, sim);
    }
}

struct RunResult {
    std::string state;
    std::string events;
};

// 1 April year 1 to 2 June year 2 (fiscal year end, tax payment) with the mod (or without, `mod` empty); with
// `save_load`, an AV.DAT round trip on 15 October of year 1 with a fresh Lua state for the second part.
RunResult run(std::string_view mod, bool save_load) {
    Game g;
    std::string log;
    std::unique_ptr<LuaModHooks> hooks = mod.empty() ? nullptr : load_mod(mod);
    auto sim = std::make_unique<sim::Simulation>(g.state, g.world);
    sim->set_hooks(hooks.get());
    if (save_load) {
        run_until(*sim, 1, 10, 15, log);
        REQUIRE((hooks == nullptr || !hooks->pending()));  // saves happen between ticks: nothing queued
        save::AvImage image;
        image.state = sim->state();
        const std::vector<std::uint8_t> bytes = save::encode_av(image, save::AvWriteMode::canonical);
        sim::Rng rng = sim->rng();
        sim.reset();
        hooks.reset();
        sim::GameState loaded = save::decode_av(bytes).state;
        sim::economy::on_game_loaded(loaded);
        hooks = mod.empty() ? nullptr : load_mod(mod);
        sim = std::make_unique<sim::Simulation>(loaded, g.world, rng);
        sim->set_hooks(hooks.get());
    }
    run_until(*sim, 2, 6, 2, log);
    return {.state = fingerprint(sim->state(), sim->rng()), .events = log};
}

}  // namespace

TEST_CASE("Lua test mod: deterministic over 14 months, also across a save/load", "[scripting][hooks][slow]") {
    const RunResult vanilla = run({}, false);
    const RunResult vanilla_loaded = run({}, true);
    REQUIRE(vanilla.state == vanilla_loaded.state);  // the harness itself: save/load changes nothing without mods
    REQUIRE(vanilla.events == vanilla_loaded.events);

    const RunResult first = run(kTestMod, false);
    const RunResult second = run(kTestMod, false);
    const RunResult loaded = run(kTestMod, true);
    CHECK(first.state != vanilla.state);  // the mod did something
    CHECK(first.state == second.state);
    CHECK(first.events == second.events);
    CHECK(first.state == loaded.state);
    CHECK(first.events == loaded.events);
}

TEST_CASE("Lua hooks: filters and handlers change the game as the mod says", "[scripting][hooks]") {
    Game g;
    auto hooks = load_mod(kTestMod);
    CHECK(hooks->subscribed(HookId::time_day));
    CHECK(hooks->subscribed(HookId::economy_bank_rate));
    CHECK(hooks->subscribed(HookId::mod_event));
    CHECK_FALSE(hooks->subscribed(HookId::vehicle_arrived));
    sim::Simulation sim{g.state, g.world};
    sim.set_hooks(hooks.get());
    std::string log;
    run_until(sim, 1, 5, 1, log);  // 1 May 5:00: the month event set the index (no drift before 22:00)
    CHECK(sim.state().economy_index == 90 + 5 * 3 + 1);
    // Subsidiary income of the fiscal year: only the mod books it, on 5, 10, ... 30 April.
    CHECK(sim.state().income[2][2][0] == 13 * (5 + 10 + 15 + 20 + 25 + 30) + 6 * 4);
    // The bank rate filter: vanilla clamp(index * 7 / 100, 6, 14) + 1.
    sim.state().hour = 10;
    sim.state().office_hours = 0;
    sim.state().day_type = 0;
    const sim::cmd::Result r = sim.check(sim::cmd::BankOpen{});
    REQUIRE(r.ok());
    CHECK(r.code == 106 * 7 / 100 + 1);
}

TEST_CASE("Lua hooks: filters are pure - effects raise an error, a hidden counter is caught", "[scripting][hooks]") {
    auto hooks = load_mod(R"lua(
oa4.filter("economy.bank.rate", function(v) oa4.economy.book("trains", "income", 1); return v + 1 end)
)lua");
    sim::RuleOptions rules;
    rules.hooks = hooks.get();
    sim::GameState s;
    CHECK(sim::hooks::filter(rules, HookId::economy_bank_rate, 7, {100, 0}, s) == 7);
    CHECK(hooks->sandbox(kModId)->error_count() == 1);

    auto counting = load_mod(R"lua(
calls = 0
oa4.filter("economy.bank.rate", function(v) calls = calls + 1; return v + calls % 2 end)
)lua");
    rules.hooks = counting.get();
    counting->set_verify_filters(true);
    CHECK(sim::hooks::filter(rules, HookId::economy_bank_rate, 7, {100, 0}, s) == 7);
}

TEST_CASE("Lua hooks: a failing handler applies none of its effects", "[scripting][hooks]") {
    auto hooks = load_mod(R"lua(
oa4.on("time.hour", function(ev)
  if ev.hour == 1 then oa4.economy.book("trains", "income", 1000); error("boom") end
end)
oa4.on("time.day", function(ev) oa4.economy.book("trains", "income", 5); oa4.economy.book("trains", "income", -1) end)
)lua");
    sim::test::CountingWorld world;
    sim::GameState s;
    s.cash = 5'000'000;
    sim::Simulation sim{s, world};
    sim.set_hooks(hooks.get());
    (void)sim.run_ticks(sim::kTicksPerHour);  // time.hour: Lua error
    CHECK(sim.state().cash == 5'000'000);
    CHECK(hooks->sandbox(kModId)->error_count() == 1);
    (void)sim.run_ticks(23 * sim::kTicksPerHour);  // time.day: the second effect is a Lua error (out of range)
    CHECK(sim.state().cash == 5'000'000);
    CHECK(hooks->sandbox(kModId)->error_count() == 2);
}

TEST_CASE("Lua hooks: registration errors", "[scripting][hooks]") {
    LuaModHooks hooks;
    const auto add = [&hooks](std::string id, std::string text) {
        return hooks.add_mod(std::move(id), files({{"scripts/main.lua", std::move(text)}}));
    };
    CHECK_FALSE(add("a.unknown", R"(oa4.on("nohook", function() end))").ok());
    CHECK_FALSE(add("a.kind", R"(oa4.on("economy.bank.rate", function() end))").ok());
    CHECK_FALSE(add("a.filter", R"(oa4.filter("time.day", function() end))").ok());
    CHECK_FALSE(hooks.add_mod("a.missing", files({})).ok());
    CHECK(add("a.ok", R"(oa4.on("a.ok.ping", function() end))").ok());
    CHECK_FALSE(add("a.ok", "").ok());  // duplicate id
    CHECK(hooks.mod_count() == 1);
    CHECK(hooks.mask() == (std::uint64_t{1} << static_cast<unsigned>(HookId::mod_event)));

    // Registering from a handler (after the main script) is a script error.
    auto late = load_mod(R"(oa4.on("time.day", function() oa4.on("time.hour", function() end) end))");
    sim::test::CountingWorld world;
    sim::Simulation sim{sim::GameState{}, world};
    sim.set_hooks(late.get());
    (void)sim.run_ticks(24 * sim::kTicksPerHour);
    CHECK(late->sandbox(kModId)->error_count() == 1);
    CHECK_FALSE(late->subscribed(HookId::time_hour));
}
