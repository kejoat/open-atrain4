// The terrain tool in the editor shell (M9.4): a mouse stroke is one undo step, the right button swaps raise and
// lower, the level tool keeps the start height, refusals reach the status line and the brush preview shows the
// brush, the cells the propagation moves and the blocked cells.
#include "oa4/editor_ui/terrain_tool.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>

#include "oa4/editor/terrain.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/editor_ui/shell.hpp"

using namespace oa4;
using render::Point;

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
    r.preview = true;
    return r;
}

int height(const editor::Document& doc, Point c) {
    return doc.map().height_raw(c.x, c.y) & 0x3F;
}

}  // namespace

TEST_CASE("terrain tool: a stroke is one undo step; right button lowers", "[editor_ui][terrain]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    shell.set_tool(editor_ui::Tool::height);
    shell.set_brush(2);  // radius 1
    auto& doc = *shell.document();

    shell.terrain_tool().settings().strength = 4;
    shell.begin_stroke("terrain raise");
    shell.stroke_terrain({40, 40});
    shell.stroke_terrain({40, 40});  // the same cell again: applied once per stroke
    shell.stroke_terrain({42, 40});
    shell.end_stroke();
    CHECK(doc.history().cursor() == 1);
    CHECK(height(doc, {40, 40}) == 16);
    CHECK(height(doc, {42, 40}) == 16);
    CHECK(editor::terrain::spread_violations(doc.map()).empty());

    // A single right click without an open stroke is its own step and lowers.
    shell.stroke_terrain({80, 80}, true);
    CHECK(doc.history().cursor() == 2);
    CHECK(height(doc, {80, 80}) == 8);

    CHECK(shell.undo());
    CHECK(shell.undo());
    CHECK(height(doc, {40, 40}) == 12);
}

TEST_CASE("terrain tool: level keeps the start height; preview and refusals", "[editor_ui][terrain]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    shell.set_tool(editor_ui::Tool::height);
    shell.set_brush(1);
    auto& doc = *shell.document();
    shell.terrain_tool().settings().strength = 8;
    shell.stroke_terrain({20, 20});
    REQUIRE(height(doc, {20, 20}) == 20);

    shell.terrain_tool().settings().op = editor::TerrainOp::level;
    shell.set_brush(3);
    shell.begin_stroke("terrain level");
    shell.stroke_terrain({20, 20});  // starts the stroke at height 20
    shell.stroke_terrain({22, 20});
    shell.end_stroke();
    CHECK(height(doc, {22, 20}) == 20);
    CHECK(height(doc, {23, 20}) == 20);

    // The preview: brush cells, the cells the propagation moves, nothing blocked on open land.
    shell.terrain_tool().settings().op = editor::TerrainOp::raise;
    shell.terrain_tool().settings().strength = 16;
    shell.set_brush(1);
    const editor_ui::TerrainPreview& p = shell.terrain_tool().preview(doc, {60, 60}, 0);
    CHECK(p.ok);
    CHECK(p.brush == std::vector<Point>{{60, 60}});
    CHECK(!p.follow.empty());
    CHECK(p.blocked.empty());

    // A building next to the brush: the preview names it, the stroke is refused with a status message.
    REQUIRE(doc.execute(editor::SetCellSprite{.x = 61, .y = 60, .level = 3, .sprite = 0x40}).ok());
    const editor_ui::TerrainPreview& q = shell.terrain_tool().preview(doc, {60, 60}, 0);
    CHECK(!q.ok);
    CHECK(std::ranges::find(q.blocked, Point{61, 60}) != q.blocked.end());
    const std::size_t steps = doc.history().cursor();
    shell.stroke_terrain({60, 60});
    CHECK(doc.history().cursor() == steps);
    CHECK(height(doc, {60, 60}) == 12);
    CHECK(!shell.status().empty());

    // The overlay shows the preview while the tool is active.
    shell.set_canvas({640, 480});
    shell.view().centre_on({60, 60});
    shell.set_cursor(Point{60, 60});
    const auto shapes = shell.overlay_shapes();
    CHECK(std::ranges::count_if(shapes, [](const auto& s) { return s.kind == editor_ui::OverlayKind::marker; }) >= 1);
}

TEST_CASE("terrain tool: the smooth-hill toggle only reaches raise and lower", "[editor_ui][terrain]") {
    editor_ui::TerrainTool tool;
    CHECK(tool.edit_at({40, 40}, 2).smooth == 0);  // default off
    tool.settings().smooth_slopes = true;
    CHECK(tool.edit_at({40, 40}, 2).smooth == 1);
    tool.settings().op = editor::TerrainOp::level;
    CHECK(tool.edit_at({40, 40}, 2).smooth == 0);
    tool.settings().op = editor::TerrainOp::lower;
    CHECK(tool.edit_at({40, 40}, 2).smooth == 1);
}
