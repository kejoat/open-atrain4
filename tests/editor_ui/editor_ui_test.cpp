// Map editor shell (M9.3) without a window: texts, shortcuts, brush and overlay geometry, strokes as undo steps,
// picking through the shell, the read-only state of original maps (E8) and the map picture staying pixel-identical
// to the game's renderer with every overlay switched on (also through a full ImGui frame in a bare context).
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "oa4/editor/autosave.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/editor_ui/shell.hpp"
#include "oa4/editor_ui/texts.hpp"
#include "oa4/editor_ui/tools.hpp"
#include "oa4/editor_ui/view.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/save/sidecar.hpp"

using namespace oa4;
namespace formats = oa4::formats;
using editor_ui::Action;
using editor_ui::Chord;
using render::Point;

namespace {

namespace fs = std::filesystem;

const editor_ui::PreviewSet& preview() {
    static const editor_ui::PreviewSet set = editor_ui::make_preview_set();
    return set;
}

editor_ui::EditorResources resources() {
    editor_ui::EditorResources r;
    r.graphics = &preview().graphics;
    r.view_tables = preview().tables;
    r.palette = preview().palette;
    r.preview = true;
    return r;
}

fs::path temp_dir(const std::string& name) {
    const fs::path dir = oa4::test::unique_root("oa4-editor-ui-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::size_t index(Point c) {
    return static_cast<std::size_t>(c.y) * 128 + static_cast<std::size_t>(c.x);
}

// The picture the game's renderer draws for the shell's document and view, without the shell.
render::Framebuffer8 reference_picture(editor_ui::EditorShell& shell) {
    render::MapRenderer renderer(preview().graphics, preview().tables);
    render::Framebuffer8 fb(shell.framebuffer().size());
    renderer.draw(fb, editor_ui::map_data(*shell.document()), shell.view().viewport(), shell.view_state());
    return fb;
}

bool same_pixels(const render::Framebuffer8& a, const render::Framebuffer8& b) {
    return a.size() == b.size() && std::ranges::equal(a.pixels(), b.pixels());
}

}  // namespace

TEST_CASE("editor texts exist in German and English", "[editor_ui]") {
    for (std::size_t i = 0; i < static_cast<std::size_t>(editor_ui::Str::count_); ++i) {
        const auto id = static_cast<editor_ui::Str>(i);
        INFO("text " << i);
        CHECK(std::string{editor_ui::tr(id, editor_ui::Lang::de)}.size() > 1);
        CHECK(std::string{editor_ui::tr(id, editor_ui::Lang::en)}.size() > 1);
    }
    CHECK(std::string{editor_ui::tr(editor_ui::Str::app_title, editor_ui::Lang::de)} == "Karteneditor");
}

TEST_CASE("editor shortcuts: undo/redo, files, tool keys, view keys", "[editor_ui]") {
    const auto action = [](Chord c) { return editor_ui::shortcut(c).value_or(editor_ui::Shortcut{}).action; };
    CHECK(action({.key = 'Z', .ctrl = true}) == Action::undo);
    CHECK(action({.key = 'Y', .ctrl = true}) == Action::redo);
    CHECK(action({.key = 'Z', .ctrl = true, .shift = true}) == Action::redo);
    CHECK(action({.key = 'S', .ctrl = true}) == Action::save);
    CHECK(action({.key = 'S', .ctrl = true, .shift = true}) == Action::save_as);
    CHECK(action({.key = 'O', .ctrl = true}) == Action::open);
    CHECK(action({.key = 'N', .ctrl = true}) == Action::new_blank);
    CHECK(action({.key = Chord::f2}) == Action::toggle_overlays);
    CHECK(action({.key = Chord::f5}) == Action::toggle_half_size);
    CHECK(action({.key = Chord::f6}) == Action::toggle_rotated);
    CHECK(action({.key = Chord::f8}) == Action::cut_down);
    CHECK(action({.key = Chord::page_up}) == Action::level_up);
    CHECK(action({.key = Chord::escape}) == Action::cancel);
    CHECK_FALSE(editor_ui::shortcut({.key = 'Z', .alt = true}));
    const auto h = editor_ui::shortcut({.key = 'H'});
    REQUIRE(h);
    CHECK(h->action == Action::select_tool);
    CHECK(h->tool == editor_ui::Tool::height);
    CHECK(editor_ui::shortcut({.key = 'S'})->tool == editor_ui::Tool::select);
    CHECK(editor_ui::shortcut({.key = 'T'})->tool == editor_ui::Tool::tower);
    CHECK(editor_ui::shortcut({.key = 'R'})->tool == editor_ui::Tool::rail);
    CHECK(editor_ui::shortcut({.key = 'D'})->tool == editor_ui::Tool::demolish);
    CHECK(editor_ui::shortcut({.key = 'V'})->tool == editor_ui::Tool::vehicle);
    CHECK(editor_ui::shortcut({.key = 'C'})->tool == editor_ui::Tool::scenario);
    // Every tool key is unique.
    for (const auto& a : editor_ui::tools()) {
        CHECK(std::ranges::count_if(editor_ui::tools(), [&](const auto& b) { return b.key == a.key; }) == 1);
    }
}

TEST_CASE("brush cells and overlay shapes", "[editor_ui]") {
    CHECK(editor_ui::brush_cells({10, 10}, 1) == std::vector<Point>{{10, 10}});
    CHECK(editor_ui::brush_cells({10, 10}, 3).size() == 9);
    CHECK(editor_ui::brush_cells({0, 0}, 3).size() == 4);  // clipped at the map corner
    CHECK(editor_ui::brush_cells({10, 10}, 20).size() == 81);

    const std::vector<std::uint8_t> mh(world::kMapCells, 12);
    const auto view = render::make_viewport({.cell_x = 8, .cell_y = 0}, {32, 16, 448, 432});
    editor_ui::OverlayOptions o;
    const std::vector<Point> markers{{20, 30}, {21, 31}};
    editor_ui::OverlayInput in{.cursor = Point{10, 46}, .brush = 3, .show_brush = true, .markers = markers};
    auto shapes = editor_ui::build_overlays(view, mh, o, in);
    CHECK(shapes.size() == 2 + 9 + 1);
    CHECK(shapes.back().kind == editor_ui::OverlayKind::cursor);
    CHECK(shapes.back().diamond == render::cell_diamond(view, mh, {10, 46}));
    o.grid = true;
    const render::CellRange r = render::redraw_cells(view);
    const auto cells = static_cast<std::size_t>(std::min(r.x1, 127) - std::max(r.x0, 0)) *
                       static_cast<std::size_t>(std::min(r.y1, 127) - std::max(r.y0, 0));
    CHECK(editor_ui::build_overlays(view, mh, o, in).size() == cells + 12);
    o.enabled = false;
    CHECK(editor_ui::build_overlays(view, mh, o, in).empty());
}

TEST_CASE("a height stroke is one undo step; picking follows the raised cells", "[editor_ui]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(2);
    shell.set_canvas({640, 480});
    shell.view().set_camera({.cell_x = 8, .cell_y = 0});
    shell.set_brush(3);
    const auto& mh = shell.document()->map().mh;
    const std::uint8_t before = mh[index({10, 46})];

    shell.begin_stroke("raise height");
    shell.stroke_height({10, 46}, 4);
    shell.stroke_height({10, 46}, 4);  // the same cells again: changed once per stroke
    shell.stroke_height({11, 46}, 4);
    shell.end_stroke();
    CHECK(shell.document()->history().cursor() == 1);
    CHECK(mh[index({10, 46})] == before + 4);
    CHECK(mh[index({12, 47})] == before + 4);  // reached by the second brush position

    // The raised cell is picked where it is drawn.
    const render::Diamond d = render::cell_diamond(shell.view().viewport(), mh, {10, 46});
    const Point centre{d.corner[0].x, (d.corner[1].y + d.corner[2].y) / 2};
    CHECK(render::pick_cell(shell.view().viewport(), mh, centre)->cell == Point{10, 46});

    CHECK(shell.undo());
    CHECK(mh[index({10, 46})] == before);
    CHECK(shell.redo());
    CHECK(mh[index({10, 46})] == before + 4);
    // A single click without an open stroke is its own step.
    shell.set_brush(1);
    shell.stroke_height({30, 30}, -4);
    CHECK(shell.document()->history().cursor() == 2);
}

TEST_CASE("the map picture is pixel-identical to the game's renderer with overlays on", "[editor_ui]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    shell.set_canvas({640, 480});
    shell.set_brush(5);
    shell.stroke_height({14, 40}, 8);
    shell.stroke_height({20, 50}, -8);
    shell.overlays() = {.enabled = true, .cursor = true, .brush = true, .grid = true, .markers = true};
    shell.set_markers({{.cell = {15, 41}, .text = "test"}});
    shell.set_tool(editor_ui::Tool::height);
    shell.set_cursor(Point{14, 40});

    for (const bool rotated : {false, true}) {
        for (const int zoom : {1, 2}) {
            shell.view().set_rotated(rotated);
            shell.view().set_zoom(zoom);
            shell.view().set_deepest_level(zoom == 2 ? 15 : 3);
            shell.render_map();
            INFO("rotated " << rotated << " zoom " << zoom);
            CHECK(!shell.overlay_shapes().empty());
            CHECK(same_pixels(shell.framebuffer(), reference_picture(shell)));
        }
    }

    // Through a whole ImGui frame (panels, overlays on the draw list) in a bare context without a backend.
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(640.0F, 480.0F);
    io.DeltaTime = 1.0F / 60.0F;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    const render::Presentation where{.logical = {640, 480}, .dest = {0, 0, 640, 480}, .scale = 1, .smooth = false};
    for (int frame = 0; frame < 3; ++frame) {
        ImGui::NewFrame();
        shell.frame(where);
        ImGui::Render();
    }
    CHECK(ImGui::GetDrawData()->TotalVtxCount > 0);
    ImGui::DestroyContext();
    CHECK(shell.view().area().w < 640);  // the map area is the central dock node, panels around it
    CHECK(same_pixels(shell.framebuffer(), reference_picture(shell)));
}

TEST_CASE("original maps open read-only and are saved with Save as only (E8)", "[editor_ui]") {
    const fs::path dir = temp_dir("readonly");
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.user_root = dir / "user", .autosave = false});
    shell.new_blank(3);
    CHECK_FALSE(shell.read_only());
    CHECK_FALSE(shell.save());  // a new map has no folder yet: Save as
    REQUIRE(shell.save_as(dir / "MAP03"));
    // Without its editor provenance the folder looks like an original map.
    fs::remove(dir / "MAP03" / std::string{save::kSidecarFileName});
    CHECK(editor_ui::is_original_folder(dir / "MAP03"));
    REQUIRE(shell.open(dir / "MAP03"));
    CHECK(shell.read_only());
    shell.stroke_height({40, 40}, 4);  // editing is allowed ...
    CHECK_FALSE(shell.save());         // ... saving in place is not
    CHECK_FALSE(shell.save_as(dir / "MAP03"));
    CHECK(shell.document()->dirty());
    const fs::path copy = shell.default_save_folder();
    CHECK(copy.parent_path() == editor::editor_dirs(dir / "user").maps);
    REQUIRE(shell.save_as(copy));
    CHECK(fs::exists(copy / "THUMB.PNG"));  // #433: any saved map gets the preview of the Own maps list
    CHECK_FALSE(shell.read_only());
    CHECK_FALSE(editor_ui::is_original_folder(copy));
    CHECK(shell.save());
    // An existing folder the editor did not write is never overwritten.
    editor_ui::EditorShell other(res, {.autosave = false});
    other.new_blank(1);
    CHECK_FALSE(other.save_as(dir / "MAP03"));
    // A cleared copy starts a new document without a folder.
    REQUIRE(shell.new_cleared_copy());
    CHECK(shell.folder().empty());
    CHECK(shell.document()->provenance().derived_from_original());
    fs::remove_all(dir);
}

