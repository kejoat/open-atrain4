// Budget, memory cap, error policy (D5) and the host-facing call API of the Lua sandbox (M8.7).

#include <lauxlib.h>
#include <lua.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <stdexcept>
#include <string>

#include "scripting_test_util.hpp"

using Catch::Matchers::ContainsSubstring;
using oa4::scripting::CallResult;
using oa4::scripting::Context;
using oa4::scripting::kHookInterval;
using oa4::scripting::Limits;
using oa4::scripting::Outcome;
using oa4::scripting::Sandbox;
using oa4::scripting::SandboxConfig;
using oa4::scripting::test::Harness;

TEST_CASE("budget: an endless loop stops at the budget", "[scripting][limits]") {
    Harness h(Context::sim, Limits{.instruction_budget = 100'000});
    const CallResult result = h.run("while true do end");
    CHECK(result.outcome == Outcome::budget_exceeded);
    CHECK(result.instructions > 100'000);
    CHECK(result.instructions <= 100'000 + kHookInterval);
    CHECK_THAT(result.message, ContainsSubstring("100000"));
    CHECK_THAT(result.traceback, ContainsSubstring("main.lua:1"));
}

TEST_CASE("budget: re-armed for every call", "[scripting][limits]") {
    Harness h(Context::sim, Limits{.instruction_budget = 100'000});
    REQUIRE(h.run("function work() local s = 0 for i = 1, 15000 do s = s + i end return s end").ok());
    for (int i = 0; i < 5; ++i) {
        lua_Integer sum = 0;
        const CallResult result = h.box->call("work", {}, [&sum](lua_State* lua, int first, int count) {
            REQUIRE(count == 1);
            sum = luaL_checkinteger(lua, first);
        });
        REQUIRE(result.ok());
        CHECK(sum == 15000 * 15001 / 2);
        CHECK(result.instructions >= 20'000);  // a numeric for loop is ~2 instructions per step
        CHECK(result.instructions < 100'000);
    }
}

TEST_CASE("budget: the default budget allows real work", "[scripting][limits]") {
    Harness h;
    CHECK(h.eval("local t = {} for i = 1, 20000 do t[i] = i * 2 end table.sort(t, function(a, b) return a > b end) "
                 "print(t[1], #t)") == "40000\t20000");
}

TEST_CASE("memory: the cap stops growth, garbage near the cap does not", "[scripting][limits]") {
    const Limits limits{.memory_cap = std::size_t{4} * 1024 * 1024};
    SECTION("a growing table") {
        Harness h(Context::sim, limits);
        const CallResult result = h.run("local t = {} for i = 1, 1e7 do t[i] = {i} end");
        CHECK(result.outcome == Outcome::memory_exceeded);
        CHECK_THAT(result.message, ContainsSubstring("4194304"));
        CHECK(h.box->memory_used() <= limits.memory_cap + std::size_t{1024} * 1024);
    }
    SECTION("churn: many short-lived 1 MiB strings") {
        Harness h(Context::sim, limits);
        CHECK(h.eval("local n = 0 for i = 1, 30 do local s = string.rep('x', 1024 * 1024 - i) n = n + #s end "
                     "print(n > 0)") == "true");
        CHECK_FALSE(h.box->suspended());
    }
    SECTION("a cap too small for the library refuses to create the sandbox") {
        SandboxConfig config;
        config.mod_id = "tiny";
        config.limits.memory_cap = 1024;
        CHECK_THROWS_AS(Sandbox(std::move(config)), std::runtime_error);
    }
}

TEST_CASE("errors: suspended after max_errors (D5)", "[scripting][limits]") {
    Harness h;
    REQUIRE(h.run("function fail() error('boom') end function fine() return 1 end").ok());
    CHECK(h.box->call("fail").outcome == Outcome::error);
    CHECK(h.box->call("fine").ok());
    const CallResult second = h.box->call("fail");
    CHECK(second.outcome == Outcome::error);
    CHECK(second.message == "main.lua:1: boom");
    CHECK_THAT(second.traceback, ContainsSubstring("in function 'fail'"));
    CHECK_FALSE(h.box->suspended());
    CHECK(h.box->call("fail").outcome == Outcome::error);
    CHECK(h.box->suspended());
    CHECK(h.box->error_count() == 3);
    CHECK_THAT(h.box->suspend_reason(), ContainsSubstring("3 script errors"));
    const CallResult after = h.box->call("fine");
    CHECK(after.outcome == Outcome::suspended);
}

TEST_CASE("errors: non-string error objects and missing functions", "[scripting][limits]") {
    Harness h;
    CHECK(h.run("error({})").message == "(error object is a table value)");
    CHECK(h.run("error(42)").message == "42");
    CHECK_THAT(h.box->call("nope").message, ContainsSubstring("no function 'nope'"));
}

TEST_CASE("call: arguments and results cross through the stack", "[scripting][limits]") {
    Harness h;
    REQUIRE(h.run("function add(a, b) return a + b, 'sum' end").ok());
    lua_Integer sum = 0;
    std::string label;
    const CallResult result = h.box->call(
        "add",
        [](lua_State* lua) {
            lua_pushinteger(lua, 40);
            lua_pushinteger(lua, 2);
            return 2;
        },
        [&](lua_State* lua, int first, int count) {
            REQUIRE(count == 2);
            sum = luaL_checkinteger(lua, first);
            label = luaL_checkstring(lua, first + 1);
        });
    REQUIRE(result.ok());
    CHECK(sum == 42);
    CHECK(label == "sum");
    // A result of the wrong type is an error of the call, not a crash.
    const CallResult wrong = h.box->call(
        "add",
        [](lua_State* lua) {
            lua_pushinteger(lua, 1);
            lua_pushinteger(lua, 2);
            return 2;
        },
        [](lua_State* lua, int first, int /*count*/) { luaL_checktype(lua, first + 1, LUA_TNUMBER); });
    CHECK(wrong.outcome == Outcome::error);
}

TEST_CASE("protect: host exceptions become errors", "[scripting][limits]") {
    Harness h;
    const CallResult result = h.box->protect("host", [](lua_State*) { throw std::runtime_error("host failed"); });
    CHECK(result.outcome == Outcome::error);
    CHECK(result.message == "host failed");
}

TEST_CASE("host stub: sol2 bindings check their arguments", "[scripting][limits]") {
    Harness h;
    h.stub.values["cash"] = 125000;
    CHECK(h.eval("print(oa4.api_version, oa4.get('cash'), oa4.get('missing'))") == "0.0-stub\t125000\tnil");
    REQUIRE(h.run("oa4.effect('cash', -500) oa4.log('hello')").ok());
    CHECK(h.stub.effects == std::vector<std::string>{"cash -500"});
    CHECK(h.stub.log_lines == std::vector<std::string>{"hello"});
    CHECK(h.run("oa4.effect('cash', 1.5)").outcome == Outcome::error);
    CHECK_THAT(h.run("oa4.effect('cash', 2^60)").message, ContainsSubstring("out of range"));
    CHECK(h.stub.effects.size() == 1);
}
