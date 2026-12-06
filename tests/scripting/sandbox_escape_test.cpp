// Sandbox escape suite (M8.7): every way out of the sandbox that the design closes must stay closed.

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <string>

#include "scripting_test_util.hpp"

using Catch::Matchers::ContainsSubstring;
using oa4::scripting::Context;
using oa4::scripting::Limits;
using oa4::scripting::Outcome;
using oa4::scripting::test::Harness;

namespace {

// Real Lua bytecode, made by a plain (unsandboxed) state of the same Lua build.
std::string compiled_chunk(const char* source) {
    lua_State* lua = luaL_newstate();
    REQUIRE(lua != nullptr);
    REQUIRE(luaL_loadstring(lua, source) == LUA_OK);
    std::string bytes;
    lua_dump(
        lua,
        [](lua_State*, const void* data, std::size_t size, void* user) {
            static_cast<std::string*>(user)->append(static_cast<const char*>(data), size);
            return 0;
        },
        &bytes, 0);
    lua_close(lua);
    REQUIRE(bytes.starts_with("\x1bLua"));
    return bytes;
}

}  // namespace

TEST_CASE("sandbox: os, io, debug, package and loaders are absent", "[scripting][escape]") {
    for (const Context context : {Context::sim, Context::ui}) {
        Harness h(context);
        CHECK(h.eval("print(type(os), type(io), type(debug), type(package))") == "nil\tnil\tnil\tnil");
        CHECK(h.eval("print(type(load), type(loadfile), type(dofile), type(collectgarbage))") == "nil\tnil\tnil\tnil");
        CHECK(h.eval("print(type(string.dump), type(warn), type(require))") == "nil\tnil\tfunction");
        CHECK(h.eval("print(type(_G.load), type(_ENV.os), rawget(_G, 'io'))") == "nil\tnil\tnil");
    }
}

TEST_CASE("sandbox: math is restricted in the sim context only", "[scripting][escape]") {
    Harness sim(Context::sim);
    CHECK(sim.eval("print(type(math.sin), type(math.random), type(math.log), type(math.exp))") == "nil\tnil\tnil\tnil");
    CHECK(sim.eval("print(math.sqrt(16), math.floor(2.5), math.maxinteger)") == "4.0\t2\t9223372036854775807");
    Harness ui(Context::ui);
    CHECK(ui.eval("print(type(math.sin), type(math.random))") == "function\tfunction");
}

TEST_CASE("sandbox: binary chunks are refused by run() and require()", "[scripting][escape]") {
    const std::string bytecode = compiled_chunk("print('escaped')");
    Harness h;
    const auto direct = h.box->run("main.lua", bytecode);
    CHECK(direct.outcome == Outcome::error);
    CHECK_THAT(direct.message, ContainsSubstring("binary chunk"));
    h.files["scripts/evil.lua"] = bytecode;
    const auto required = h.run("require('evil')");
    CHECK(required.outcome == Outcome::error);
    CHECK_THAT(required.message, ContainsSubstring("binary chunk"));
    CHECK(h.printed.empty());
}

TEST_CASE("sandbox: require stays inside the mod's scripts folder", "[scripting][escape]") {
    Harness h;
    h.files["scripts/util.lua"] = "local M = {} function M.twice(x) return 2 * x end return M";
    h.files["scripts/sub/deep.lua"] = "return 'deep'";
    h.files["mod.json"] = "{}";
    CHECK(h.eval("print(require('util').twice(21), require('sub.deep'))") == "42\tdeep");
    CHECK(h.eval("print(require('util') == require('util'))") == "true");  // cached
    for (const char* name : {"../mod", "sub/deep", "", ".util", "util.", "a..b", "mod.json", "c:\\x"}) {
        Harness fresh;  // fresh sandbox per probe, so the error limit is not reached
        fresh.files = h.files;
        const auto result = fresh.run(std::string("require('") + name + "')");
        INFO(name);
        CHECK(result.outcome == Outcome::error);
    }
    Harness missing;
    const auto result = missing.run("require('nothing')");
    CHECK_THAT(result.message, ContainsSubstring("not found"));
    Harness cycle;
    cycle.files["scripts/a.lua"] = "return require('b')";
    cycle.files["scripts/b.lua"] = "return require('a')";
    CHECK_THAT(cycle.run("require('a')").message, ContainsSubstring("cycle"));
}

