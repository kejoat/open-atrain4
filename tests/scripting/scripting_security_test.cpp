// Security review M8.13: host-side limits of the Lua API (texts into windows, ui queues, effects, storage) and the
// log sanitizer, on synthetic mods only.
#include <lauxlib.h>
#include <lua.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "lua_api_test_util.hpp"
#include "oa4/core/log.hpp"
#include "oa4/scripting/lua_hooks.hpp"
#include "oa4/scripting/mods_ui.hpp"
#include "oa4/scripting/storage.hpp"
#include "scripting_test_util.hpp"

using namespace oa4;
using Catch::Matchers::ContainsSubstring;
using scripting::Outcome;

TEST_CASE("texts: format_text output is capped", "[scripting][security]") {
    const std::string arg(100'000, 'x');
    const std::string text = scripting::format_text("%1%1%1%1%1%1%1%1%1%1", {arg});
    CHECK(text.size() == scripting::kMaxTextBytes);
    CHECK(scripting::format_text("A %1 B %% %2", {"1", "2"}) == "A 1 B % 2");
}

TEST_CASE("log: untrusted text cannot forge lines and is cut", "[core][log][security]") {
    CHECK(log::untrusted("a\nb\r\x1b[31mc\td") == "a\\x0ab\\x0d\\x1b[31mc\td");
    const std::string cut = log::untrusted(std::string(5000, 'y'), 100);
    CHECK(cut.starts_with(std::string(100, 'y')));
    CHECK_THAT(cut, ContainsSubstring("(5000 bytes)"));
    // Not cut inside a UTF-8 sequence: "ä" is two bytes.
    CHECK(log::untrusted("\xC3\xA4\xC3\xA4", 3) == "\xC3\xA4...(4 bytes)");
    CHECK(log::untrusted("\xC3\xA4"
                         "b",
                         2) == "\xC3\xA4...(3 bytes)");
}

TEST_CASE("ui context: messages, Extras entries and dialogs are bounded", "[scripting][api][ui][security]") {
    constexpr std::string_view kFlood = R"lua(
oa4.ui.message(string.rep("k", 100000))  -- unknown key: shown as "[key]", cut
local n = 0
for i = 1, 100 do if pcall(oa4.ui.message, "long", string.rep("y", 100000)) then n = n + 1 end end
assert(n == 31, "messages: " .. n)
local e = 0
for i = 1, 100 do if pcall(oa4.ui.extras_entry, "menu", function() end) then e = e + 1 end end
assert(e == 16, "extras: " .. e)
local fields = {}
for i = 1, 100000 do fields[i] = {id = "f" .. i, label = "x"} end
assert(not pcall(oa4.ui.dialog, {title = "t", fields = fields}))
assert(not pcall(oa4.ui.dialog, {title = string.rep("t", 5000)}))
assert(not pcall(oa4.ui.dialog, {title = "t", buttons = {{id = string.rep("b", 100), label = "x"}}}))
local d = 0
for i = 1, 10 do if pcall(oa4.ui.dialog, {title = "t"}) then d = d + 1 end end
assert(d == 4, "dialogs: " .. d)
)lua";
    scripting::ModsUi ui([](std::string_view, const sim::cmd::Command&) {});
    const scripting::CallResult r = ui.add_mod(scripting::test::mod(
        "ui.flood", std::string(kFlood), {{"long", "LONG %1"}, {"menu", "MENU"}, {"t", "T"}}, "scripts/ui.lua"));
    INFO(r.message);
    REQUIRE(r.ok());
    const auto messages = ui.take_messages();
    REQUIRE(messages.size() == 32);
    CHECK(messages[0].text.size() == 66);  // "[" + 64 characters + "]"
    for (const auto& m : messages) {
        CHECK(m.text.size() <= scripting::kMaxTextBytes);
    }
    CHECK(ui.extras_entries().size() == 16);
    CHECK(ui.take_dialogs().size() == 4);
}

TEST_CASE("ui context: control characters in arguments do not cut window texts", "[scripting][api][ui][security]") {
    scripting::ModsUi ui([](std::string_view, const sim::cmd::Command&) {});
    const scripting::CallResult r = ui.add_mod(
        scripting::test::mod("ui.ctl", "oa4.ui.message('m', 'A\\0B\\nC')", {{"m", "X %1 Y"}}, "scripts/ui.lua"));
    REQUIRE(r.ok());
    const auto messages = ui.take_messages();
    REQUIRE(messages.size() == 1);
    CHECK(messages[0].text == "X A?B?C Y");
}

namespace {

struct CountingSink final : sim::EffectSink {
    int commits = 0;
    bool commit(std::string_view /*mod*/, std::span<const sim::Effect> /*effects*/, std::string& /*error*/) override {
        ++commits;
        return true;
    }
};

}  // namespace