TEST_CASE("shell export: MAPnn, scenario save, package, DOSBox copy and package import (M9.11)", "[editor_ui]") {
    const fs::path dir = temp_dir("export");
    const auto res = resources();
    fs::create_directories(dir / "drive_c" / "INFOGRAM" / "A4");
    editor_ui::EditorShell shell(res,
                                 {.user_root = dir / "user", .autosave = false, .dosbox_drive_c = dir / "drive_c"});
    shell.new_blank(2);
    CHECK(shell.export_map(dir / "MAP02"));
    CHECK(shell.blocking().empty());
    CHECK(shell.export_scenario_save(dir / "SAV01"));
    CHECK_FALSE(shell.export_package(dir / "pkg", {}));  // no author / license yet
    const bool packaged = shell.export_package(dir / "pkg", {.author = "Me", .license = "MIT"});
    INFO(shell.status());
    REQUIRE(packaged);
    REQUIRE(shell.copy_to_dosbox(2));
    CHECK(fs::is_regular_file(dir / "drive_c" / "INFOGRAM" / "A4" / "MAP02" / "AV.DAT"));
    // #417: replacing needs the explicit flag, a backup keeps the old folder, the save goes to SAVnn.
    CHECK_FALSE(shell.copy_to_dosbox(2));
    REQUIRE(shell.copy_to_dosbox(2, true, true));
    CHECK(fs::is_directory(dir / "drive_c" / "INFOGRAM" / "BACKUP"));
    REQUIRE(shell.export_scenario_save_to_dosbox(3));
    CHECK(fs::is_regular_file(dir / "drive_c" / "INFOGRAM" / "A4" / "SAV03" / "CE.DAT"));
    // A package map opens read-only; Save as copies it.
    REQUIRE(shell.open(dir / "pkg"));
    CHECK(shell.read_only());
    // An original-derived document cannot be packaged.
    fs::remove(dir / "MAP02" / std::string{save::kSidecarFileName});
    REQUIRE(shell.open(dir / "MAP02"));
    CHECK_FALSE(shell.export_package(dir / "pkg2", {.author = "Me", .license = "MIT"}));
    CHECK_FALSE(fs::exists(dir / "pkg2"));
    fs::remove_all(dir);
}

