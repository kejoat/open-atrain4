// Mod errors and logging (roadmap M8.12, design docs/design/mod-api.md 9.3, ADR 0003, owner decision D5): the error
// record (date, arguments, counters, Lua traceback) in the mod's own log module "mods.<id>", the error count and the
// suspension after three errors or at once on a budget or memory abort, the suspension notice for the message box,
// the count kept across a save/load, the ui context's own suspension, and the crash report naming mod and hook.
#include "oa4/scripting/mod_errors.hpp"

#include <lauxlib.h>
#include <lua.h>

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "lua_api_test_util.hpp"
#include "oa4/core/crash.hpp"
#include "oa4/core/log.hpp"
#include "oa4/scripting/lua_hooks.hpp"
#include "oa4/scripting/mods_ui.hpp"
#include "oa4/sim/simulation.hpp"

using namespace oa4;
using scripting::CallDetails;
using scripting::LuaModHooks;
using scripting::ModSuspension;
using scripting::Outcome;
using scripting::SuspendCause;

namespace {

namespace fs = std::filesystem;

fs::path scratch(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-mod-errors-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::string read_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Logs into `dir`/test.log (all levels) until destroyed; text() flushes and reads the file.
struct LogFile {
    fs::path file;
    explicit LogFile(const fs::path& dir) : file(dir / "test.log") {
        log::Config config;
        config.read_env = false;
        config.file = file;
        config.levels = "info";
        REQUIRE(log::init(config));
    }
    LogFile(const LogFile&) = delete;
    LogFile& operator=(const LogFile&) = delete;
    LogFile(LogFile&&) = delete;
    LogFile& operator=(LogFile&&) = delete;
    ~LogFile() { log::shutdown(); }
    std::string text() const {
        log::flush();
        return read_file(file);
    }
};

sim::GameState april_first() {
    sim::GameState state;
    state.year = 1;
    state.month = 4;
    state.day = 1;
    return state;
}

// Runs the simulation until `hour` of the first day.
void run_until_hour(sim::Simulation& sim, std::uint16_t hour) {
    while (sim.state().hour < hour) {
        REQUIRE(sim.tick() == sim::Outcome::running);
    }
}

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

}  // namespace

TEST_CASE("mod errors: the error record text", "[scripting][mods][errors]") {
    const std::string error =
        scripting::format_mod_error({.mod = "demo",
                                     .version = "1.2.0",
                                     .context = scripting::Context::sim,
                                     .hook = "time.month",
                                     .outcome = Outcome::error,
                                     .message = "scripts/main.lua:4: boom",
                                     .traceback = "stack traceback:\n\t[C]: in function 'error'",
                                     .details = {.args = "year=1 month=5", .date = "001-05-01 00:00 tick 0"},
                                     .errors = 1,
                                     .max_errors = 3,
                                     .instructions = 2000,
                                     .budget = 10'000'000,
                                     .memory = 61'234,
                                     .memory_cap = 67'108'864});
    CHECK(error ==
          "mod 'demo' 1.2.0 (sim) hook 'time.month' at 001-05-01 00:00 tick 0: error 1 of 3: scripts/main.lua:4: boom\n"
          "  arguments: year=1 month=5\n"
          "  counters: 2000 of 10000000 instructions, 61234 of 67108864 bytes\n"
          "  stack traceback:\n"
          "  \t[C]: in function 'error'");

    const std::string budget = scripting::format_mod_error({.mod = "demo",
                                                            .version = "",
                                                            .context = scripting::Context::ui,
                                                            .hook = "ui.screen_opened",
                                                            .outcome = Outcome::budget_exceeded,
                                                            .message = "instruction budget of 5000 exceeded",
                                                            .traceback = "",
                                                            .details = {},
                                                            .errors = 0,
                                                            .max_errors = 3,
                                                            .instructions = 6000,
                                                            .budget = 5000,
                                                            .memory = 10,
                                                            .memory_cap = 20});
    CHECK(budget ==
          "mod 'demo' ? (ui) hook 'ui.screen_opened' (no game date): instruction budget exceeded (suspended at once): "
          "instruction budget of 5000 exceeded\n"
          "  arguments: (none)\n"
          "  counters: 6000 of 5000 instructions, 10 of 20 bytes\n"
          "  (no Lua traceback)");
}

TEST_CASE("mod errors: log module names, dates and arguments", "[scripting][mods][errors]") {
    CHECK(scripting::mod_log_name("monthly_subsidy") == "mods.monthly_subsidy");
    CHECK(scripting::mod_log_name("a b/c\n") == "mods.a_b_c_");
    CHECK(scripting::mod_log_name("") == "mods._");
    CHECK(scripting::mod_log("monthly_subsidy").name() == "mods.monthly_subsidy");
    // Per-mod levels without a rebuild (ADR 0003).
    REQUIRE(log::set_levels("mods.quiet_mod=off"));
    CHECK(log::level("mods.quiet_mod") == log::Level::off);
    CHECK(log::level("mods.other_mod") != log::Level::off);

    sim::GameState state = april_first();
    state.hour = 8;
    state.sub_tick = 12;
    CHECK(scripting::game_date_text(state) == "001-04-01 08:00 tick 12");
    const std::vector<std::int64_t> values{1, 4, 2, 8};
    CHECK(scripting::hook_args_text(sim::hook_info(sim::HookId::time_hour), values) == "year=1 month=4 day=2 hour=8");
    CHECK(scripting::event_args_text(
              {.id = sim::HookId::mod_event, .args = {1, 2, 3, 4}, .name = "demo.x", .depth = 0}) ==
          "name=demo.x data=[1, 2, 3, 4]");
}

TEST_CASE("mod errors: a Lua error logs the record in mods.<id> and counts towards suspension (D5)",
          "[scripting][mods][errors]") {
    const LogFile logs(scratch("lua-error"));
    const std::string script = R"(
oa4.on("time.hour", function(ev)
  if ev.hour >= 2 then error("boom at " .. ev.hour) end
end)
)";
    sim::GameState state = april_first();
    LuaModHooks hooks;
    REQUIRE(hooks.add_mod(scripting::test::mod("failing", script)).ok());
    hooks.game_init(state, 7);
    sim::Simulation sim{state};
    sim.set_hooks(&hooks);

