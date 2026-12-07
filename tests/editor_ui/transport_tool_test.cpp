// The rail, road, station and demolish tools in the editor shell (M9.7): a drag or click is one undo step, the right
// button removes, the format-tier edits need the "format only" strictness, refusals reach the status line and the
// cursor preview shows the cells the command would change.
#include "oa4/editor_ui/transport_tool.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/editor_ui/shell.hpp"

using namespace oa4;
using render::Point;
namespace tr = sim::transport;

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

Point step(const editor::Document& doc, Point c, int d, int n = 1) {
    for (int k = 0; k < n; ++k) {
        const tr::Cell p = tr::neighbour(doc.network().tables, c.x, c.y, d);
        c = {p.x, p.y};
    }
    return c;
}

}  // namespace

TEST_CASE("transport tools: a drag is one undo step, the right button removes", "[editor_ui][transport]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    shell.set_tool(editor_ui::Tool::rail);
    auto& doc = *shell.document();
    const std::string blank_hash = doc.state_hash();

    const Point a{40, 40};
    const Point b = step(doc, a, 5, 4);
    CHECK(shell.transport_level(a) == 3);  // the ground level without a working level
    REQUIRE(shell.transport_drag(a, b));
    CHECK(doc.history().cursor() == 1);
    for (int k = 0; k <= 4; ++k) {
        const Point c = step(doc, a, 5, k);
        CHECK(doc.map().track_sprite(c.x, c.y, 3) == 0x41);
    }
    // Remove the middle three cells with the right button.
    REQUIRE(shell.transport_drag(step(doc, a, 5, 1), step(doc, a, 5, 3), true));
    CHECK(doc.history().cursor() == 2);
    CHECK(doc.map().track_sprite(step(doc, a, 5, 2).x, step(doc, a, 5, 2).y, 3) == tr::kNoSprite);
    REQUIRE(shell.undo());
    REQUIRE(shell.undo());
    CHECK(doc.state_hash() == blank_hash);

    // The road tool drags only along the axes; a refused start reaches the status line and adds no step: in words,
    // the command's own message only in expert mode (#71).
    shell.set_tool(editor_ui::Tool::road);
    shell.transport_tool().settings().road = editor_ui::TrackMode::bridge;
    CHECK_FALSE(shell.transport_drag({60, 60}, {60, 66}));  // bridges need level 4 or higher
    CHECK(doc.history().cursor() == 0);
    CHECK(shell.status().find("track_drag") == std::string::npos);
    CHECK_FALSE(shell.status().empty());
    shell.set_expert(true);
    CHECK_FALSE(shell.transport_drag({60, 60}, {60, 66}));
    CHECK(shell.status().find("track_drag") != std::string::npos);
}

TEST_CASE("transport tools: the cursor preview is a dry run", "[editor_ui][transport]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    shell.set_tool(editor_ui::Tool::rail);
    auto& doc = *shell.document();
    const std::string hash = doc.state_hash();
    const auto& tool = shell.transport_tool();
    const editor_ui::TransportPreview& p =
        tool.preview(doc, editor_ui::Tool::rail, {40, 40}, step(doc, {40, 40}, 5, 3), 3, false);
    CHECK(p.ok);
    CHECK(p.cells.size() == 4);
    CHECK(doc.state_hash() == hash);
    shell.set_cursor(Point{40, 40});
    CHECK_FALSE(shell.overlay_shapes().empty());
}

TEST_CASE("transport tools: portals and raw pieces need the format tier", "[editor_ui][transport]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    shell.set_tool(editor_ui::Tool::rail);
    shell.set_expert(true);  // portals, raw pieces and the strictness choice are expert-mode tools (#71)
    auto& doc = *shell.document();
    auto& s = shell.transport_tool().settings();
    s.rail = editor_ui::TrackMode::portal;
    CHECK_FALSE(shell.transport_click({0, 10}));
    CHECK(doc.history().cursor() == 0);
    CHECK(shell.status().find("format only") != std::string::npos);
    s.strictness = editor::Strictness::format_only;
    REQUIRE(shell.transport_click({0, 10}));
    CHECK(doc.map().track_sprite(0, 10, 3) == 0x08);
    // Removing a portal is allowed in both tiers.
    s.strictness = editor::Strictness::game_rules;
    REQUIRE(shell.transport_click({0, 10}, true));
    CHECK(doc.map().track_sprite(0, 10, 3) == tr::kNoSprite);
    s.rail = editor_ui::TrackMode::piece;
    s.piece = 0x50;
    CHECK_FALSE(shell.transport_click({20, 20}));
    s.strictness = editor::Strictness::format_only;
    REQUIRE(shell.transport_click({20, 20}));
    CHECK(doc.network().ap[0] == 20);
    const auto info = shell.crash_info();
    CHECK(std::ranges::any_of(info, [](const auto& kv) { return kv.first == "editor.strictness"; }));
}

