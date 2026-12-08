// The editor's input conventions follow the game (#242, package B): Ctrl = remove, Shift = build over, E / Q for the
// working level, Alt + wheel for the level and the plain wheel for the zoom, F1 for the key help, tooltips with the
// keys and the 30 % disabled look. Every convention is driven through the editor script, as the play-tests do.
#include <imgui.h>
#include <imgui_internal.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "oa4/app/keymap.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/editor_ui/script.hpp"
#include "oa4/editor_ui/shell.hpp"
#include "oa4/ui/disabled.hpp"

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

struct FakeHost final : editor_ui::ScriptHost {
    void wait_frames(std::uint64_t) override {}
    bool shot(const std::filesystem::path&, bool) override { return true; }
};

std::string run(editor_ui::EditorShell& shell, const std::string& text) {
    FakeHost host;
    std::string error;
    const auto script = editor_ui::parse_script(text, error);
    REQUIRE(script.has_value());
    for (const editor_ui::ScriptStep& step : script->steps) {
        if (const std::string why = editor_ui::run_script_step(shell, host, step); !why.empty()) {
            return "line " + std::to_string(step.line) + ": " + why;
        }
    }
    return {};
}

// The player's own keys are process-wide: a test that rebinds restores the table's keys.
struct KeyReset {
    ~KeyReset() { app::set_key_overrides({}); }
};

}  // namespace

TEST_CASE("editor input: Ctrl removes (lowers), the right button still does for one more version",
          "[editor_ui][input]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::en, .autosave = false});
    shell.new_blank(1);
    REQUIRE(shell.document() != nullptr);
    const std::string flat = shell.document()->state_hash();
    CHECK(run(shell, "{\"do\":\"tool\",\"name\":\"height\"}\n{\"do\":\"click\",\"x\":20,\"y\":20}\n").empty());
    const std::string raised = shell.document()->state_hash();
    CHECK(raised != flat);
    CHECK(run(shell, "{\"do\":\"click\",\"x\":20,\"y\":20,\"ctrl\":true}\n").empty());
    CHECK(shell.document()->state_hash() == flat);
    // The old key: the right button lowers as well.
    CHECK(
        run(shell, "{\"do\":\"click\",\"x\":20,\"y\":20}\n{\"do\":\"click\",\"x\":20,\"y\":20,\"button\":\"right\"}\n")
            .empty());
    CHECK(shell.document()->state_hash() == flat);
    CHECK_THAT(run(shell, "{\"do\":\"click\",\"x\":20,\"y\":20,\"button\":\"middle\"}\n"), ContainsSubstring("button"));

    // The same meanings as pure functions (what the mouse code asks).
    using editor_ui::Button;
    CHECK(editor_ui::click_intent(Button::left, {.ctrl = true}).secondary);
    CHECK_FALSE(editor_ui::click_intent(Button::left, {.ctrl = true}).legacy);
    CHECK(editor_ui::click_intent(Button::right, {}).secondary);
    CHECK(editor_ui::click_intent(Button::right, {}).legacy);
    CHECK_FALSE(editor_ui::click_intent(Button::right, {.ctrl = true}).legacy);
    CHECK_FALSE(editor_ui::click_intent(Button::left, {}).secondary);
}

TEST_CASE("editor input: Shift + click builds over what stands there", "[editor_ui][input]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::en, .autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    shell.set_tool(editor_ui::Tool::building);
    editor::Brush& b = shell.catalogue().building_brush();
    b = {};
    b.kind = editor::Brush::Kind::tower;
    b.sprite = 0x98;
    b.storeys = 3;
    const render::Point cell{44, 44};
    CHECK(run(shell, "{\"do\":\"click\",\"x\":44,\"y\":44}\n").empty());
    const auto first = doc.map().cell_sprite(cell.x, cell.y, 3);
    CHECK(first == 0x98);
    // Shift + click puts the next building over it: the old one goes first, in the same undo step.
    b = {};
    b.kind = editor::Brush::Kind::factory;
    b.large = true;
    const auto steps = doc.history().cursor();
    CHECK(run(shell, "{\"do\":\"click\",\"x\":44,\"y\":44,\"shift\":true}\n").empty());
    CHECK(doc.map().cell_sprite(cell.x, cell.y, 3) == 0x3B);
    CHECK(doc.history().cursor() == steps + 1);
    CHECK(run(shell, "{\"do\":\"undo\"}\n").empty());
    CHECK(doc.map().cell_sprite(cell.x, cell.y, 3) == first);
    // The modifier as the mouse code reads it: Shift on the left button, never with Ctrl or the right button.
    CHECK(editor_ui::click_intent(editor_ui::Button::left, {.shift = true}).over);
    CHECK_FALSE(editor_ui::click_intent(editor_ui::Button::left, {}).over);
    CHECK_FALSE(editor_ui::click_intent(editor_ui::Button::left, {.ctrl = true, .shift = true}).over);
    CHECK_FALSE(editor_ui::click_intent(editor_ui::Button::right, {.shift = true}).over);
}

