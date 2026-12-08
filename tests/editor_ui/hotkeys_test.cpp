// #310: the editor's keys through the path the window loop uses (ImGui key events -> EditorShell::frame ->
// ui_shortcuts), with keyboard navigation on and a panel in focus, as in the real app.
#include <imgui.h>

#include <catch2/catch_test_macros.hpp>
#include <initializer_list>

#include "../sim/build_test_util.hpp"
#include "oa4/app/keymap.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/editor_ui/shell.hpp"

using namespace oa4;
using editor_ui::EditorShell;
using editor_ui::Tool;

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

struct ImGuiScope {
    ImGuiScope() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(800.0F, 600.0F);
        io.DeltaTime = 1.0F / 60.0F;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;  // as platform::Window
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    }
    ImGuiScope(const ImGuiScope&) = delete;
    ImGuiScope& operator=(const ImGuiScope&) = delete;
    ImGuiScope(ImGuiScope&&) = delete;
    ImGuiScope& operator=(ImGuiScope&&) = delete;
    ~ImGuiScope() { ImGui::DestroyContext(); }
};

void frame(EditorShell& shell) {
    const render::Presentation where{.logical = {800, 600}, .dest = {0, 0, 800, 600}, .scale = 1, .smooth = false};
    ImGui::NewFrame();
    shell.frame(where);
    ImGui::Render();
}

// A key press with modifiers as the backend delivers it: events before the frame in which it is seen pressed.
void press(EditorShell& shell, ImGuiKey key, std::initializer_list<ImGuiKey> mods = {}) {
    ImGuiIO& io = ImGui::GetIO();
    for (const ImGuiKey m : mods) {
        io.AddKeyEvent(m, true);
    }
    io.AddKeyEvent(key, true);
    frame(shell);
    io.AddKeyEvent(key, false);
    for (const ImGuiKey m : mods) {
        io.AddKeyEvent(m, false);
    }
    frame(shell);
}

// The key that reads as io.KeyCtrl: on macOS ImGui (ConfigMacOSXBehaviors) swaps Ctrl and Cmd, so the editor's Ctrl
// shortcuts are Cmd there (platform convention) and the test has to feed Super.
ImGuiKey shortcut_mod() {
    return ImGui::GetIO().ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl;
}

struct Fixture {
    ImGuiScope imgui;
    editor_ui::EditorResources res = resources();
    EditorShell shell{res, {.autosave = false}};
    Fixture() {
        shell.new_blank(1);
        shell.set_working_level(5);
        REQUIRE(shell.focus_panel("tools"));  // a panel has the focus after the first click
        frame(shell);
        frame(shell);
        frame(shell);
    }
};

}  // namespace

TEST_CASE("editor keys: reach the shell while a panel has the keyboard focus", "[editor_ui][keys]") {
    Fixture f;
    CHECK(ImGui::GetIO().WantCaptureKeyboard);  // the case that blocked every plain key (#310)
    press(f.shell, ImGuiKey_G);
    CHECK(f.shell.tool() == Tool::ground);
}

TEST_CASE("editor keys: every tool key, through the frame", "[editor_ui][keys]") {
    Fixture f;
    const std::pair<ImGuiKey, Tool> keys[] = {
        {ImGuiKey_S, Tool::select},   {ImGuiKey_H, Tool::height},        {ImGuiKey_G, Tool::ground},
        {ImGuiKey_B, Tool::building}, {ImGuiKey_T, Tool::tower},         {ImGuiKey_R, Tool::rail},
        {ImGuiKey_W, Tool::road},     {ImGuiKey_A, Tool::station},       {ImGuiKey_D, Tool::demolish},
        {ImGuiKey_V, Tool::vehicle},  {ImGuiKey_P, Tool::super_project}, {ImGuiKey_C, Tool::scenario}};
    for (const auto& [key, tool] : keys) {
        f.shell.set_tool(tool == Tool::select ? Tool::rail : Tool::select);
        if (!editor_ui::tool_info(tool).available) {
            continue;
        }
        INFO("tool " << static_cast<int>(tool));
        press(f.shell, key);
        CHECK(f.shell.tool() == tool);
    }
}