TEST_CASE("transport tools: station, expand, rename and demolish", "[editor_ui][transport]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    const Point cursor{40, 40};
    const Point row = step(doc, cursor, 7);
    shell.set_tool(editor_ui::Tool::rail);
    REQUIRE(shell.transport_drag(row, step(doc, row, 5, 4)));

    shell.set_tool(editor_ui::Tool::station);
    auto& s = shell.transport_tool().settings();
    s.station = editor_ui::StationMode::station;
    s.station_type = 5;  // large: the game's window 86 has EXPAND / REDUCE
    REQUIRE(shell.transport_click(cursor));
    REQUIRE(doc.network().stations.active(0));
    s.station = editor_ui::StationMode::expand;
    REQUIRE(shell.transport_click(row));
    CHECK(doc.network().stations.byte(0, 0x3A) == 0x75);
    REQUIRE(shell.transport_click(row, true));  // the right button reduces
    CHECK(doc.network().stations.byte(0, 0x3A) == 0x01);
    REQUIRE(shell.run_panel_command(editor::SetStopName{.bus = 0, .record = 0, .name = "Hauptbahnhof"}, "rename"));
    CHECK(doc.network().stations.byte(0, 0x10) == 'H');
    const auto steps = doc.history().cursor();

    // Demolish: the station goes with the station tool's remove mode, then the plain rail it leaves.
    shell.set_tool(editor_ui::Tool::demolish);
    REQUIRE(shell.transport_click(row));
    CHECK_FALSE(doc.network().stations.active(0));
    CHECK(doc.history().cursor() == steps + 1);
    REQUIRE(shell.transport_click(row));
    CHECK(doc.map().track_sprite(row.x, row.y, 3) == tr::kNoSprite);
    CHECK_FALSE(shell.transport_click({100, 100}));
}

TEST_CASE("transport tools: a small station keeps its size (#66)", "[editor_ui][transport]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    const Point cursor{40, 40};
    const Point row = step(doc, cursor, 7);
    shell.set_tool(editor_ui::Tool::rail);
    REQUIRE(shell.transport_drag(row, step(doc, row, 5, 4)));
    shell.set_tool(editor_ui::Tool::station);
    auto& s = shell.transport_tool().settings();
    s.station = editor_ui::StationMode::station;
    s.station_type = 1;  // small (country) station: window 85 without stage buttons
    REQUIRE(shell.transport_click(cursor));
    s.station = editor_ui::StationMode::expand;
    // Game rules: neither EXPAND nor REDUCE (the reason in words).
    CHECK_FALSE(shell.transport_click(row));
    CHECK(shell.status().find("behält seine Größe") != std::string::npos);
    CHECK(doc.network().stations.byte(0, 0x3A) == 0x01);
    // Format only: still no EXPAND (no shipped map has one) ...
    s.strictness = editor::Strictness::format_only;
    CHECK_FALSE(shell.transport_click(row));
    // ... but REDUCE repairs a small station expanded by an older editor.
    REQUIRE(doc.execute(editor::SimCommand{sim::cmd::StationStage{.station = 0, .expand = 1, .view_level = 3}}).ok());
    CHECK(doc.network().stations.byte(0, 0x3A) == 0x75);
    REQUIRE(shell.transport_click(row, true));
    CHECK(doc.network().stations.byte(0, 0x3A) == 0x01);
    // #240: `map edit` scripts build the command with stage_command and ask the same tier_refusal as the GUI tool.
    const auto scripted = editor::stage_command(doc.network(), editor::MapCell{row.x, row.y}, 3, true);
    REQUIRE(scripted.has_value());
    CHECK_FALSE(
        editor::tier_refusal(doc.network(), editor::SimCommand{*scripted}, editor::Strictness::game_rules).empty());
    CHECK_FALSE(editor::tier_refusal(doc.network(), editor::SimCommand{*scripted}, editor::Strictness::format_only)
                    .empty());  // EXPAND stays refused in both tiers
    s.strictness = editor::Strictness::game_rules;
    CHECK(editor::tier_refusal(doc.network(),
                               editor::SimCommand{sim::cmd::StationStage{.station = 0, .expand = 0, .view_level = 3}},
                               editor::Strictness::game_rules)
              .find("small") != std::string::npos);
}

