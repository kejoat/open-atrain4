// Editor scripts (#242, script.hpp): parsing, the steps on a blank map (no game data: preview graphics and the
// synthetic tables), a brush, picture-list choices by index and the failures with their line numbers.
#include "oa4/editor_ui/script.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/editor_ui/choices.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/editor_ui/shell.hpp"

using namespace oa4;
using Catch::Matchers::ContainsSubstring;

namespace {

const editor_ui::PreviewSet& preview_set() {
    static const editor_ui::PreviewSet set = editor_ui::make_preview_set();
    return set;
}

editor_ui::EditorResources resources() {
    editor_ui::EditorResources r;
    r.graphics = &preview_set().graphics;
    r.view_tables = preview_set().tables;
    r.palette = preview_set().palette;
    r.tables.transport = sim::test::make_build_tables();
    r.preview = true;
    return r;
}

// Records what the loop would do.
struct FakeHost final : editor_ui::ScriptHost {
    std::uint64_t waited = 0;
    std::vector<std::pair<std::filesystem::path, bool>> shots;
    void wait_frames(std::uint64_t n) override { waited += n; }
    bool shot(const std::filesystem::path& file, bool window) override {
        shots.emplace_back(file, window);
        return true;
    }
};

// Runs all steps; returns the first failure as "line N: reason", empty when all passed.
std::string run(editor_ui::EditorShell& shell, FakeHost& host, const std::string& text) {
    std::string error;
    const auto script = editor_ui::parse_script(text, error);
    REQUIRE(script.has_value());
    REQUIRE(error.empty());
    for (const editor_ui::ScriptStep& step : script->steps) {
        if (const std::string why = editor_ui::run_script_step(shell, host, step); !why.empty()) {
            return "line " + std::to_string(step.line) + ": " + why;
        }
    }
    return {};
}

}  // namespace

TEST_CASE("editor script: lines are parsed with comments and blank lines, bad lines name their number",
          "[editor_ui][script]") {
    std::string error;
    const auto ok =
        editor_ui::parse_script("# a comment\n\n{\"do\":\"undo\"}\r\n  {\"cmd\":\"set_map_name\"}\n", error);
    REQUIRE(ok.has_value());
    REQUIRE(ok->steps.size() == 2);
    CHECK(ok->steps[0].line == 3);
    CHECK(ok->steps[1].line == 4);

    CHECK_FALSE(editor_ui::parse_script("{\"do\":\"undo\"}\n{\"do\":\n", error).has_value());
    CHECK_THAT(error, ContainsSubstring("line 2"));
    CHECK_FALSE(editor_ui::parse_script("[1, 2]\n", error).has_value());
    CHECK_THAT(error, ContainsSubstring("line 1"));
    CHECK_FALSE(editor_ui::parse_script("{\"x\":1}\n", error).has_value());
}

TEST_CASE("editor script: tool, brush, drag, undo and screenshots on a blank map", "[editor_ui][script]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::en, .autosave = false});
    shell.new_blank(1);
    FakeHost host;
    const std::string text = R"(# a brush stroke and its undo
{"do":"tool","name":"ground"}
{"do":"brush","size":3}
{"do":"expect","tool":"ground","brush":3}
{"do":"pick","list":"ground","index":1}
{"do":"drag","x":20,"y":20,"x2":24,"y2":20}
{"do":"expect","dirty":true}
{"do":"frames","n":2}
{"do":"panel","name":"history"}
{"do":"shot","file":"map.png"}
{"do":"shot","file":"window.png","window":true}
{"do":"scale","percent":150}
{"do":"undo"}
{"do":"redo"}
)";
    const std::string failure = run(shell, host, text);
    CHECK(failure == "");
    CHECK(shell.brush() == 3);
    CHECK(shell.ui_scale_setting() == 150);
    CHECK(host.waited == 2);
    REQUIRE(host.shots.size() == 2);
    CHECK(host.shots[0] == std::pair{std::filesystem::path{"map.png"}, false});
    CHECK(host.shots[1] == std::pair{std::filesystem::path{"window.png"}, true});
}

