// The Super Project tool of the editor shell (SP.2): a click picks the line through the cell and sets the project
// (one undo step, also when it replaces a set project), the right button clears it, rows without a pick are refused.
#include "oa4/editor_ui/super_project_tool.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/editor_ui/shell.hpp"
#include "oa4/sim/transport/super_project.hpp"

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

}  // namespace

TEST_CASE("super project tool: click sets, a second click replaces, right click clears", "[editor_ui][project]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    shell.set_tool(editor_ui::Tool::super_project);
    REQUIRE(shell.tool() == editor_ui::Tool::super_project);
    auto& tool = shell.super_project_tool();
    tool.settings() = {.project = 1, .flag = 1, .state = 1, .cells = 4};
    const std::size_t base = doc.history().cursor();

    // A cell on the line from S (30, 6): the walk back finds that start.
    Point c{30, 6};
    for (int k = 0; k < 8; ++k) {
        const tr::Cell n = tr::neighbour(doc.network().tables, c.x, c.y, 5);
        c = {n.x, n.y};
    }
    REQUIRE(shell.super_project_click(c));
    const sim::SuperProject& r = doc.av().state.super_projects[1];
    CHECK((r.state == 1 && r.px == 30 && r.py == 0));
    CHECK(doc.history().cursor() == base + 1);
    // Replacing: clear + set in one step.
    tool.settings().state = 2;
    REQUIRE(shell.super_project_click({50, 6}));
    CHECK((r.state == 2 && r.px == 50));
    CHECK(doc.history().cursor() == base + 2);
    CHECK(doc.network().vehicles[51].model == 54);
    REQUIRE(shell.super_project_click({50, 6}, true));
    CHECK(r.state == 0);
    CHECK(doc.network().vehicles[51].model == 0);
    CHECK(doc.history().cursor() == base + 3);
    // Rows 0..5 have no pick.
    CHECK_FALSE(shell.super_project_click({50, 3}));
    CHECK(doc.history().cursor() == base + 3);
}

TEST_CASE("super project tool: the cursor shows the ghost line, red where the level rule fails (SP.4)",
          "[editor_ui][project]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    shell.set_tool(editor_ui::Tool::super_project);
    auto& tool = shell.super_project_tool();
    tool.settings() = {.project = 1, .flag = 1, .state = 2, .cells = 0};
    const auto hash = doc.state_hash();

    const editor_ui::SuperProjectPreview p = tool.preview(doc, {30, 6});
    REQUIRE(p.level > 0);
    CHECK(p.track_level == p.level + 1);
    CHECK(p.free.size() > 100);
    CHECK(p.blocked.empty());
    CHECK(doc.state_hash() == hash);                 // pure
    CHECK(tool.preview(doc, {30, 3}).free.empty());  // rows 0..5 have no pick

    shell.set_canvas({640, 480});
    shell.view().centre_on({40, 20});
    shell.set_cursor(Point{30, 6});
    const auto shapes = shell.overlay_shapes();
    CHECK(std::ranges::count_if(shapes, [](const auto& s) { return s.kind == editor_ui::OverlayKind::brush; }) >=
          static_cast<std::ptrdiff_t>(p.free.size()));

    // A finished Schwebebahn from (30, 6); the HGV line of d = 3 from (90, 6) crosses it (both levels taken there).
    REQUIRE(shell.super_project_click({30, 6}));
    tool.settings() = {.project = 0, .flag = 0, .state = 0, .cells = 0};
    const editor_ui::SuperProjectPreview q = tool.preview(doc, {90, 6});
    CHECK(q.level == -1);
    CHECK_FALSE(q.blocked.empty());
    shell.set_cursor(Point{90, 6});
    const auto crossed = shell.overlay_shapes();
    CHECK(std::ranges::count_if(crossed, [](const auto& s) { return s.kind == editor_ui::OverlayKind::marker; }) >=
          static_cast<std::ptrdiff_t>(q.blocked.size()));
}
