// The player-facing editor (#71): the expert-mode switch (remembered by the app, Ctrl+E, simple mode keeps the game's
// rules), the ground tool's types with the pipette, the town tool's houses and high-rises, plain refusals at the
// pointer and "what is here?" in words. Preview graphics, synthetic tables.
#include <imgui.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/editor_ui/choices.hpp"
#include "oa4/editor_ui/plain.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/editor_ui/shell.hpp"
#include "oa4/editor_ui/terrain_tool.hpp"

using namespace oa4;
using Catch::Matchers::ContainsSubstring;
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

// Raises one corner point of cell (x, y): the cell is a slope then.
void tilt(editor::Document& doc, int x, int y) {
    REQUIRE(doc.execute(editor::SetHeight{.x = x + 1, .y = y, .height = 16}).ok());
    REQUIRE_FALSE(editor::flat_cell(doc.map(), x, y));
}

// A bare ImGui context (no window) for the whole test case: the shell's picture textures belong to it.
struct ImGuiScope {
    ImGuiScope() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(800.0F, 600.0F);
        io.DeltaTime = 1.0F / 60.0F;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    }
    ImGuiScope(const ImGuiScope&) = delete;
    ImGuiScope& operator=(const ImGuiScope&) = delete;
    ImGuiScope(ImGuiScope&&) = delete;
    ImGuiScope& operator=(ImGuiScope&&) = delete;
    ~ImGuiScope() { ImGui::DestroyContext(); }
};

// Two frames of the whole shell.
void draw_frames(editor_ui::EditorShell& shell) {
    const render::Presentation where{.logical = {800, 600}, .dest = {0, 0, 800, 600}, .scale = 1, .smooth = false};
    for (int frame = 0; frame < 2; ++frame) {
        ImGui::NewFrame();
        shell.frame(where);
        ImGui::Render();
    }
    CHECK(ImGui::GetDrawData()->TotalVtxCount > 0);
}

}  // namespace

TEST_CASE("simple mode: expert mode is a remembered switch, simple mode keeps the game's rules",
          "[editor_ui][simple]") {
    const auto res = resources();
    std::vector<bool> stored;
    editor_ui::EditorShell shell(res, {.autosave = false, .on_expert_changed = [&](bool on) { stored.push_back(on); }});
    CHECK_FALSE(shell.expert());  // the default: simple mode
    // Ctrl+E toggles; the app is told each time (it writes the setting).
    const auto s = editor_ui::shortcut({.key = 'E', .ctrl = true});
    REQUIRE(s);
    CHECK(s->action == editor_ui::Action::toggle_expert);
    shell.apply(*s);
    CHECK(shell.expert());
    shell.transport_tool().settings().strictness = editor::Strictness::format_only;
    shell.transport_tool().settings().rail = editor_ui::TrackMode::portal;
    shell.catalogue().set_raw_ground(true);
    shell.set_expert(false);
    CHECK(stored == std::vector<bool>{true, false});
    // Back in simple mode: game rules, no portal mode, no raw stacks.
    CHECK(shell.transport_tool().settings().strictness == editor::Strictness::game_rules);
    CHECK(shell.transport_tool().settings().rail == editor_ui::TrackMode::track);
    CHECK_FALSE(shell.catalogue().raw_ground());
    // A stored expert mode comes back.
    editor_ui::EditorShell again(res, {.autosave = false, .expert = true});
    CHECK(again.expert());

    // Both modes draw every panel of every tool.
    shell.new_blank(1);
    const ImGuiScope imgui;
    for (const bool expert : {false, true}) {
        shell.set_expert(expert);
        for (const editor_ui::ToolInfo& t : editor_ui::tools()) {
            shell.set_tool(t.tool);
            shell.set_cursor(Point{20, 20});
            draw_frames(shell);
        }
    }
}

