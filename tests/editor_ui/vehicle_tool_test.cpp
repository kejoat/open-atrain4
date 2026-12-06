// The vehicle tool of the editor shell (M9.8): a panel action or a map click is one undo step, the right button takes
// the vehicle off the map, the reverse mode turns it, refusals reach the status line, the Super Project slots stay
// read-only, the cursor preview is a dry run, and the panel draws in a bare ImGui frame.
#include "oa4/editor_ui/vehicle_tool.hpp"

#include <imgui.h>

#include <catch2/catch_test_macros.hpp>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/editor_ui/shell.hpp"

using namespace oa4;
using render::Point;
namespace tr = sim::transport;
namespace sc = sim::cmd;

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

TEST_CASE("vehicle tool: buy, place, reverse, remove, each one undo step", "[editor_ui][vehicle]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    const Point row{40, 41};
    shell.set_tool(editor_ui::Tool::rail);
    REQUIRE(shell.transport_drag(row, step(doc, row, 5, 10)));
    const std::size_t base = doc.history().cursor();

    shell.set_tool(editor_ui::Tool::vehicle);
    REQUIRE(shell.tool() == editor_ui::Tool::vehicle);
    auto& tool = shell.vehicle_tool();
    tool.settings().slot = 2;
    REQUIRE(shell.run_panel_command(editor::SimCommand{sc::VehicleBuy{.slot = 2, .model = 18, .cars = 3}}, "buy"));
    const tr::Vehicle& v = doc.network().vehicles[2];
    CHECK(v.model == 18);

    const Point click = step(doc, row, 5, 5);
    CHECK(shell.vehicle_level(click) == 3);
    // The preview is a dry run of the click.
    const std::string hash = doc.state_hash();
    const editor_ui::TransportPreview& p = tool.preview(doc, click, 3, false);
    CHECK(p.ok);
    CHECK(doc.state_hash() == hash);
    REQUIRE(shell.vehicle_click(click));
    CHECK(v.on_map());
    CHECK(doc.history().cursor() == base + 2);
    shell.set_cursor(click);
    CHECK_FALSE(shell.overlay_shapes().empty());

    tool.settings().mode = editor_ui::VehicleMode::reverse;
    const tr::Car head = v.cars[0];
    REQUIRE(shell.vehicle_click(click));
    CHECK(v.cars[v.n() - 1] == head);
    REQUIRE(shell.vehicle_click(click, true));  // the right button removes
    CHECK_FALSE(v.on_map());
    CHECK(doc.history().cursor() == base + 4);

    // Refusals: nothing to remove there, no track there; the status line names the command (expert mode, #71).
    shell.set_expert(true);
    CHECK_FALSE(shell.vehicle_click({100, 100}, true));
    tool.settings().mode = editor_ui::VehicleMode::place;
    CHECK_FALSE(shell.vehicle_click({100, 100}));
    CHECK(shell.status().find("vehicle_place") != std::string::npos);
    CHECK(doc.history().cursor() == base + 4);
    // The Super Project slots are not placeable.
    tool.settings().slot = 50;
    CHECK_FALSE(shell.vehicle_click(click));
    CHECK(doc.history().cursor() == base + 4);

    while (doc.history().cursor() > base) {
        REQUIRE(shell.undo());
    }
    CHECK(doc.network().vehicles[2].model == 0);
}

TEST_CASE("vehicle tool: the panel draws in a bare ImGui frame for every slot state", "[editor_ui][vehicle]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    const Point row{40, 41};
    shell.set_tool(editor_ui::Tool::rail);
    REQUIRE(shell.transport_drag(row, step(doc, row, 5, 10)));
    shell.set_tool(editor_ui::Tool::vehicle);
    REQUIRE(shell.run_panel_command(editor::SimCommand{sc::VehicleBuy{.slot = 0, .model = 18, .cars = 2}}, "buy"));
    REQUIRE(shell.vehicle_click(step(doc, row, 5, 5)));
    REQUIRE(shell.run_panel_command(editor::SimCommand{sc::VehicleBuy{.slot = 30, .model = 43, .cars = 1}}, "buy"));
    REQUIRE(doc.execute(editor::SetTrackPiece{.x = 90, .y = 20, .level = 3, .sprite = 0x50}).ok());

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800.0F, 600.0F);
    io.DeltaTime = 1.0F / 60.0F;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    const std::string hash = doc.state_hash();
    for (const editor_ui::Lang lang : {editor_ui::Lang::de, editor_ui::Lang::en}) {
        for (const std::int32_t slot : {0, 1, 30, 49}) {
            shell.vehicle_tool().settings().slot = slot;
            // Two frames: a new window is sized in its first frame and drawn from the second on.
            for (int frame = 0; frame < 2; ++frame) {
                ImGui::NewFrame();
                ImGui::Begin("vehicles");
                // No click happens in a bare frame: the panel returns no command and changes nothing.
                CHECK_FALSE(shell.vehicle_tool().ui_panel(lang, &doc).has_value());
                ImGui::End();
                ImGui::Render();
            }
            CHECK(ImGui::GetDrawData()->TotalVtxCount > 0);
        }
    }
    ImGui::DestroyContext();
    CHECK(doc.state_hash() == hash);
}