TEST_CASE("station tool: R and the wheel cycle the type (#65)", "[editor_ui][transport]") {
    using editor_ui::Action;
    using editor_ui::Chord;
    using editor_ui::Tool;
    // R turns the station in the station tool and keeps choosing the rail tool elsewhere.
    CHECK(editor_ui::shortcut(Chord{.key = 'R'}, Tool::station)->action == Action::rotate);
    CHECK(editor_ui::shortcut(Chord{.key = 'R', .shift = true}, Tool::station)->action == Action::rotate_back);
    CHECK(editor_ui::shortcut(Chord{.key = 'R'}, Tool::road)->tool == Tool::rail);
    CHECK(editor_ui::shortcut(Chord{.key = 'R'})->action == Action::select_tool);

    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    shell.set_tool(Tool::station);
    auto& s = shell.transport_tool().settings();
    s.station = editor_ui::StationMode::station;
    s.station_type = 2;
    // Rotation first (2 -> 3), then the large kind (4 ... 7), then around to 0; back the other way.
    std::vector<int> seen;
    for (int i = 0; i < 7; ++i) {
        shell.apply({.action = Action::rotate});
        seen.push_back(s.station_type);
    }
    CHECK(seen == std::vector<int>{3, 4, 5, 6, 7, 0, 1});
    shell.apply({.action = Action::rotate_back});
    shell.apply({.action = Action::rotate_back});
    CHECK(s.station_type == 7);
    // The bus-stop mode turns the stop type; Expand has nothing to turn.
    s.station = editor_ui::StationMode::bus_stop;
    s.stop_type = 7;
    CHECK(shell.transport_tool().rotate(1));
    CHECK(s.stop_type == 0);
    s.station = editor_ui::StationMode::expand;
    CHECK_FALSE(shell.transport_tool().rotate(1));
}

TEST_CASE("station tool: turns to the straight rails under the pointer (#65)", "[editor_ui][transport]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    const Point start{40, 40};
    shell.set_tool(editor_ui::Tool::rail);
    REQUIRE(shell.transport_drag(start, step(doc, start, 5, 6)));  // rails along direction 5
    shell.set_tool(editor_ui::Tool::station);
    auto& s = shell.transport_tool().settings();
    s.station = editor_ui::StationMode::station;
    s.station_type = 0;  // rows along 3: does not fit these rails
    const Point middle = step(doc, start, 5, 3);
    // Without turning: refused, with the footprint and the reason in words.
    s.auto_orient = false;
    const editor_ui::TransportPreview& refused =
        shell.transport_tool().preview(doc, editor_ui::Tool::station, middle, middle, 3, false);
    CHECK_FALSE(refused.ok);
    CHECK(refused.cells.size() == 10);  // building row + track row
    CHECK_FALSE(editor_ui::TransportTool::reason(refused, editor_ui::Lang::en).empty());
    CHECK_FALSE(shell.transport_click(middle));
    // Turned to the track: the station stands beside the rails with an orientation along 5.
    s.auto_orient = true;
    REQUIRE(shell.transport_click(middle));
    REQUIRE(doc.network().stations.active(0));
    const unsigned type = doc.network().stations.size_class(0);
    CHECK((type == 1 || type == 2));
    // Right click on the station removes it with its own type.
    REQUIRE(shell.transport_click(middle, true));
    CHECK_FALSE(doc.network().stations.active(0));
}