TEST_CASE("simple mode: the ground tool paints ground types on flat land, the pipette takes them",
          "[editor_ui][simple]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::en, .autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    shell.set_tool(editor_ui::Tool::ground);
    CHECK(shell.uses_brush());
    shell.set_brush(3);
    tilt(doc, 21, 20);
    shell.catalogue().set_ground_surface(editor::Surface::forest, 2);
    const auto steps = doc.history().cursor();
    shell.paint({20, 20});
    CHECK(doc.history().cursor() == steps + 1);  // one undo step for the brush
    // The flat cells got forest stage 2, the slope stayed and the status says why in words.
    CHECK(doc.map().cell_sprite(20, 20, 3) == 0xB8);
    CHECK((doc.map().mr[tr::MapLayers::index(20, 20)] >> 14) == 2);
    CHECK(doc.map().cell_sprite(21, 20, 3) != 0xB8);
    CHECK_THAT(shell.status(), ContainsSubstring("Only on flat land."));
    CHECK(editor::catalogue_problems(doc.map()).empty());

    // At the pointer: the slope's reason; on a flat cell nothing.
    shell.set_cursor(Point{21, 20});
    CHECK(shell.pointer_reason() == "Only on flat land.");
    shell.set_cursor(Point{60, 60});
    CHECK(shell.pointer_reason().empty());

    // Pipette: the type and the stage; a high-rise is no ground type.
    shell.catalogue().set_ground_surface(editor::Surface::open_land);
    shell.pick_ground({20, 20});
    CHECK(shell.catalogue().ground_surface() == editor::Surface::forest);
    CHECK(shell.catalogue().forest_stage() == 2);
    REQUIRE(doc.execute(editor::SetTower{.x = 70, .y = 70, .sprite = 0x98, .built = 0, .target = 1}).ok());
    shell.pick_ground({70, 70});
    CHECK_THAT(shell.status(), ContainsSubstring("No ground type here but: High-rise"));
    CHECK(shell.catalogue().ground_surface() == editor::Surface::forest);

    // Ground under a track: only in expert mode (#71, owner's answer 4).
    REQUIRE(doc.execute(editor::SetTrackSprite{.x = 80, .y = 80, .level = 3, .sprite = 0x40}).ok());
    shell.set_brush(1);
    shell.catalogue().set_ground_surface(editor::Surface::field);
    shell.paint({80, 80});
    CHECK(doc.map().cell_sprite(80, 80, 3) == 0x00);
    CHECK_THAT(shell.status(), ContainsSubstring("track or road"));
    shell.set_expert(true);
    shell.paint({80, 80});
    CHECK(doc.map().cell_sprite(80, 80, 3) == 0xB3);
    // Expert mode with a raw stack from the catalogue paints the stack.
    editor::Stack raw = editor::cell_stack(doc.map(), 80, 80);
    raw[3] = 0x0A;
    shell.catalogue().ground_brush().stack = raw;
    shell.catalogue().set_raw_ground(true);
    shell.paint({81, 81});
    CHECK(doc.map().cell_sprite(81, 81, 3) == 0x0A);
}

TEST_CASE("simple mode: the town tool paints houses with the brush and places high-rises on flat land",
          "[editor_ui][simple]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::de, .autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    shell.set_tool(editor_ui::Tool::tower);
    shell.set_brush(3);
    shell.tower_tool().settings().town = editor_ui::kTownApartments;
    CHECK(shell.uses_brush());
    CHECK(shell.tower_click({30, 30}));
    int blocks = 0;
    for (int y = 28; y <= 32; ++y) {
        for (int x = 28; x <= 32; ++x) {
            blocks += doc.map().cell_sprite(x, y, 3) == 0xBC ? 1 : 0;
        }
    }
    CHECK(blocks >= 5);  // the round brush of size 3
    CHECK(doc.map().cell_sprite(30, 30, 3) == 0xBC);
    // Right button: open land again.
    CHECK(shell.tower_click({30, 30}, true));
    CHECK(doc.map().cell_sprite(30, 30, 3) == 0x00);

    // A high-rise: refused on a slope in simple mode, with the reason at the pointer.
    shell.tower_tool().settings().town = 0;
    shell.tower_tool().settings().sprite = 0x98;
    CHECK_FALSE(shell.uses_brush());
    tilt(doc, 40, 40);
    shell.set_cursor(Point{40, 40});
    CHECK(shell.pointer_reason() == "Nur auf ebenem Land.");
    CHECK_FALSE(shell.tower_click({40, 40}));
    CHECK_THAT(shell.status(), ContainsSubstring("Nur auf ebenem Land."));
    CHECK(shell.tower_click({44, 44}));
    CHECK(doc.map().cell_sprite(44, 44, 3) == 0x98);
    // On a track: the plain sentence, the technical message only in expert mode.
    REQUIRE(doc.execute(editor::SetTrackSprite{.x = 50, .y = 50, .level = 3, .sprite = 0x40}).ok());
    shell.set_cursor(Point{50, 50});
    CHECK(shell.pointer_reason() == "Hier liegt ein Gleis oder eine Straße. Erst abreißen.");
    shell.set_expert(true);
    CHECK_THAT(shell.pointer_reason(), ContainsSubstring("[set_tower (50, 50)"));
    // Expert mode follows the format only: a slope is fine for the format.
    shell.set_cursor(Point{40, 40});
    CHECK(shell.pointer_reason().empty());
}