TEST_CASE("shell shortcuts change the view and the working level", "[editor_ui]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    shell.apply({.action = Action::toggle_half_size});
    CHECK(shell.view().zoom() == 2);
    shell.apply({.action = Action::toggle_rotated});
    CHECK(shell.view().rotated());
    shell.apply({.action = Action::cut_down});
    CHECK(shell.view().deepest_level() == 14);
    CHECK_FALSE(shell.working_level());
    // #341: the surface is the lowest step; E climbs 0..15 and stops, Q goes back down to the surface (no wrap).
    shell.apply({.action = Action::level_down});
    CHECK_FALSE(shell.working_level());
    shell.apply({.action = Action::level_up});
    CHECK(shell.working_level() == 0);
    for (int i = 0; i < 20; ++i) {
        shell.apply({.action = Action::level_up});
    }
    CHECK(shell.working_level() == 15);
    shell.apply({.action = Action::level_down});
    CHECK(shell.working_level() == 14);
    for (int i = 0; i < 20; ++i) {
        shell.apply({.action = Action::level_down});
    }
    CHECK_FALSE(shell.working_level());
    shell.apply({.action = Action::select_tool, .tool = editor_ui::Tool::height});
    CHECK(shell.tool() == editor_ui::Tool::height);
    shell.apply({.action = Action::select_tool, .tool = editor_ui::Tool::scenario});
    CHECK(shell.tool() == editor_ui::Tool::scenario);
    shell.apply({.action = Action::select_tool, .tool = editor_ui::Tool::height});
    CHECK(shell.tool() == editor_ui::Tool::height);
    shell.apply({.action = Action::toggle_overlays});
    CHECK_FALSE(shell.overlays().enabled);
    CHECK(shell.overlay_shapes().empty());
    const auto info = shell.crash_info();
    CHECK(std::ranges::any_of(info, [](const auto& kv) { return kv.first == "editor.tool"; }));
}