    run_until_hour(sim, 3);  // errors in the 2:00 and 3:00 handlers (a tick that starts an hour also runs its handler)
    const scripting::Sandbox* box = hooks.sandbox("failing");
    REQUIRE(box != nullptr);
    CHECK(box->error_count() == 2);
    CHECK_FALSE(box->suspended());
    CHECK(hooks.take_suspensions().empty());

    run_until_hour(sim, 5);  // the third error at 4:00 suspends; the 5:00 handler is skipped
    CHECK(box->suspended());
    CHECK(box->error_count() == 3);
    const std::vector<ModSuspension> suspended = hooks.take_suspensions();
    REQUIRE(suspended.size() == 1);
    CHECK(suspended[0].mod == "failing");
    CHECK(suspended[0].version == "1.0.0");
    CHECK(suspended[0].context == scripting::Context::sim);
    CHECK(suspended[0].cause == SuspendCause::errors);
    CHECK(suspended[0].hook == "time.hour");
    CHECK(contains(suspended[0].message, "boom at 4"));
    CHECK(suspended[0].date.starts_with("001-04-01 04:00"));
    CHECK(suspended[0].errors == 3);
    CHECK(hooks.take_suspensions().empty());  // reported once

    const std::string text = logs.text();
    INFO(text);
    CHECK(contains(text, "[mods.failing]"));
    CHECK(contains(text, "mod 'failing' 1.0.0 (sim) hook 'time.hour' at 001-04-01 02:00"));
    CHECK(contains(text, ": error 1 of 3: "));
    CHECK(contains(text, ": error 3 of 3: "));
    CHECK(contains(text, "boom at 2"));
    CHECK(contains(text, "  arguments: "));
    CHECK(contains(text, "hour=2"));
    CHECK(contains(text, "  counters: "));
    CHECK(contains(text, "stack traceback:"));
    CHECK(contains(text, "suspended for the rest of the game at 001-04-01 04:00"));
    CHECK_FALSE(contains(text, "boom at 5"));
}