TEST_CASE("editor input: E / Q and Alt + wheel change the level, the plain wheel zooms", "[editor_ui][input]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::en, .autosave = false});
    shell.new_blank(1);
    CHECK(run(shell, R"({"do":"level","level":5}
{"do":"key","key":"E"}
{"do":"expect","level":6}
{"do":"key","key":"Q"}
{"do":"key","key":"Q"}
{"do":"expect","level":4}
{"do":"wheel","delta":1,"alt":true}
{"do":"expect","level":5,"zoom":1}
{"do":"wheel","delta":-1}
{"do":"expect","level":5,"zoom":2}
{"do":"wheel","delta":1}
{"do":"expect","level":5,"zoom":1}
{"do":"key","key":"F5"}
{"do":"expect","zoom":2}
)")
              .empty());
    // The old keys work one more version where they do not collide: Page Up / Down, Ctrl + wheel.
    CHECK(run(shell, R"({"do":"key","key":"PageUp"}
{"do":"expect","level":6}
{"do":"key","key":"PageDown"}
{"do":"wheel","delta":1,"ctrl":true}
{"do":"expect","level":6}
{"do":"wheel","delta":-1,"ctrl":true}
{"do":"expect","level":5,"zoom":2}
)")
              .empty());
    CHECK(editor_ui::wheel_use({.alt = true}) == editor_ui::WheelUse::level);
    CHECK(editor_ui::wheel_use({}) == editor_ui::WheelUse::zoom);
    // The station tool turns its choice with the plain wheel: the zoom is left alone there, Alt + wheel still steps.
    CHECK(run(shell, R"({"do":"tool","name":"station"}
{"do":"wheel","delta":1,"alt":true}
{"do":"expect","level":6}
)")
              .empty());
}

TEST_CASE("editor input: the keys are the key table's, rebindable, H stays the Height tool", "[editor_ui][input]") {
    const KeyReset reset;
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::en, .autosave = false});
    shell.new_blank(1);
    CHECK(
        run(shell, "{\"do\":\"key\",\"key\":\"H\"}\n{\"do\":\"expect\",\"tool\":\"height\",\"help\":false}\n").empty());
    CHECK(run(shell, "{\"do\":\"key\",\"key\":\"F1\"}\n{\"do\":\"expect\",\"help\":true}\n").empty());
    CHECK(run(shell, "{\"do\":\"key\",\"key\":\"F1\"}\n{\"do\":\"expect\",\"help\":false}\n").empty());
    CHECK_FALSE(run(shell, "{\"do\":\"key\",\"key\":\"X\"}\n").empty());

    // A player's own key (set in the game's keybindings window) counts in the editor, the old one is free.
    app::KeyOverrideMap keys;
    const auto outcome = app::rebind_key(keys, app::KeyAction::editor_level_up, {.key = ui::Key::character, .ch = 'x'});
    CHECK(outcome.result == app::RebindResult::ok);
    CHECK(run(shell, R"({"do":"level","level":5}
{"do":"key","key":"X"}
{"do":"expect","level":6}
)")
              .empty());
    CHECK_FALSE(run(shell, "{\"do\":\"key\",\"key\":\"E\"}\n").empty());
    // A key another action of the editor has is refused.
    const auto clash = app::rebind_key(keys, app::KeyAction::editor_level_down, {.key = ui::Key::character, .ch = 'x'});
    CHECK(clash.result == app::RebindResult::conflict);
    CHECK(clash.other == app::KeyAction::editor_level_up);
    // Every editor row is in the table with its own context.
    int rows = 0;
    for (const app::KeyBinding& b : app::key_bindings()) {
        if (b.group == app::KeyGroup::editor) {
            ++rows;
            CHECK((b.context == app::KeyContext::editor || b.context == app::KeyContext::editor_station));
        }
    }
    CHECK(rows ==
          static_cast<int>(app::KeyAction::editor_pan) - static_cast<int>(app::KeyAction::editor_tool_select) + 1);
}

TEST_CASE("editor input: tool tooltips show the key, in German and English", "[editor_ui][input]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::en, .autosave = false});
    shell.new_blank(1);
    CHECK(run(shell, R"({"do":"expect","tooltip":"rail","contains":"Key: R"}
{"do":"expect","tooltip":"scenario","contains":"C"}
{"do":"lang","lang":"de"}
{"do":"expect","tooltip":"rail","contains":"Taste: R"}
)")
              .empty());
    for (const editor_ui::ToolInfo& info : editor_ui::tools()) {
        for (const auto lang : {editor_ui::Lang::de, editor_ui::Lang::en}) {
            shell.set_language(lang);
            const std::string tip = shell.tool_tooltip(info.tool);
            INFO(tip);
            CHECK(tip.size() > 10);
            CHECK_THAT(tip, ContainsSubstring(std::string(1, info.key)));
        }
    }
    CHECK_THAT(shell.level_tooltip(), ContainsSubstring("ALT + WHEEL"));
    CHECK_FALSE(run(shell, "{\"do\":\"expect\",\"tooltip\":\"rail\",\"contains\":\"nonsense\"}\n").empty());
}

TEST_CASE("editor input: the help window opens with F1 and disabled controls use the game's 30 percent",
          "[editor_ui][input]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.lang = editor_ui::Lang::en, .autosave = false});
    shell.new_blank(1);
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280.0F, 720.0F);
    io.DeltaTime = 1.0F / 60.0F;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    const render::Presentation where{.logical = {1280, 720}, .dest = {0, 0, 1280, 720}, .scale = 1, .smooth = false};
    const auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) {
            ImGui::NewFrame();
            shell.frame(where);
            ImGui::Render();
        }
    };
    CHECK(ImGui::GetStyle().DisabledAlpha != static_cast<float>(ui::kDisabledOpacity));
    frames(3);
    CHECK(ImGui::GetStyle().DisabledAlpha == static_cast<float>(ui::kDisabledOpacity));
    CHECK(ImGui::FindWindowByName("###keyhelp") == nullptr);
    CHECK(run(shell, "{\"do\":\"key\",\"key\":\"F1\"}\n").empty());
    frames(3);
    const ImGuiWindow* help = ImGui::FindWindowByName("###keyhelp");
    REQUIRE(help != nullptr);
    CHECK(help->WasActive);
    CHECK_FALSE(help->Hidden);
    ImGui::DestroyContext();
}