TEST_CASE("leaving the editor asks to save, then offers Hauptmenue or Beenden (#108)", "[editor_ui]") {
    using Stage = editor_ui::EditorShell::ExitStage;
    const fs::path dir = temp_dir("exit");
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.user_root = dir / "user", .autosave = false, .can_return_to_title = true});
    shell.new_blank(3);

    SECTION("an unchanged map goes straight to the target question") {
        REQUIRE(shell.save_as(dir / "MAP03"));
        shell.request_exit();
        CHECK(shell.exit_stage() == Stage::target);
        shell.cancel_exit();
        CHECK_FALSE(shell.quit_requested());
        shell.request_exit();
        shell.exit_to(true);
        CHECK(shell.quit_requested());
        CHECK(shell.to_title());
    }
    SECTION("unsaved changes ask first; Nicht speichern continues, Beenden ends the program") {
        shell.stroke_height({40, 40}, 4);
        shell.request_exit();
        CHECK(shell.exit_stage() == Stage::save);
        shell.exit_save(false);
        CHECK(shell.exit_stage() == Stage::target);
        shell.exit_to(false);
        CHECK(shell.quit_requested());
        CHECK_FALSE(shell.to_title());
    }
    SECTION("a new map cannot be saved in place: the exit stops for Save as") {
        shell.stroke_height({40, 40}, 4);
        shell.request_exit();
        shell.exit_save(true);
        CHECK(shell.exit_stage() == Stage::none);
        CHECK_FALSE(shell.quit_requested());
    }
    SECTION("saving first continues to the target question") {
        REQUIRE(shell.save_as(dir / "MAP03"));
        shell.stroke_height({40, 40}, 4);
        shell.request_exit();
        shell.exit_save(true);
        CHECK_FALSE(shell.document()->dirty());
        CHECK(shell.exit_stage() == Stage::target);
    }
    SECTION("without a title menu behind it the editor just ends") {
        editor_ui::EditorShell alone(res, {.autosave = false});
        alone.new_blank(1);
        REQUIRE(alone.save_as(dir / "MAP01"));
        alone.request_exit();
        CHECK(alone.quit_requested());
        CHECK_FALSE(alone.to_title());
    }
    fs::remove_all(dir);
}

