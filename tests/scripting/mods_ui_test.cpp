// Lua API v1, ui context (M8.9): messages, Extras entries, dialogs and player commands through the M8.0 command
// layer, ui events, the read API on a snapshot, and what the ui context may not do.
#include "oa4/scripting/mods_ui.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <utility>
#include <vector>

#include "lua_api_test_util.hpp"

using namespace oa4;
using scripting::ModsUi;
using scripting::UiEvent;

namespace {

constexpr std::string_view kUi = R"lua(
local shown = 0
oa4.on("ui.screen_opened", function(ev) oa4.ui.message("screen", ev.name, ev.id, oa4.cash()) end)
oa4.on("ui.window_opened", function(ev) oa4.ui.message("window", ev.name, ev.id) end)
oa4.on("ui.message_shown", function(ev) shown = shown + 1; oa4.ui.message("count", shown) end)
oa4.ui.extras_entry("menu", function()
  oa4.ui.dialog{
    title = "title", text = "ask",
    fields = {{id = "amount", label = "amount", value = 50, min = 10, max = 100}},
    buttons = {{id = "ok", label = "ok"}, {id = "cancel", label = "cancel"}},
    on_close = function(button, values)
      if button == "ok" then oa4.commands.loan_take{amount = values.amount, term = 2} end
    end,
  }
end)
)lua";

const scripting::test::Files kTexts{{"screen", "SCREEN %1 %2 CASH %3"},
                                    {"window", "WINDOW %1 %2"},
                                    {"count", "SHOWN %1"},
                                    {"menu", "SUBSIDY SETTINGS"},
                                    {"title", "TITLE"},
                                    {"ask", "HOW MUCH?"},
                                    {"amount", "AMOUNT"},
                                    {"ok", "OK"},
                                    {"cancel", "CANCEL"}};

}  // namespace

TEST_CASE("ui context: messages, Extras entry, dialog and a player command", "[scripting][api][ui]") {
    std::vector<std::string> issued;
    ModsUi ui([&issued](std::string_view mod, const sim::cmd::Command& c) {
        issued.push_back(std::string(mod) + ": " + sim::cmd::to_string(c));
    });
    const scripting::CallResult r =
        ui.add_mod(scripting::test::mod("ui.mod", std::string(kUi), kTexts, "scripts/ui.lua"));
    INFO(r.message);
    REQUIRE(r.ok());

    sim::GameState state;
    state.cash = 123;
    ui.refresh(state);
    state.cash = 999;  // the scripts read the snapshot, not the live state
    ui.notify(UiEvent::screen_opened, "map", 3);
    ui.notify(UiEvent::window_opened, "bank", 7);
    ui.notify(UiEvent::message_shown, "DIALH.TXT", 5);
    const std::vector<scripting::UiMessage> messages = ui.take_messages();
    REQUIRE(messages.size() == 3);
    CHECK(messages[0].text == "SCREEN map 3 CASH 123");
    CHECK(messages[1].text == "WINDOW bank 7");
    CHECK(messages[2].text == "SHOWN 1");

    REQUIRE(ui.extras_entries().size() == 1);
    CHECK(ui.extras_entries()[0].label == "SUBSIDY SETTINGS");
    CHECK(ui.extras_entries()[0].mod == "ui.mod");
    CHECK_FALSE(ui.activate_extras(999));
    REQUIRE(ui.activate_extras(ui.extras_entries()[0].id));
    const std::vector<scripting::UiDialog> dialogs = ui.take_dialogs();
    REQUIRE(dialogs.size() == 1);
    const scripting::UiDialog& d = dialogs[0];
    CHECK(d.title == "TITLE");
    CHECK(d.text == "HOW MUCH?");
    REQUIRE(d.fields.size() == 1);
    CHECK(d.fields[0].label == "AMOUNT");
    CHECK(d.fields[0].value == 50);
    REQUIRE(d.buttons.size() == 2);
    CHECK(d.buttons[1].label == "CANCEL");

    CHECK_FALSE(ui.close_dialog(d.id, "maybe"));
    CHECK_FALSE(ui.close_dialog(d.id + 100, "ok"));
    const std::pair<std::string, std::int64_t> values[] = {{"amount", 500}};
    CHECK(ui.close_dialog(d.id, "ok", values));  // clamped to 100
    CHECK_FALSE(ui.close_dialog(d.id, "ok"));    // already closed
    REQUIRE(issued.size() == 1);
    CHECK(issued[0] == "ui.mod: loan_take amount=100 term=2");
    CHECK(ui.sandbox("ui.mod")->error_count() == 0);
}

TEST_CASE("ui context: limits - commands are checked, no effects, no sim hooks", "[scripting][api][ui]") {
    std::vector<std::string> issued;
    ModsUi ui(
        [&issued](std::string_view /*mod*/, const sim::cmd::Command& c) { issued.push_back(sim::cmd::to_string(c)); });
    REQUIRE(ui.add_mod(scripting::test::mod("ui.limits", R"lua(
assert(not pcall(oa4.cash))  -- no snapshot yet
assert(oa4.economy.book == nil and oa4.storage == nil and oa4.filter == nil and oa4.random == nil)
assert(not pcall(oa4.on, "time.day", function() end))
assert(not pcall(oa4.on, "game.init", function() end))
assert(not pcall(oa4.commands.loan_take, {nope = 1}))
assert(not pcall(oa4.commands.loan_take, {amount = 1.5}))
assert(not pcall(oa4.commands.loan_take, 5))
assert(oa4.commands.no_such_command == nil)
assert(not pcall(oa4.ui.dialog, {}))
assert(not pcall(oa4.ui.dialog, {title = "t", fields = {{id = "a", label = "a", min = 5, max = 1}}}))
oa4.commands.set_speed{speed = 10}
oa4.commands.bank_open()
local id = oa4.ui.dialog{title = "t"}
assert(type(id) == "number")
assert(math.sin(0) == 0)  -- the full math library
)lua",
                                            {}, "scripts/ui.lua"))
                .ok());
    REQUIRE(issued.size() == 2);
    CHECK(issued[0] == "set_speed speed=10");
    CHECK(issued[1] == "bank_open");
    const std::vector<scripting::UiDialog> dialogs = ui.take_dialogs();
    REQUIRE(dialogs.size() == 1);
    REQUIRE(dialogs[0].buttons.size() == 1);  // the default OK button
    CHECK(dialogs[0].title == "[t]");         // a text key without a text
    CHECK(ui.close_dialog(dialogs[0].id, "ok"));
}