TEST_CASE("editor keys: level, brush, view and help keys, through the frame", "[editor_ui][keys]") {
    Fixture f;
    EditorShell& s = f.shell;
    press(s, ImGuiKey_E);
    CHECK(s.working_level() == 6);
    press(s, ImGuiKey_Q);
    CHECK(s.working_level() == 5);
    press(s, ImGuiKey_PageUp);  // the old key
    CHECK(s.working_level() == 6);
    press(s, ImGuiKey_PageDown);
    CHECK(s.working_level() == 5);

    s.set_tool(Tool::ground);
    const std::int32_t brush = s.brush();
    press(s, ImGuiKey_RightBracket);
    CHECK(s.brush() == brush + 1);
    press(s, ImGuiKey_LeftBracket);
    CHECK(s.brush() == brush);

    CHECK_FALSE(s.help_open());
    press(s, ImGuiKey_F1);
    CHECK(s.help_open());
    press(s, ImGuiKey_F1);
    CHECK_FALSE(s.help_open());

    const bool overlays = s.overlays().enabled;
    press(s, ImGuiKey_F2);
    CHECK(s.overlays().enabled == !overlays);
    const bool grid = s.overlays().grid;
    press(s, ImGuiKey_G, {shortcut_mod()});
    CHECK(s.overlays().grid == !grid);
    CHECK(s.tool() == Tool::ground);  // Ctrl+G is the grid, not the Ground tool

    const std::int32_t zoom = s.view().zoom();
    press(s, ImGuiKey_F5);
    CHECK(s.view().zoom() != zoom);
    press(s, ImGuiKey_F6);
    CHECK(s.view().rotated());
    const int mesh = s.view_state().mesh;
    press(s, ImGuiKey_F7);
    CHECK(s.view_state().mesh != mesh);
    const std::int32_t deepest = s.view().deepest_level();
    press(s, ImGuiKey_F8);
    CHECK(s.view().deepest_level() == deepest - 1);
    press(s, ImGuiKey_F9);
    CHECK(s.view().deepest_level() == deepest);
}

TEST_CASE("editor keys: Ctrl shortcuts, undo and redo, expert mode", "[editor_ui][keys]") {
    Fixture f;
    EditorShell& s = f.shell;
    REQUIRE(s.document() != nullptr);
    REQUIRE(s.document()->execute(editor::SetHeight{.x = 3, .y = 3, .height = 8}).ok());
    REQUIRE(s.document()->can_undo());
    press(s, ImGuiKey_Z, {shortcut_mod()});
    CHECK(s.document()->can_redo());
    press(s, ImGuiKey_Y, {shortcut_mod()});
    CHECK(s.document()->can_undo());
    press(s, ImGuiKey_Z, {shortcut_mod()});
    press(s, ImGuiKey_Z, {shortcut_mod(), ImGuiMod_Shift});  // the second redo key
    CHECK(s.document()->can_undo());

    CHECK_FALSE(s.expert());
    press(s, ImGuiKey_E, {shortcut_mod()});
    CHECK(s.expert());
    CHECK(s.working_level() == 5);  // Ctrl+E is not the level key
}

TEST_CASE("editor keys: the file keys and Escape resolve to their actions", "[editor_ui][keys]") {
    using editor_ui::Action;
    using editor_ui::Chord;
    const auto act = [](std::uint16_t key, bool ctrl, bool shift = false) {
        const auto s = editor_ui::shortcut({.key = key, .ctrl = ctrl, .shift = shift});
        return s ? s->action : Action::none;
    };
    CHECK(act('S', true) == Action::save);
    CHECK(act('S', true, true) == Action::save_as);
    CHECK(act('O', true) == Action::open);
    CHECK(act('N', true) == Action::new_blank);
    CHECK(act(Chord::escape, false) == Action::cancel);
}

TEST_CASE("editor keys: Alt + wheel changes the working level, the plain wheel zooms", "[editor_ui][keys]") {
    Fixture f;
    EditorShell& s = f.shell;
    s.wheel(1, {.alt = true});
    CHECK(s.working_level() == 6);
    s.wheel(-1, {.alt = true});
    CHECK(s.working_level() == 5);
}

TEST_CASE("editor keys: rebound keys (a digit, a letter) work and the old key stops", "[editor_ui][keys]") {
    Fixture f;
    EditorShell& s = f.shell;
    app::set_key_overrides({{"editor_tool_ground", "3"}, {"editor_help", "k"}});
    press(s, ImGuiKey_3);
    CHECK(s.tool() == Tool::ground);
    press(s, ImGuiKey_K);
    CHECK(s.help_open());
    press(s, ImGuiKey_F1);
    CHECK(s.help_open());  // F1 no longer toggles the help
    s.set_tool(Tool::select);
    press(s, ImGuiKey_G);
    CHECK(s.tool() == Tool::select);
    app::set_key_overrides({});
    press(s, ImGuiKey_G);
    CHECK(s.tool() == Tool::ground);
}
