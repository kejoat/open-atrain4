// The save record of a Lua mod keeps its suspension (D5, design 9.3; roadmap M8.10): a mod suspended during a game is
// saved with the reason and the game date, and a reload suspends it again so the game takes the same course.
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "lua_api_test_util.hpp"
#include "oa4/scripting/lua_hooks.hpp"
#include "oa4/sim/simulation.hpp"

using namespace oa4;

TEST_CASE("mod record: a suspended mod stays suspended after a reload", "[scripting][mods][saves]") {
    const std::string script = R"(
oa4.on("game.init", function(ctx) oa4.storage.hours = 0 end)
oa4.on("time.hour", function(ev)
  oa4.storage.hours = oa4.storage.hours + 1
  if ev.hour >= 2 then error("boom") end
end)
)";
    sim::GameState state;
    state.year = 1;
    state.month = 4;
    state.day = 1;
    scripting::LuaModHooks hooks;
    REQUIRE(hooks.add_mod(scripting::test::mod("failing", script)).ok());
    hooks.game_init(state, 7);
    sim::Simulation sim{state};
    sim.set_hooks(&hooks);
    while (sim.state().hour < 6) {
        REQUIRE(sim.tick() == sim::Outcome::running);
    }
    REQUIRE(hooks.sandbox("failing")->suspended());
    const std::vector<scripting::ModRecord> saved = hooks.game_save(sim.state());
    REQUIRE(saved.size() == 1);
    CHECK(saved[0].suspended.find("3 script errors") != std::string::npos);
    CHECK(saved[0].suspended_at == "001-04-01 04:00");  // the third error, in the 4:00 handler
    CHECK(saved[0].storage == R"({"s:hours":0})");      // the last good storage (of game.init)

    scripting::LuaModHooks again;
    REQUIRE(again.add_mod(scripting::test::mod("failing", script)).ok());
    again.game_load(sim.state(), saved, 7);
    CHECK(again.sandbox("failing")->suspended());
    CHECK(again.sandbox("failing")->suspend_reason() == saved[0].suspended);
    CHECK(again.game_save(sim.state()) == saved);
}