TEST_CASE("the Validation panel's live findings follow the document (#237)", "[editor_ui]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    CHECK(shell.findings().empty());  // no document
    shell.new_blank(2);
    const std::size_t expected = editor::validate(*shell.document()).size();
    CHECK(shell.findings().size() == expected);
    // An edit that changes the map state is re-checked: same result as a direct validator run.
    shell.stroke_height({10, 46}, 4);
    CHECK(shell.findings().size() == editor::validate(*shell.document()).size());
    for (const auto& f : shell.findings()) {
        CHECK_FALSE(f.message.empty());
    }
    // The placeholder of the first build is gone, in both languages.
    for (const auto lang : {editor_ui::Lang::de, editor_ui::Lang::en}) {
        CHECK(std::string{editor_ui::tr(editor_ui::Str::validation_pending, lang)}.find("M9.10") == std::string::npos);
        CHECK(std::string{editor_ui::tr(editor_ui::Str::validation_none, lang)}.find("M9.10") == std::string::npos);
    }
}

TEST_CASE("the Validation panel's fix-next walks errors first and cycles; edits refresh the list (#242)",
          "[editor_ui]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    CHECK_FALSE(shell.fix_next());  // no document
    shell.new_blank(2);
    const std::size_t before = shell.findings().size();
    // A blank map's findings may have no cell; the walk then reports false and changes nothing.
    std::size_t with_cell = 0;
    for (const auto& f : shell.findings()) {
        with_cell += f.has_cell() ? 1U : 0U;
    }
    CHECK(shell.fix_next() == (with_cell > 0));
    // An open stroke keeps the old list (no check per mouse move), the end of the stroke refreshes it.
    shell.begin_stroke("raise");
    shell.stroke_height({10, 46}, 4);
    CHECK(shell.findings().size() == before);
    shell.end_stroke();
    CHECK(shell.findings().size() == editor::validate(*shell.document()).size());
    // Undo goes back to the earlier list.
    REQUIRE(shell.undo());
    CHECK(shell.findings().size() == before);
    for (const auto lang : {editor_ui::Lang::de, editor_ui::Lang::en}) {
        for (const auto id : {editor_ui::Str::validation_fix_next, editor_ui::Str::validation_stale,
                              editor_ui::Str::tip_undo, editor_ui::Str::tip_redo, editor_ui::Str::history_count}) {
            CHECK(std::string{editor_ui::tr(id, lang)}.size() > 2);
        }
    }
}

