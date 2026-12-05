// The static checks of `mod check` (scripting/lua_lint.hpp, roadmap M8.14): one good and one bad source per rule,
// comments and strings ignored, locals shadowing the globals, the context split and the literal text keys.
#include "oa4/scripting/lua_lint.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>
#include <vector>

using namespace oa4::scripting;

namespace {

// "rule@line" of every finding, in order.
std::vector<std::string> rules_of(std::string_view source, Context context = Context::sim) {
    std::vector<std::string> out;
    for (const LintFinding& f : lint_lua(source, context).findings) {
        out.push_back(std::string(f.rule) + "@" + std::to_string(f.line));
    }
    return out;
}

using Found = std::vector<std::string>;

}  // namespace

TEST_CASE("lua lint: the rule list is complete and has a reference table", "[scripting][lint]") {
    for (const LintRule& r : lint_rules()) {
        CHECK(find_lint_rule(r.id) == &r);
        CHECK_FALSE(r.summary.empty());
        CHECK(lint_rules_markdown().find("| `" + std::string(r.id) + "` |") != std::string::npos);
    }
    CHECK(find_lint_rule("no-such-rule") == nullptr);
}

TEST_CASE("lua lint: functions the sandbox does not have", "[scripting][lint]") {
    CHECK(rules_of("local t = os.time()\nio.write('x')") == Found{"no-library@1", "no-library@2"});
    CHECK(rules_of("load('x')\nlocal f = string.dump\ncollectgarbage()") ==
          Found{"no-function@1", "no-function@2", "no-function@3"});
    CHECK(rules_of("local r = math.random(1, 6)\nlocal s = math.sin(1)") == Found{"sim-math@1", "sim-math@2"});
    // The ui context has the full math library, but not os.
    CHECK(rules_of("local r = math.random(1, 6)\nlocal t = os.clock()", Context::ui) == Found{"no-library@2"});
    // Fields, table keys, methods, comments and strings are not the globals.
    CHECK(rules_of("local t = { os = 1, load = 2 }\nlocal x = t.os + t.load\n-- os.time()\nlocal s = 'io.write'\n"
                   "--[[ math.random() ]] local u = [==[ load() ]==]\nlocal m = math.floor(3)")
              .empty());
    // A local of the same name shadows the global.
    CHECK(rules_of("local function load(x) return x end\nload(1)").empty());
}

TEST_CASE("lua lint: oa4 names, commands and rule keys", "[scripting][lint]") {
    CHECK(rules_of("oa4.on('time.month', function(ev) oa4.economy.book('trains', 'income', 1) end)\n"
                   "local s = oa4.storage.anything.deep\nlocal v = oa4.mod.settings.bonus")
              .empty());
    CHECK(rules_of("oa4.economy.bok('trains', 'income', 1)\nlocal x = oa4.nothing") ==
          Found{"unknown-api@1", "unknown-api@2"});
    // ui functions in a sim script and the other way round.
    CHECK(rules_of("oa4.ui.message('hello')") == Found{"unknown-api@1"});
    CHECK(rules_of("oa4.messages.show('hello')", Context::ui) == Found{"unknown-api@1"});
    CHECK(rules_of("oa4.commands.loan_take{amount = 1000, term = 1}\noa4.commands.loan_steal{}", Context::ui) ==
          Found{"unknown-command@2"});
    CHECK(rules_of("oa4.commands.loan_take{amount = 1}") == Found{"unknown-api@1"});
    CHECK(rules_of("local a = oa4.rules.get('economy.no_such_key')\nlocal b = oa4.rules.get(name)") ==
          Found{"rule-key@1"});
}

TEST_CASE("lua lint: floats and pairs over storage in the sim context", "[scripting][lint]") {
    CHECK(rules_of("local a = 7 // 2\nlocal b = 0x10 + 1000").empty());
    CHECK(rules_of("local a = 7 / 2\nlocal b = 0.5\nlocal c = 1e6") ==
          Found{"float-division@1", "float-literal@2", "float-literal@3"});
    CHECK(rules_of("local a = 7 / 2", Context::ui).empty());
    CHECK(rules_of("for k, v in pairs(oa4.storage.list) do end\nfor k, v in pairs(t) do end") ==
          Found{"pairs-storage@1"});
}

TEST_CASE("lua lint: game state kept outside oa4.storage", "[scripting][lint]") {
    const std::string_view source = R"(local count = 0
local cache = {}
local settings = oa4.mod.settings
oa4.on("game.load", function(ctx)
  cache = {}
  cache.ready = true
end)
oa4.on("time.day", function(ev)
  count = count + 1
  if count > settings.limit then
    cache.hits = (cache.hits or 0) + 1
    table.insert(cache, ev.day)
  end
  local local_only = 1
  local_only = 2
end)
local function helper(count)
  count = count + 1
  return count
end
)";
    CHECK(rules_of(source) == Found{"state-outside-storage@9", "state-outside-storage@11", "state-outside-storage@12"});
    // Top-level code itself may set its locals.
    CHECK(rules_of("local n = 0\nn = 5\nif n > 1 then n = 2 end").empty());
}

TEST_CASE("lua lint: text keys and unterminated strings", "[scripting][lint]") {
    const LintResult r =
        lint_lua("oa4.messages.show('paid', 10)\nlocal t = oa4.text \"hello\"\noa4.text(key)", Context::sim);
    REQUIRE(r.text_keys.size() == 2);
    CHECK(r.text_keys[0].key == "paid");
    CHECK(r.text_keys[0].function == "oa4.messages.show");
    CHECK(r.text_keys[1].key == "hello");
    CHECK(r.text_keys[1].line == 2);
    CHECK(rules_of("local a = 1\nlocal s = 'never ends\nlocal b = 2") == Found{"unterminated@2"});
    CHECK(rules_of("--[[ open comment\n\nos.time()") == Found{"unterminated@1"});
}