TEST_CASE("sim context: a handler cannot pile up effects in host memory", "[scripting][api][security]") {
    scripting::LuaModHooks hooks;
    const scripting::CallResult r = hooks.add_mod("test.flood", scripting::test::files({{"scripts/main.lua", R"lua(
oa4.on("test.flood.go", function()
  for i = 1, 10000000 do oa4.economy.book("buses", "income", 1) end
end)
)lua"}}));
    INFO(r.message);
    REQUIRE(r.ok());
    CountingSink sink;
    sim::GameState state;
    hooks.run_event({.id = sim::HookId::mod_event, .args = {}, .name = "test.flood.go", .depth = 0}, state, sink);
    CHECK(sink.commits == 0);  // the handler failed at effect 257: nothing is applied
}

TEST_CASE("storage: long keys and huge tables are refused before they are copied", "[scripting][storage][security]") {
    scripting::test::Harness h;
    REQUIRE(h.run("long_key = {[string.rep('k', 70000)] = 1}"
                  " many = {} for i = 1, 200000 do many[i] = true end")
                .ok());
    for (const char* name : {"long_key", "many"}) {
        const auto result = h.box->protect("storage", [name](lua_State* lua) {
            lua_getglobal(lua, name);
            (void)scripting::storage_text(lua, -1);
        });
        INFO(name << ": " << result.message);
        CHECK(result.outcome == Outcome::error);
    }
}

// --- Security re-review (M8.13): R2 command flood, R3 dialog re-entrancy and chains --------------------------------

TEST_CASE("ui context: a call issues at most 64 player commands", "[scripting][api][ui][security]") {
    // poc/cmdflood: 300,000 commands from one main chunk.
    constexpr std::string_view kFlood = R"lua(
local n = 0
for i = 1, 300000 do
  if not pcall(oa4.commands.set_pause, {paused = 1}) then break end
  n = n + 1
end
assert(n == 64, "commands: " .. n)
oa4.ui.extras_entry("menu", function()
  for i = 1, 64 do oa4.commands.set_pause({paused = 0}) end
  oa4.commands.set_pause({paused = 0})  -- the 65th: an error
end)
)lua";
    std::size_t issued = 0;
    scripting::ModsUi ui([&issued](std::string_view, const sim::cmd::Command&) { ++issued; });
    const scripting::CallResult r =
        ui.add_mod(scripting::test::mod("ui.cmdflood", std::string(kFlood), {{"menu", "MENU"}}, "scripts/ui.lua"));
    INFO(r.message);
    REQUIRE(r.ok());
    CHECK(issued == 64);
    REQUIRE(ui.extras_entries().size() == 1);
    CHECK(ui.activate_extras(ui.extras_entries()[0].id));  // a new call: 64 more, then the error
    CHECK(issued == 128);
    CHECK(ui.sandbox("ui.cmdflood")->error_count() == 1);
}

TEST_CASE("ui context: dialogs cannot bypass their limit by re-entrancy", "[scripting][api][ui][security]") {
    // poc/dlgnest: the spec's "title" lookup ran __index, which opened further dialogs before the first was counted.
    constexpr std::string_view kNest = R"lua(
local opened = 0
local depth = 0
local function spec()
  return setmetatable({}, {__index = function(t, k)
    if k == "title" then
      depth = depth + 1
      if depth < 150 then
        if pcall(oa4.ui.dialog, spec()) then opened = opened + 1 end
      end
      return "t"
    end
  end})
end
local ok = pcall(oa4.ui.dialog, spec())
assert(not ok and depth == 0, "metamethods ran: " .. depth)
local d = 0
for i = 1, 10 do if pcall(oa4.ui.dialog, {title = "t"}) then d = d + 1 end end
assert(d == 4, "dialogs: " .. d)
)lua";
    scripting::ModsUi ui([](std::string_view, const sim::cmd::Command&) {});
    const scripting::CallResult r =
        ui.add_mod(scripting::test::mod("ui.dlgnest", std::string(kNest), {{"t", "T"}}, "scripts/ui.lua"));
    INFO(r.message);
    REQUIRE(r.ok());
    CHECK(ui.take_dialogs().size() == 4);
}

TEST_CASE("ui context: a chain of dialogs from on_close ends", "[scripting][api][ui][security]") {
    constexpr std::string_view kChain = R"lua(
local function again() oa4.ui.dialog({title = "t", on_close = again}) end
again()
)lua";
    scripting::ModsUi ui([](std::string_view, const sim::cmd::Command&) {});
    const scripting::CallResult r =
        ui.add_mod(scripting::test::mod("ui.chain", std::string(kChain), {{"t", "T"}}, "scripts/ui.lua"));
    INFO(r.message);
    REQUIRE(r.ok());
    int shown = 0;
    for (std::vector<scripting::UiDialog> open = ui.take_dialogs(); !open.empty() && shown < 1000;
         open = ui.take_dialogs()) {
        ++shown;
        REQUIRE(open.size() == 1);
        CHECK(ui.close_dialog(open[0].id, "ok"));
    }
    CHECK(shown == 17);  // the first dialog and 16 in a row from on_close
    CHECK(ui.sandbox("ui.chain")->error_count() == 1);
}