TEST_CASE("the toolbar's undo and redo follow the history; the panel layout fits its text at every scale (#242)",
          "[editor_ui]") {
    const auto res = resources();
    struct Case {
        int scale;
        int w;
        int h;
    };
    for (const Case c : {Case{100, 1280, 720}, Case{150, 1280, 720}, Case{250, 1280, 720}, Case{100, 2560, 1440},
                         Case{150, 2560, 1440}, Case{250, 2560, 1440}}) {
        for (const auto lang : {editor_ui::Lang::de, editor_ui::Lang::en}) {
            INFO("scale " << c.scale << " window " << c.w << "x" << c.h
                          << (lang == editor_ui::Lang::de ? " de" : " en"));
            editor_ui::EditorShell shell(res, {.autosave = false});
            shell.set_language(lang);
            shell.new_blank(2);
            shell.set_ui_scale(c.scale);
            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.DisplaySize = ImVec2(static_cast<float>(c.w), static_cast<float>(c.h));
            io.DeltaTime = 1.0F / 60.0F;
            io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
            io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
            const float k = static_cast<float>(c.scale) / 100.0F;
            ImGui::GetStyle().ScaleAllSizes(k);
            ImGui::GetStyle().FontScaleDpi = k;
            const render::Presentation where{
                .logical = {c.w, c.h}, .dest = {0, 0, c.w, c.h}, .scale = 1, .smooth = false};
            editor_ui::DockMinimum need;
            for (int frame = 0; frame < 5; ++frame) {
                ImGui::NewFrame();
                shell.frame(where);
                need = shell.dock_minimum();
                ImGui::Render();
            }
            const float work_w = static_cast<float>(c.w);
            const float work_h = ImGui::GetMainViewport()->WorkSize.y;
            const ImGuiWindow* tools = ImGui::FindWindowByName("###tools");
            const ImGuiWindow* history = ImGui::FindWindowByName("###history");
            REQUIRE(tools != nullptr);
            REQUIRE(history != nullptr);
            const bool sides_fit = need.left + need.right <= 0.6F * work_w;
            if (sides_fit) {
                CHECK(tools->Size.x >= need.left - 2.0F);  // the longest tool row and the toolbar fit
            } else {
                // The map keeps 40 % of the width: the panels share the rest and scroll sideways.
                CHECK(tools->Size.x >= 0.3F * work_w * need.left / (need.left + need.right) * 0.9F);
                CHECK(shell.view().area().w >= static_cast<int>(0.35F * work_w));
            }
            const bool bottom_fits = need.bottom <= 0.5F * work_h;
            if (bottom_fits) {
                CHECK(history->Size.y >= need.bottom - 2.0F);
            }
            CHECK(shell.view().area().h >= static_cast<int>(0.4F * work_h));
            // The layout follows a window resize without a restart.
            const float width_before = tools->Size.x;
            io.DisplaySize = ImVec2(work_w * 0.75F, static_cast<float>(c.h));
            for (int frame = 0; frame < 3; ++frame) {
                ImGui::NewFrame();
                shell.frame(where);
                ImGui::Render();
            }
            CHECK(ImGui::FindWindowByName("###tools")->Pos.x + ImGui::FindWindowByName("###tools")->Size.x <=
                  io.DisplaySize.x);
            (void)width_before;
            ImGui::DestroyContext();
        }
    }
}