TEST_CASE("editor script: picture-list choices by index and editor commands in the journal format",
          "[editor_ui][script]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::en, .autosave = false});
    shell.new_blank(1);
    REQUIRE(shell.document() != nullptr);
    FakeHost host;

    // Every ground tile maps to the choice list's value; the stage list drives the forest stage.
    const auto types = editor_ui::ground_choices(editor_ui::Lang::en);
    REQUIRE(types.size() >= 3);
    for (std::size_t i = 0; i < types.size(); ++i) {
        INFO("tile " << i);
        CHECK(run(shell, host, "{\"do\":\"pick\",\"list\":\"ground\",\"index\":" + std::to_string(i) + "}\n").empty());
        CHECK(static_cast<std::int32_t>(shell.catalogue().ground_surface()) == types[i].value);
    }
    CHECK(run(shell, host,
              "{\"do\":\"pick\",\"list\":\"ground\",\"index\":2}\n{\"do\":\"pick\",\"list\":\"stage\","
              "\"index\":1}\n")
              .empty());
    CHECK(shell.catalogue().forest_stage() == 1);

    // Station types and slope variants set the transport tool's settings.
    const auto stations = editor_ui::station_choices(shell.document()->network().tables, false, editor_ui::Lang::en);
    REQUIRE(stations.size() > 2);
    CHECK(run(shell, host, "{\"do\":\"pick\",\"list\":\"station\",\"index\":2}\n").empty());
    CHECK(shell.transport_tool().settings().station_type == stations[2].value);
    CHECK(run(shell, host, "{\"do\":\"tool\",\"name\":\"road\"}\n{\"do\":\"pick\",\"list\":\"slope\",\"index\":3}\n")
              .empty());
    CHECK(shell.transport_tool().settings().slope_variant == 4);

    // An editor command in the journal's own format is one undo step.
    const std::string before = shell.document()->state_hash();
    CHECK(run(shell, host, "{\"cmd\":\"set_height\",\"x\":10,\"y\":10,\"height\":16}\n").empty());
    CHECK(shell.document()->state_hash() != before);
    CHECK(run(shell, host, "{\"do\":\"undo\"}\n").empty());
    CHECK(shell.document()->state_hash() == before);
}

TEST_CASE("editor script: a failing step reports its line and why", "[editor_ui][script]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::en, .autosave = false});
    shell.new_blank(1);
    FakeHost host;
    CHECK_THAT(run(shell, host, "{\"do\":\"tool\",\"name\":\"nothing\"}\n"), ContainsSubstring("line 1"));
    CHECK_THAT(run(shell, host, "\n{\"do\":\"click\",\"x\":500,\"y\":1}\n"), ContainsSubstring("outside the map"));
    CHECK_THAT(run(shell, host, "{\"do\":\"click\",\"y\":1}\n"), ContainsSubstring("\"x\""));
    CHECK_THAT(run(shell, host, "{\"do\":\"pick\",\"list\":\"ground\",\"index\":99}\n"), ContainsSubstring("no such"));
    CHECK_THAT(run(shell, host, "{\"do\":\"pick\",\"list\":\"station\",\"index\":99}\n"), ContainsSubstring("entries"));
    CHECK_THAT(run(shell, host, "{\"do\":\"pick\",\"list\":\"bogus\",\"index\":0}\n"),
               ContainsSubstring("unknown list"));
    CHECK_THAT(run(shell, host, "{\"do\":\"panel\",\"name\":\"bogus\"}\n"), ContainsSubstring("unknown panel"));
    CHECK_THAT(run(shell, host, "{\"do\":\"expect\",\"tool\":\"rail\"}\n"), ContainsSubstring("expected tool rail"));
    CHECK_THAT(run(shell, host, "{\"do\":\"dance\"}\n"), ContainsSubstring("unknown step"));
    CHECK_THAT(run(shell, host, "{\"do\":\"undo\"}\n"), ContainsSubstring("nothing to undo"));
    CHECK(run(shell, host, "{\"do\":\"undo\",\"allow_refusal\":true}\n").empty());
}

TEST_CASE("editor script: a bus 21..30 is bought in slot 52, and undo / redo keep it (#382)", "[editor_ui][script]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::en, .autosave = false});
    shell.new_blank(1);
    FakeHost host;
    const editor::Command buy = editor::SimCommand{sim::cmd::VehicleBuy{.slot = 52, .model = 43, .cars = 1}};
    const std::string line = editor::to_json(buy).dump(false) + "\n";
    CHECK(run(shell, host, line).empty());
    const auto& net = shell.document()->network();
    CHECK(net.vehicles[52].model == 43);
    CHECK(net.extra_buses_used());
    CHECK(run(shell, host, "{\"do\":\"undo\"}\n").empty());
    CHECK(net.vehicles[52].model == 0);
    CHECK_FALSE(net.extra_buses_used());
    CHECK(run(shell, host, "{\"do\":\"redo\"}\n").empty());
    CHECK(net.vehicles[52].model == 43);
}