TEST_CASE("sandbox: __gc finalizers cannot be installed", "[scripting][escape]") {
    Harness h;
    const auto direct = h.run("setmetatable({}, {__gc = function() print('finalized') end})");
    CHECK(direct.outcome == Outcome::error);
    CHECK_THAT(direct.message, ContainsSubstring("__gc"));
    // Added after setmetatable: Lua never marks the object, so the finalizer never runs.
    const auto late = h.run(R"(
        local mt = {}
        local t = setmetatable({}, mt)
        mt.__gc = function() oa4.effect('finalized', 1) end
        rawset(mt, '__gc', mt.__gc)
        t = nil
        for i = 1, 200000 do local garbage = {i} end
        print('done'))");
    CHECK(late.ok());
    CHECK(h.stub.effects.empty());
    // The string metatable and host userdata metatables are hidden.
    CHECK(h.eval("print(getmetatable(''), getmetatable(oa4.get), getmetatable(1))") == "nil\tnil\tnil");
}

TEST_CASE("sandbox: weak tables are refused and inert", "[scripting][escape]") {
    Harness h;
    CHECK_THAT(h.run("setmetatable({}, {__mode = 'k'})").message, ContainsSubstring("__mode"));
    // __mode added later is ignored by the GC: the entry survives collections.
    CHECK(h.eval(R"(
        local mt = {}
        local weak = setmetatable({}, mt)
        mt.__mode = 'k'
        weak[{}] = true
        for i = 1, 200000 do local garbage = {i} end
        local n = 0
        for _ in pairs(weak) do n = n + 1 end
        print(n))") == "1");
}

TEST_CASE("sandbox: metatable tricks cannot reach outside the state or the budget", "[scripting][escape]") {
    Harness h;
    // __metatable protection still holds for tables.
    CHECK(
        h.eval(
             "local t = setmetatable({}, {__metatable = 'locked'}) print(getmetatable(t), pcall(setmetatable, t, {}))")
            .starts_with("locked\tfalse"));
    // Globals with an endless __index: the host's lookup of a hook function runs under the budget.
    Harness trap(Context::sim, Limits{.instruction_budget = 100'000});
    REQUIRE(trap.run("setmetatable(_G, {__index = function() while true do end end})").ok());
    const auto lookup = trap.box->call("on_tick");
    CHECK(lookup.outcome == Outcome::budget_exceeded);
    // __tostring and __close run as ordinary budgeted script code.
    Harness closing(Context::sim, Limits{.instruction_budget = 100'000});
    const auto result = closing.run(R"(
        local guard <close> = setmetatable({}, {__close = function() while true do end end})
        error('boom'))");
    CHECK(result.outcome == Outcome::budget_exceeded);
}

TEST_CASE("sandbox: pcall cannot catch a budget abort", "[scripting][escape]") {
    const Limits limits{.instruction_budget = 200'000};
    SECTION("pcall in a loop") {
        Harness h(Context::sim, limits);
        const auto result = h.run(R"(
            while true do pcall(function() while true do end end) end
            oa4.effect('escaped', 1))");
        CHECK(result.outcome == Outcome::budget_exceeded);
        CHECK(h.stub.effects.empty());
        CHECK(h.box->suspended());
    }
    SECTION("xpcall with a looping handler") {
        Harness h(Context::sim, limits);
        const auto result = h.run(R"(
            for i = 1, 1000 do xpcall(function() while true do end end, function() while true do end end) end
            oa4.effect('escaped', 1))");
        CHECK(result.outcome == Outcome::budget_exceeded);
        CHECK(h.stub.effects.empty());
    }
    SECTION("error objects and nested pcalls") {
        Harness h(Context::sim, limits);
        const auto result = h.run(R"(
            local function deep(n) if n == 0 then while true do end end return pcall(deep, n - 1) end
            for i = 1, 100 do deep(50) end
            oa4.effect('escaped', 1))");
        CHECK(result.outcome == Outcome::budget_exceeded);
        CHECK(h.stub.effects.empty());
    }
    SECTION("handlers that raise again end at the C stack limit, not in a crash") {
        Harness h(Context::sim, limits);
        const auto result = h.run(R"(
            local ok, message = xpcall(error, function(e) error(e) end, 'first')
            print(ok, message)
            ok, message = xpcall(error, function(e) local t = setmetatable({}, {__index = function() error(e) end}) return t.x end, 'x')
            print(ok, message))");
        INFO(result.message);
        CHECK(result.ok());
    }
    SECTION("the sandbox stays suspended") {
        Harness h(Context::sim, limits);
        REQUIRE(h.run("function hook() return 1 end while true do end").outcome == Outcome::budget_exceeded);
        CHECK(h.box->call("hook").outcome == Outcome::suspended);
        CHECK_THAT(h.box->suspend_reason(), ContainsSubstring("budget"));
    }
}

TEST_CASE("sandbox: coroutines cannot outlive a budget abort", "[scripting][escape]") {
    const Limits limits{.instruction_budget = 200'000};
    SECTION("resume swallows the error, the main thread keeps looping") {
        Harness h(Context::sim, limits);
        const auto result = h.run(R"(
            while true do
                local co = coroutine.create(function() while true do end end)
                coroutine.resume(co)
            end)");
        CHECK(result.outcome == Outcome::budget_exceeded);
    }
    SECTION("wrap inside pcall") {
        Harness h(Context::sim, limits);
        const auto result = h.run(R"(
            for i = 1, 1e9 do pcall(coroutine.wrap(function() while true do coroutine.yield() end end)) end
            oa4.effect('escaped', 1))");
        CHECK(result.outcome == Outcome::budget_exceeded);
        CHECK(h.stub.effects.empty());
    }
    SECTION("a coroutine created before the abort, resumed after it") {
        Harness h(Context::sim, limits);
        const auto result = h.run(R"(
            local spare = coroutine.wrap(function() while true do pcall(function() end) coroutine.yield() end end)
            pcall(function() while true do end end)
            for i = 1, 1e9 do pcall(spare) end
            oa4.effect('escaped', 1))");
        CHECK(result.outcome == Outcome::budget_exceeded);
        CHECK(h.stub.effects.empty());
    }
}

TEST_CASE("sandbox: string.rep and concatenation bombs hit the memory cap", "[scripting][escape]") {
    const Limits limits{.memory_cap = std::size_t{8} * 1024 * 1024};
    SECTION("one huge rep") {
        Harness h(Context::sim, limits);
        const auto result = h.run("local s = string.rep('x', 2^30)");  // 2^31 and more: 'resulting string too large'
        INFO(result.message);
        CHECK(result.outcome == Outcome::memory_exceeded);
        CHECK(h.box->suspended());
    }
    SECTION("rep inside pcall in a loop") {
        Harness h(Context::sim, limits);
        const auto result = h.run(R"(
            for i = 1, 1000 do pcall(string.rep, 'x', 1e8) end
            oa4.effect('escaped', 1))");
        CHECK(result.outcome == Outcome::memory_exceeded);
        CHECK(h.stub.effects.empty());
    }
    SECTION("doubling a string") {
        Harness h(Context::sim, limits);
        CHECK(h.run("local s = 'x' while true do s = s .. s end").outcome == Outcome::memory_exceeded);
    }
    SECTION("method syntax uses the wrapped rep too") {
        Harness h(Context::sim, limits);
        CHECK(h.run("local s = ('ab'):rep(1e9, ',')").outcome != Outcome::ok);
    }
    SECTION("empty pieces return at once instead of looping 2^62 times") {
        Harness h(Context::sim, limits);
        CHECK(h.eval("print(#string.rep('', 2^62), #string.rep('', 1e18, ''))") == "0\t0");
    }
    SECTION("a huge rep of a non-empty piece is charged, not run") {
        Harness h(Context::sim, limits);
        CHECK(h.run("local s = string.rep('ab', 2^62)").outcome != Outcome::ok);
    }
}

TEST_CASE("sandbox: C functions with hidden loops are charged to the budget", "[scripting][escape]") {
    const Limits limits{.instruction_budget = 1'000'000};
    Harness move(Context::sim, limits);
    CHECK(move.run("table.move({}, 1, 2^40, 2)").outcome == Outcome::budget_exceeded);
    Harness insert(Context::sim, limits);
    CHECK(insert.run("local t = setmetatable({}, {__len = function() return 2^50 end}) table.insert(t, 1, 'x')")
              .outcome == Outcome::budget_exceeded);
    Harness concat(Context::sim, limits);
    CHECK(concat.run("table.concat({}, '', 1, 2^50)").outcome == Outcome::budget_exceeded);
    Harness unpack(Context::sim, limits);
    CHECK(unpack.run("table.unpack({}, 1, 2^40)").outcome == Outcome::budget_exceeded);
    // Lua 5.5: table.create clears every slot it allocates.
    Harness create(Context::sim, limits);
    CHECK(create.run("table.create(2^30)").outcome == Outcome::budget_exceeded);
    Harness create_hash(Context::sim, limits);
    CHECK(create_hash.run("table.create(10, 2^30)").outcome == Outcome::budget_exceeded);
    Harness small(Context::sim, limits);
    CHECK(small.eval("local t = table.create(100) t[1] = 'x' print(#t)") == "1");
}

TEST_CASE("sandbox: Lua 5.5 language rules (ADR 0019)", "[scripting][escape]") {
    // Each failing chunk in a fresh state: three errors would suspend the mod.
    const auto error_of = [](const char* script) {
        Harness h;
        const auto result = h.run(script);
        CHECK(result.outcome == Outcome::error);
        return result.message;
    };
    Harness h;
    CHECK(h.eval("print(_VERSION)") == "Lua 5.5");
    // for loop variables are read-only; 'global' is a reserved word (LUA_COMPAT_GLOBAL=0).
    CHECK_THAT(error_of("for i = 1, 2 do i = i + 1 end"), ContainsSubstring("const variable 'i'"));
    CHECK_THAT(error_of("for k in pairs({}) do k = 1 end"), ContainsSubstring("const variable 'k'"));
    CHECK_THAT(error_of("local global = 1"), ContainsSubstring("near 'global'"));
    CHECK_THAT(error_of("local t = {} t.global = 1"), ContainsSubstring("near 'global'"));
    CHECK(h.eval("for i = 1, 2 do local i = i * 10 print(i) end") == "20");
    // global declarations: undeclared names become compile errors.
    CHECK(h.eval("global counter, print counter = 3 print(counter)") == "3");
    CHECK_THAT(error_of("global counter conut = 1"), ContainsSubstring("variable 'conut' not declared"));
    CHECK(h.eval("print(pcall(error))") == "false\t<no error object>");
}

TEST_CASE("sandbox: deterministic arithmetic rules", "[scripting][escape]") {
    Harness h;
    CHECK(h.eval("print(2^10, 2^-2, (-3)^3, 10^0)") == "1024.0\t0.25\t-27.0\t1.0");
    const auto root = h.run("local x = 2 print(x^0.5)");
    CHECK(root.outcome == Outcome::error);
    CHECK_THAT(root.message, ContainsSubstring("exponent must be an integer"));
    CHECK(h.run("print(2^0.5)").outcome == Outcome::error);  // constant folding goes through the same rule
    Harness nan;
    CHECK(nan.eval("local z = 0 print(z/z, -(z/z), 1/z, -1/z)") == "nan\tnan\tinf\t-inf");
    CHECK(nan.eval("print(string.format('%a %q', 1.0, 0.1))") == "0x1p+0 0x1.999999999999ap-4");
    Harness fmt;
    CHECK_THAT(fmt.run("local z = 0 print(string.format('%f', z/z))").message, ContainsSubstring("NaN"));
    Harness ui(Context::ui);
    CHECK(ui.run("local z = 0 print(string.format('%f', z/z))").ok());
}

// --- Security review M8.13: further escape and exhaustion attempts ------------------------------------------------

TEST_CASE("sandbox: pattern matching is charged to the budget (backtracking, scans)", "[scripting][escape]") {
    const Limits limits{.instruction_budget = 2'000'000};
    // Each case would run for minutes to years in plain Lua; charged, they end in a budget abort at once.
    for (const char* script : {
             // exponential backtracking: 30 nested quantifiers against a string without the final 'b'
             "string.find(string.rep('a', 30), string.rep('a*', 30) .. 'b')",
             // the same through gmatch and gsub, and with pcall around it
             "for _ in string.gmatch(string.rep('a', 30), string.rep('a*', 30) .. 'b') do end",
             "string.gsub(string.rep('a', 30), string.rep('a-', 30) .. 'b', '')",
             "while true do pcall(string.find, string.rep('a', 30), string.rep('a?', 30) .. 'b') end",
             // quadratic %b scans and back-references over a long subject
             "for _ in string.gmatch(string.rep('(', 200000), '%b()') do end",
             "string.find(string.rep('a', 200000), '(a*)%1b')",
             // plain find with a long needle that almost matches everywhere
             "string.find(string.rep('a', 1000000), string.rep('a', 100000) .. 'b', 1, true)",
         }) {
        Harness h(Context::sim, limits);
        const auto result = h.run(script);
        INFO(script << " -> " << result.message);
        CHECK(result.outcome == Outcome::budget_exceeded);
    }
    // Ordinary patterns stay cheap.
    Harness ok(Context::sim, limits);
    CHECK(ok.eval("print(('key = value'):match('^(%w+)%s*=%s*(%w+)$'))") == "key\tvalue");
    CHECK(ok.eval("print((string.rep('ab ', 10000):gsub('%s+', '')):len())") == "20000");
}

// --- Security re-review (M8.13, R1): string functions charged by length, strings capped ---------------------------

TEST_CASE("sandbox: string and utf8 functions are charged by length", "[scripting][escape]") {
    const Limits limits{.instruction_budget = 2'000'000};
    // Each loop calls a C function on a 1 MiB string; uncharged, every case ran for minutes (the review's utf8.len
    // reproducer froze the game). Charged by the bytes read or written, they end in a budget abort at once.
    const std::string big = "local s = string.rep('a', 1024 * 1024) ";
    for (const char* loop : {
             "for i = 1, 1e9 do local n = utf8.len(s) end",  // poc/utf8hang
             "while true do pcall(utf8.codepoint, s, 1, -1) end",
             "while true do local p = utf8.offset(s, -1) end",
             "while true do pcall(string.byte, s, 1, -1) end",
             "while true do local t = string.upper(s) end",
             "while true do local t = s:lower() end",
             "while true do local t = s:reverse() end",
             "while true do local t = s:sub(2) end",
             "while true do local t = string.format('%s', s) end",
             "while true do print(s) end",
             "while true do local t = s:sub(3) .. 'x' end",
             "while true do pcall(string.unpack, 'z', s) end",
             // one VM instruction compares two equal 1 MiB strings (lvm-compare-bytes.patch)
             "local b = string.rep('a', 1024 * 1024) while s == b do end",
             "local b = string.rep('a', 1024 * 1024) while s <= b do end",
             "local b = string.rep('a', 1024 * 1024) local t = {[s] = 1} while t[b] do end",
             "local c = string.rep('\\x80', 1024 * 1024 - 1) local f = utf8.codes('a' .. c) "
             "while true do pcall(f, c, 0) end",
         }) {
        Harness h(Context::ui, limits);
        const auto result = h.run(big + loop);
        INFO(loop << " -> " << result.message);
        CHECK(result.outcome == Outcome::budget_exceeded);
    }
    // Ordinary use stays cheap.
    Harness ok(Context::sim, limits);
    CHECK(ok.eval("local n = 0 for i = 1, 20000 do n = n + utf8.len('Gr\\u{FC}\\u{DF}e') + #('abc'):upper() end "
                  "print(n)") == "160000");
    CHECK(ok.eval("local n = 0 for _, c in utf8.codes('\\u{FC}ber') do n = n + 1 end print(n, ('xyz'):byte(-1))") ==
          "4\t122");
}

TEST_CASE("sandbox: a string longer than max_string is a memory abort", "[scripting][escape]") {
    for (const char* script : {
             "local s = string.rep('x', 1024 * 1024 + 1)",
             "local s = string.rep('x', 24 * 1024 * 1024)",  // the review's reproducer string
             "local s = string.rep('x', 512 * 1024) s = s .. s .. 'x'",
             "local s = string.rep('x', 700000) local t = {s, s} t = table.concat(t)",
             "local s = string.rep('x', 700000) for i = 1, 1000 do pcall(function() return s .. s end) end",
         }) {
        Harness h;
        const auto result = h.run(script);
        INFO(script << " -> " << result.message);
        CHECK(result.outcome == Outcome::memory_exceeded);
        CHECK_THAT(result.message, ContainsSubstring("per string"));
        CHECK(h.box->suspended());
    }
    Harness exact;
    CHECK(exact.eval("print(#string.rep('x', 1024 * 1024))") == "1048576");
    Harness small(Context::sim, Limits{.max_string = 1000});
    CHECK(small.eval("print(#string.rep('x', 1000))") == "1000");
    CHECK(small.run("local s = string.rep('x', 1001)").outcome == Outcome::memory_exceeded);
}

TEST_CASE("sandbox: string.pack options that differ between platforms are refused in the sim context",
          "[scripting][escape]") {
    // poc/packl: sizeof(long) is 4 on Windows and 8 on Linux and macOS.
    for (const char* call :
         {"string.packsize('l')", "string.pack('L', 1)", "string.unpack('<l', ('x'):rep(8))", "string.packsize('T')",
          "string.pack('!i4', 1)", "string.packsize('i4!')", "string.pack('Xl', 1)"}) {
        Harness sim;
        const auto result = sim.run(std::string("local x = ") + call);
        INFO(call << " -> " << result.message);
        CHECK(result.outcome == Outcome::error);
        CHECK_THAT(result.message, ContainsSubstring("differs between platforms"));
        Harness ui(Context::ui);
        CHECK(ui.run(std::string("local x = ") + call).ok());
    }
    Harness sized;
    CHECK(sized.eval("print(string.packsize('<i8I4!8j'), string.unpack('<i4', string.pack('<i4', -2)))") ==
          "24\t-2\t5");
}

TEST_CASE("sandbox: string.format rejects %n and oversized conversions", "[scripting][escape]") {
    for (const char* format : {"%n", "%999d", "%.999f", "%-099s", "%llld", "%0100d"}) {
        Harness h;
        const auto result = h.run(std::string("local x = string.format('") + format + "', 1)");
        INFO(format << " -> " << result.message);
        CHECK(result.outcome == Outcome::error);
    }
}

TEST_CASE("sandbox: error objects with metamethods never run host-side", "[scripting][escape]") {
    const Limits limits{.instruction_budget = 200'000};
    Harness h(Context::sim, limits);
    // The host turns error objects into text without metamethods; an endless __tostring is never called.
    const auto result = h.run(R"(error(setmetatable({}, {__tostring = function() while true do end end,
                                                         __index = function() while true do end end,
                                                         __concat = function() while true do end end})))");
    CHECK(result.outcome == Outcome::error);
    CHECK_THAT(result.message, ContainsSubstring("table value"));
    // Long or control-character error messages are cut and escaped before they reach logs, saves and windows.
    Harness long_message;
    const auto big = long_message.run("error(string.rep('x', 1000000) .. '\\n' .. 'forged log line')");
    CHECK(big.outcome == Outcome::error);
    CHECK(big.message.size() < 1100);
    Harness newline;
    const auto two = newline.run("error('one\\ntwo', 0)");
    CHECK(two.message == "one\\x0atwo");
}

TEST_CASE("sandbox: deep recursion ends in an error, not a crash", "[scripting][escape]") {
    for (const char* script : {
             "local function f(n) return f(n + 1) + 1 end f(1)",                                // Lua stack
             "local function f() return tostring(setmetatable({}, {__tostring = f})) end f()",  // through C
             "local t = setmetatable({}, {}) getmetatable(t).__index = function(s, k) return s[k] end local _ = t.x",
             "local function f(s) return (s:gsub('.', f)) end f('xx')",
             "local function f() local _, e = pcall(f) error(e, 0) end f()",  // a pcall at every level
             "local function f() local co = coroutine.wrap(f) return co() end f()",
             "local t = {} for i = 1, 100 do t[i] = i end table.sort(t, function(a, b) table.sort(t, "
             "function() error('deep') end) return a < b end)",
         }) {
        Harness h;
        const auto result = h.run(script);
        INFO(script << " -> " << result.message);
        CHECK(result.outcome != Outcome::ok);
        CHECK(result.outcome != Outcome::suspended);
    }
    // The deepest pcall catches "C stack overflow" and the chain returns normally; before the 8 MiB stack this
    // overflowed the 1 MiB Windows stack in debug builds and killed the process.
    Harness h;
    CHECK(h.run("local function f() return select(2, pcall(f)) end f()").ok());
}

TEST_CASE("sandbox: no way back to load, the registry or the host libraries", "[scripting][escape]") {
    Harness h;
    // Every table reachable from the globals, two levels deep: no load, dofile, debug, io, os or package.
    CHECK(h.eval(R"(
        local bad = {load = true, loadstring = true, dofile = true, loadfile = true, debug = true, io = true,
                     os = true, package = true, collectgarbage = true, dump = true, getregistry = true}
        local found = {}
        local seen = {}
        local function walk(t, path, depth)
            if seen[t] or depth > 2 then return end
            seen[t] = true
            for k, v in pairs(t) do
                if bad[k] then found[#found + 1] = path .. '.' .. tostring(k) end
                if type(v) == 'table' then walk(v, path .. '.' .. tostring(k), depth + 1) end
            end
        end
        walk(_G, '_G', 0)
        print(#found == 0 and 'clean' or table.concat(found, ' ')))") == "clean");
    // Replacing the script's environment only changes its own view.
    CHECK(h.eval("local _ENV = setmetatable({}, {__index = _G}) print(type(load), type(require))") == "nil\tfunction");
    // A required module runs in the sandbox too.
    h.files["scripts/probe.lua"] = "return {a = type(load), b = type(os), c = type(debug)}";
    CHECK(h.eval("local p = require('probe') print(p.a, p.b, p.c)") == "nil\tnil\tnil");
    // Coroutines keep counting: one created in an earlier call cannot run unbudgeted in a later one.
    Harness later(Context::sim, Limits{.instruction_budget = 200'000});
    REQUIRE(later.run("spin = coroutine.wrap(function() while true do end end)").ok());
    CHECK(later.box->call("spin").outcome == Outcome::budget_exceeded);
}