TEST_CASE("a fresh blank map is unmodified until the first edit (#349)", "[editor_ui]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(2);
    CHECK_FALSE(shell.document()->dirty());
    shell.stroke_height({40, 40}, 4);
    CHECK(shell.document()->dirty());
    shell.new_blank(2);
    shell.new_cleared_copy();
    CHECK_FALSE(shell.document()->dirty());
}

TEST_CASE("the Open dialog keeps OK and Cancel visible in a very small window (#350)", "[editor_ui]") {
    auto res = resources();
    for (int i = 0; i < 12; ++i) {
        res.maps.push_back({.name = std::format("MAP{}", i), .folder = std::format("m{}", i), .edition = "de-cd"});
    }
    struct Size {
        int w;
        int h;
        int scale;
    };
    for (const Size c : {Size{900, 330, 200}, Size{640, 240, 100}, Size{1280, 720, 100}}) {
        INFO(c.w << "x" << c.h << " at " << c.scale << " %");
        editor_ui::EditorShell shell(res, {.autosave = false});
        shell.new_blank(2);
        shell.request(Action::open);
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(static_cast<float>(c.w), static_cast<float>(c.h));
        io.DeltaTime = 1.0F / 60.0F;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        const float k = static_cast<float>(c.scale) / 100.0F;
        ImGui::GetStyle().ScaleAllSizes(k);
        ImGui::GetStyle().FontScaleDpi = k;
        const render::Presentation where{.logical = {c.w, c.h}, .dest = {0, 0, c.w, c.h}, .scale = 1, .smooth = false};
        for (int frame = 0; frame < 5; ++frame) {
            ImGui::NewFrame();
            shell.frame(where);
            ImGui::Render();
        }
        const ImGuiWindow* w = ImGui::FindWindowByName("###open");
        REQUIRE(w != nullptr);
        CHECK(w->Size.y <= static_cast<float>(c.h));
        CHECK(w->ScrollMax.y == 0.0F);  // nothing scrolls away: the list shrinks instead
        ImGui::DestroyContext();
    }
}

TEST_CASE("the undo and redo buttons do what the shortcuts do", "[editor_ui]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(2);
    CHECK_FALSE(shell.document()->can_undo());
    shell.stroke_height({10, 46}, 4);
    CHECK(shell.document()->history().cursor() == 1);
    REQUIRE(shell.undo());  // the button calls this
    CHECK(shell.document()->can_redo());
    REQUIRE(shell.redo());
    CHECK(shell.document()->history().cursor() == 1);
    // Not while a stroke is open (the buttons are greyed then).
    shell.begin_stroke("x");
    CHECK_FALSE(shell.undo());
    shell.end_stroke();
}

