// The building tool of the editor shell (#70): material piles are placed (on own land or a factory yard) or refused
// with the reason in words; a building always takes its real footprint on the ground, whatever the brush size and the
// working level say.
#include <catch2/catch_test_macros.hpp>
#include <string>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/catalogue.hpp"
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

}  // namespace

TEST_CASE("building tool: a material pile on own land, refused elsewhere with the reason (#70)",
          "[editor_ui][building]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::en, .autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    shell.set_tool(editor_ui::Tool::building);
    editor::Brush& b = shell.catalogue().building_brush();
    b = {};
    b.kind = editor::Brush::Kind::pile;
    b.units = 4;
    const Point cell{30, 30};
    const auto steps = doc.history().cursor();
    // Open land: refused, the status line says why in words.
    shell.paint(cell);
    CHECK(shell.status().find("own land or a factory yard") != std::string::npos);
    CHECK(doc.history().cursor() == steps);
    CHECK(doc.map().track_sprite(cell.x, cell.y, 3) == tr::kNoSprite);
    // Own land (sprite 0x01 at the ground level): the pile is there, one undo step.
    editor::Stack own = editor::cell_stack(doc.map(), cell.x, cell.y);
    own[3] = 0x01;
    REQUIRE(doc.execute(editor::SetCellStack{.x = cell.x, .y = cell.y, .stack = editor::stack_to_hex(own)}).ok());
    const auto before = doc.history().cursor();
    shell.paint(cell);
    CHECK(doc.map().track_sprite(cell.x, cell.y, 3) == 0xFE);  // 0xFA + 4 units
    CHECK(doc.history().cursor() == before + 1);
}

TEST_CASE("building tool: the footprint ignores the brush and the working level (#70)", "[editor_ui][building]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    shell.set_tool(editor_ui::Tool::building);
    shell.set_brush(5);
    shell.set_working_level(7);
    editor::Brush& b = shell.catalogue().building_brush();
    b = {};
    b.kind = editor::Brush::Kind::factory;
    b.large = true;
    const Point cell{40, 40};
    const tr::MapLayers before = doc.map();
    shell.paint(cell);
    // The large factory at the ground level 3 of the cell, not at the working level, and no other cell touched.
    CHECK(doc.map().cell_sprite(cell.x, cell.y, 3) == 0x3B);
    CHECK(doc.map().cell_sprite(cell.x, cell.y, 7) == tr::kNoSprite);
    int changed = 0;
    for (int y = 0; y < tr::kMapSize; ++y) {
        for (int x = 0; x < tr::kMapSize; ++x) {
            const auto i = tr::MapLayers::index(x, y);
            changed += (doc.map().mb[i] != before.mb[i] || doc.map().mr[i] != before.mr[i]) ? 1 : 0;
        }
    }
    CHECK(changed == 1);
    // A town high-rise from the picker: one cell too, finished at the chosen storeys.
    b = {};
    b.kind = editor::Brush::Kind::tower;
    b.sprite = 0x98;
    b.storeys = 3;
    shell.paint({44, 44});
    CHECK(doc.map().cell_sprite(44, 44, 3) == 0x98);
    CHECK((doc.map().ma[tr::MapLayers::index(44, 44)] & 0x77) == 0x22);
}