TEST_CASE("simple mode: plain refusals and the cell in words", "[editor_ui][simple]") {
    using editor_ui::Lang;
    editor::Result full;
    full.refusal = editor::Refusal::catalogue_full;
    full.message = "set_cell_stack (1, 2): the cell catalogue is full (511 of 511 stacks in use)";
    CHECK(editor_ui::plain_refusal(full, Lang::de) == "Kartenspeicher voll.");
    CHECK(editor_ui::with_detail("Kartenspeicher voll.", full.message, false) == "Kartenspeicher voll.");
    CHECK_THAT(editor_ui::with_detail("Kartenspeicher voll.", full.message, true), ContainsSubstring("511 of 511"));

    editor::Result occupied;
    occupied.refusal = editor::Refusal::sim_refused;
    occupied.sim.reason = sim::cmd::Reason::cell_occupied;
    CHECK(editor_ui::plain_refusal(occupied, Lang::en) == "The place is occupied. Demolish first.");
    editor::Result roof;
    roof.refusal = editor::Refusal::invalid_argument;
    roof.message = "set_tower (3, 4) sprite 0x98 built 7 target 7 growing 1 protect 0: the roof would reach level 16";
    CHECK(editor_ui::plain_refusal(roof, Lang::de) == "Hochhaus zu hoch für diese Stelle.");
    editor::Result building;
    building.refusal = editor::Refusal::sim_refused;
    building.sim.reason = sim::cmd::Reason::building_refused;
    building.sim.code = -14;
    CHECK(editor_ui::plain_refusal(building, Lang::en) == "There is already an airport.");
    editor::Result odd;
    odd.refusal = editor::Refusal::invalid_argument;
    odd.message = "something technical";
    CHECK(editor_ui::plain_refusal(odd, Lang::en) == "That is not possible here.");

    editor::CellInfo field{.kind = editor::CellKind::field, .level = 3, .flat = true};
    CHECK(editor_ui::describe_cell_text(field, false, Lang::de) ==
          "Feld, Ebene 3, eben. Gehört: niemandem. Gleis / Straße: keins.");
    editor::CellInfo forest{.kind = editor::CellKind::forest, .level = 4, .flat = true, .stage = 3, .track = true};
    CHECK(editor_ui::describe_cell_text(forest, false, Lang::en) ==
          "Forest (Tall forest), level 4, flat. Owned by: nobody. Track / road: on the ground.");
    editor::CellInfo own{.kind = editor::CellKind::own_land, .level = 3, .flat = true};
    CHECK_THAT(editor_ui::describe_cell_text(own, false, Lang::en), ContainsSubstring("the player's company"));

    // The shell's Select tool says the same for a cell of the map.
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = Lang::de, .autosave = false});
    shell.new_blank(1);
    CHECK(shell.cell_text({10, 10}) == "Freies Land, Ebene 3, eben. Gehört: niemandem. Gleis / Straße: keins.");
}

TEST_CASE("simple mode: terrain heights by name, slopes turn with R and the wheel", "[editor_ui][simple]") {
    using editor_ui::Lang;
    CHECK(editor_ui::terrain_level_name(0, Lang::de) == "Meeresgrund");
    CHECK(editor_ui::terrain_level_name(3, Lang::de) == "Normales Land");
    CHECK(editor_ui::terrain_level_name(4, Lang::en) == "Hill 1");
    CHECK(editor_ui::terrain_level_name(15, Lang::en) == "Hill 12");

    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    shell.set_tool(editor_ui::Tool::rail);
    auto& s = shell.transport_tool().settings();
    const auto r_key = editor_ui::shortcut({.key = 'R'}, editor_ui::Tool::rail);
    REQUIRE(r_key);
    // Track mode: R is the rail tool's key as before (no turn).
    shell.apply(*r_key);
    CHECK(s.slope_variant == 1);
    // Slope mode: R and the wheel turn the slope (1 -> 2 -> ... -> 4 -> 1); the road tool too.
    s.rail = editor_ui::TrackMode::slope;
    shell.apply(*r_key);
    CHECK(s.slope_variant == 2);
    CHECK(shell.transport_tool().rotate_slope(editor_ui::Tool::rail, -1));
    CHECK(s.slope_variant == 1);
    CHECK(shell.transport_tool().rotate_slope(editor_ui::Tool::rail, -1));
    CHECK(s.slope_variant == 4);
    CHECK_FALSE(shell.transport_tool().rotate_slope(editor_ui::Tool::road, 1));  // the road tool is in track mode
    s.road = editor_ui::TrackMode::slope;
    CHECK(shell.transport_tool().rotate_slope(editor_ui::Tool::road, 1));
    CHECK(s.slope_variant == 1);
    CHECK(shell.tool() == editor_ui::Tool::rail);
}

TEST_CASE("simple mode: the ground and town pictures", "[editor_ui][simple]") {
    using editor_ui::Lang;
    const std::vector<editor_ui::Choice> ground = editor_ui::ground_choices(Lang::de);
    REQUIRE(ground.size() == 4);
    CHECK(ground[0].name == "Freies Land");
    CHECK(ground[3].name == "Gekauftes Land");
    for (const editor_ui::Choice& c : ground) {
        CHECK_FALSE(c.build.empty());  // a thumbnail
        CHECK_FALSE(c.tip.empty());
    }
    CHECK(editor_ui::forest_stage_choices(Lang::en).back().name == "Tall forest");

    std::vector<editor_ui::Choice> town = editor_ui::town_choices(Lang::en, false);
    REQUIRE(town.size() == 2 + 8);  // houses, blocks, the town high-rises 0x98..0x9F
    CHECK(town[0].value == editor_ui::kTownHouses);
    CHECK(town[1].value == editor_ui::kTownApartments);
    CHECK(town.back().value == 0x9F);
    CHECK(editor_ui::town_choices(Lang::en, true).size() == 2 + 8 + 3);  // + 0xA0, 0xA1, 0xA7; never the landmarks
    CHECK_FALSE(town[2].hint.empty());
    editor_ui::hide_numbers(town);
    CHECK(town[2].hint.empty());
}