TEST_CASE("the map list shows decoded names with the edition and groups by edition (#307)", "[editor_ui]") {
    using editor_ui::KnownMap;
    // The game spells O-umlaut as 'g'; the editor list takes UTF-8 from formats::game_text_to_utf8 (main.cpp).
    CHECK(formats::game_text_to_utf8("GgTEBORG") == "G\xC3\x96TEBORG");
    const std::vector<KnownMap> maps{{.name = "BERLIN", .folder = "a", .edition = "de-cd"},
                                     {.name = "COME", .folder = "b", .edition = "en-floppy-a"},
                                     {.name = "BERLIN", .folder = "c", .edition = "de-floppy-v106"},
                                     {.name = "PARIS", .folder = "d", .edition = "de-cd"},
                                     {.name = "MINE", .folder = "e"}};
    CHECK(editor_ui::map_label(maps[0], editor_ui::Lang::de) == "BERLIN - Deutsche CD");
    CHECK(editor_ui::map_label(maps[1], editor_ui::Lang::en) == "COME - Floppy (EN)");
    CHECK(editor_ui::map_label(maps[2], editor_ui::Lang::de) == "BERLIN - Diskette (DE, v1.06)");
    CHECK(editor_ui::map_label(maps[4], editor_ui::Lang::de) == "MINE");
    CHECK(editor_ui::edition_label("future-edition", editor_ui::Lang::de) == "future-edition");
    const auto grouped = editor_ui::grouped_maps(maps);
    REQUIRE(grouped.size() == 5);
    CHECK(grouped[0]->folder == "a");
    CHECK(grouped[1]->folder == "d");  // same edition as the first, kept together
    CHECK(grouped[2]->folder == "b");
    CHECK(grouped[3]->folder == "c");
    CHECK(grouped[4]->folder == "e");
}

TEST_CASE("the editor's question dialogs are as wide as their title and text (#308)", "[editor_ui]") {
    const auto res = resources();
    for (const auto lang : {editor_ui::Lang::de, editor_ui::Lang::en}) {
        for (const char* which : {"discard", "exit", "open"}) {
            INFO(which << (lang == editor_ui::Lang::de ? " de" : " en"));
            editor_ui::EditorShell shell(res, {.autosave = false, .can_return_to_title = true});
            shell.set_language(lang);
            shell.new_blank(2);
            const std::string name = std::string{"###"} + which;
            const fs::path dir = temp_dir("dialogs");
            if (name == "###open") {
                REQUIRE(shell.save_as(dir / "MAP02"));  // clean map: Open goes straight to the list
            } else {
                shell.stroke_height({40, 40}, 4);
            }
            if (name == "###discard") {
                shell.request(Action::open);
            } else if (name == "###exit") {
                shell.request_exit();
            } else {
                shell.request(Action::open);  // a clean map: straight to the list
            }
            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.DisplaySize = ImVec2(1280, 720);
            io.DeltaTime = 1.0F / 60.0F;
            io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
            io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
            const render::Presentation where{
                .logical = {1280, 720}, .dest = {0, 0, 1280, 720}, .scale = 1, .smooth = false};
            for (int frame = 0; frame < 5; ++frame) {
                ImGui::NewFrame();
                shell.frame(where);
                ImGui::Render();
            }
            const ImGuiWindow* w = ImGui::FindWindowByName(name.c_str());
            REQUIRE(w != nullptr);
            const char* title = editor_ui::tr(name == "###discard" ? editor_ui::Str::discard_changes
                                              : name == "###exit"  ? editor_ui::Str::exit_title
                                                                   : editor_ui::Str::open_title,
                                              lang);
            CHECK(w->Size.x >= ImGui::CalcTextSize(title).x + 2.0F * ImGui::GetStyle().WindowPadding.x);
            if (name == "###discard") {
                CHECK(w->Size.x >= ImGui::CalcTextSize(editor_ui::tr(editor_ui::Str::discard_message, lang)).x * 0.3F);
                CHECK(w->Size.y > 3.0F * ImGui::GetFontSize());  // the question and the buttons are there
            }
            ImGui::DestroyContext();
        }
    }
}

TEST_CASE("editor map view clips terrain per pixel at its off-grid edges (#398)", "[editor_ui]") {
    oa4::editor_ui::MapView view;
    view.set_area({301, 47, 1011, 520});  // dock node edges are not multiples of 8
    CHECK(view.viewport().pixel_clip);
}