TEST_CASE("mod errors: budget and memory aborts suspend at once", "[scripting][mods][errors]") {
    const LogFile logs(scratch("aborts"));
    sim::GameState state = april_first();
    LuaModHooks hooks(scripting::Limits{
        .instruction_budget = 10'000'000, .memory_cap = std::size_t{4} * 1024 * 1024, .max_errors = 3});
    REQUIRE(hooks
                .add_mod(scripting::test::mod("spinner", R"(
oa4.on("time.hour", function(ev) if ev.hour == 1 then while true do end end end)
)"))
                .ok());
    REQUIRE(hooks
                .add_mod(scripting::test::mod("hog", R"(
oa4.on("time.hour", function(ev)
  if ev.hour == 1 then local t = {} for i = 1, 100 do t[i] = string.rep("x", 1000000) .. i end end
end)
)"))
                .ok());
    hooks.game_init(state, 7);
    sim::Simulation sim{state};
    sim.set_hooks(&hooks);
    run_until_hour(sim, 2);

    const std::vector<ModSuspension> suspended = hooks.take_suspensions();
    REQUIRE(suspended.size() == 2);
    CHECK(suspended[0].mod == "spinner");
    CHECK(suspended[0].cause == SuspendCause::budget);
    CHECK(suspended[0].errors == 0);
    CHECK(suspended[1].mod == "hog");
    CHECK(suspended[1].cause == SuspendCause::memory);
    CHECK(hooks.sandbox("spinner")->suspended());
    CHECK(hooks.sandbox("hog")->suspended());

    const std::string text = logs.text();
    INFO(text);
    CHECK(contains(text, "[mods.spinner]"));
    CHECK(contains(text, "instruction budget exceeded (suspended at once): instruction budget of 10000000 exceeded"));
    CHECK(contains(text, "[mods.hog]"));
    CHECK(contains(text, "memory cap exceeded (suspended at once): memory cap of 4194304 bytes exceeded"));
    CHECK(contains(text, "of 4194304 bytes"));
}

TEST_CASE("mod errors: the error count survives a save/load (same course, D5)", "[scripting][mods][errors][saves]") {
    const std::string script = R"(
oa4.on("time.hour", function(ev) if ev.hour == 1 or ev.hour == 2 or ev.hour == 5 then error("bad hour") end end)
)";
    sim::GameState state = april_first();
    LuaModHooks hooks;
    REQUIRE(hooks.add_mod(scripting::test::mod("flaky", script)).ok());
    hooks.game_init(state, 7);
    sim::Simulation sim{state};
    sim.set_hooks(&hooks);
    run_until_hour(sim, 3);
    const std::vector<scripting::ModRecord> saved = hooks.game_save(sim.state());
    REQUIRE(saved.size() == 1);
    CHECK(saved[0].errors == 2);
    CHECK(saved[0].suspended.empty());

    LuaModHooks again;
    REQUIRE(again.add_mod(scripting::test::mod("flaky", script)).ok());
    again.game_load(sim.state(), saved, 7);
    CHECK(again.sandbox("flaky")->error_count() == 2);
    sim::Simulation resumed{sim.state()};
    resumed.set_hooks(&again);
    run_until_hour(resumed, 6);  // the third error (5:00) suspends, as without the reload
    CHECK(again.sandbox("flaky")->suspended());
    REQUIRE(again.take_suspensions().size() == 1);

    run_until_hour(sim, 6);  // the uninterrupted run
    CHECK(hooks.sandbox("flaky")->suspended());
    CHECK(again.game_save(resumed.state()) == hooks.game_save(sim.state()));
}

TEST_CASE("mod errors: the ui context counts and suspends on its own", "[scripting][mods][errors][ui]") {
    const LogFile logs(scratch("ui"));
    scripting::ModsUi ui(scripting::CommandSink{});
    REQUIRE(ui.add_mod(scripting::test::mod("ui.bad", R"(
oa4.on("ui.screen_opened", function(ev) error("no screen " .. ev.name) end)
)",
                                            {}, "scripts/ui.lua"))
                .ok());
    ui.refresh(april_first());
    for (int i = 0; i < 4; ++i) {
        ui.notify(scripting::UiEvent::screen_opened, "map", i);
    }
    const std::vector<ModSuspension> suspended = ui.take_suspensions();
    REQUIRE(suspended.size() == 1);
    CHECK(suspended[0].context == scripting::Context::ui);
    CHECK(suspended[0].cause == SuspendCause::errors);
    CHECK(suspended[0].hook == "ui.screen_opened");
    CHECK(suspended[0].date == "001-04-01 00:00 tick 0");
    const std::string text = logs.text();
    INFO(text);
    CHECK(contains(text, "[mods.ui.bad]"));
    CHECK(contains(text, "arguments: name=map id=2"));
    CHECK_FALSE(contains(text, "id=3"));  // the fourth call was skipped
}

namespace {

// A host function a test binds into a mod's state: writes a crash report as if the game crashed inside the hook.
int write_crash_report(lua_State* lua) {
    const fs::path report = crash::write_report("test crash inside a mod hook");
    lua_pushstring(lua, log::path_str(report).c_str());
    return 1;
}

}  // namespace

TEST_CASE("mod errors: a crash inside a hook names the mod and the hook", "[scripting][mods][errors][crash]") {
    const fs::path dir = scratch("crash");
    REQUIRE(crash::install({.report_dir = dir}));
    LuaModHooks hooks;
    REQUIRE(hooks
                .add_mod(scripting::test::mod("crashy", R"(
oa4.on("time.hour", function(ev) if ev.hour == 1 then crash_now() end end)
)"))
                .ok());
    lua_State* lua = hooks.sandbox("crashy")->lua();
    lua_register(lua, "crash_now", write_crash_report);
    sim::GameState state = april_first();
    hooks.game_init(state, 7);
    sim::Simulation sim{state};
    sim.set_hooks(&hooks);
    run_until_hour(sim, 2);

    std::string report;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() == ".txt") {
            report = read_file(entry.path());
        }
    }
    INFO(report);
    REQUIRE_FALSE(report.empty());
    CHECK(contains(report, "mod_hook"));
    CHECK(contains(report, "mod=crashy 1.0.0 context=sim hook=time.hour"));
    CHECK_FALSE(hooks.sandbox("crashy")->suspended());
}
