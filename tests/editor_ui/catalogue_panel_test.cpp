// Catalogue panel and painting through the editor shell (M9.5): ground strokes as one undo step, the pick action,
// "catalogue full" in the status line with the counts, and the panel drawn in a bare ImGui context.
#include <imgui.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <string>

#include "oa4/editor/catalogue.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/editor_ui/shell.hpp"

using namespace oa4;
using render::Point;

namespace {

const editor_ui::PreviewSet& preview_set() {
    static const editor_ui::PreviewSet set = editor_ui::make_preview_set();
    return set;
}

editor_ui::EditorResources preview_resources() {
    editor_ui::EditorResources r;
    r.graphics = &preview_set().graphics;
    r.view_tables = preview_set().tables;
    r.palette = preview_set().palette;
    r.preview = true;
    return r;
}

editor::Stack ground(std::uint8_t sprite, std::uint8_t top) {
    editor::Stack s{};
    s.fill(sim::transport::kNoSprite);
    s[3] = sprite;
    s[4] = top;
    return s;
}

}  // namespace

TEST_CASE("ground painting: a stroke is one undo step, pick copies a stack, full catalogue refuses",
          "[editor_ui][catalogue]") {
    const auto res = preview_resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    shell.set_tool(editor_ui::Tool::ground);
    REQUIRE(shell.tool() == editor_ui::Tool::ground);
    // Raw stacks are the expert mode's (#71); the simple mode paints ground types (simple_mode_test.cpp).
    shell.set_expert(true);
    shell.catalogue().set_raw_ground(true);
    shell.set_brush(3);
    shell.catalogue().ground_brush().stack = ground(0x01, 0x30);

    const std::size_t steps = shell.document()->history().cursor();
    shell.begin_stroke("paint ground");
    shell.paint({20, 20});
    shell.paint({21, 20});
    shell.end_stroke();
    CHECK(shell.document()->history().cursor() == steps + 1);
    CHECK(editor::cell_stack(shell.document()->map(), 20, 20) == ground(0x01, 0x30));
    CHECK(editor::catalogue_problems(shell.document()->map()).empty());

    shell.catalogue().pick(*shell.document(), 20, 20);
    CHECK(shell.catalogue().source() == editor_ui::CataloguePanel::Source::custom);
    CHECK(shell.catalogue().ground_brush().stack == ground(0x01, 0x30));
    CHECK(shell.undo());
    CHECK(editor::cell_stack(shell.document()->map(), 20, 20) != ground(0x01, 0x30));

    // Fill the catalogue, then one more distinct stack: refused, the status names the counts.
    shell.set_brush(1);
    for (int i = 0; editor::catalogue_usage(shell.document()->map()).db_used < editor::kDbUsable; ++i) {
        shell.catalogue().ground_brush().stack =
            ground(static_cast<std::uint8_t>(i & 0xFF), static_cast<std::uint8_t>(0x10 + (i >> 8)));
        shell.paint({i % 128, 2 + i / 128});
        REQUIRE(i < 600);
    }
    shell.catalogue().ground_brush().stack = ground(0x77, 0x77);
    shell.paint({100, 100});
    CHECK_THAT(shell.status(), Catch::Matchers::ContainsSubstring("511 of 511"));

    // The panel draws (meters, tabs, palette) in a bare ImGui context.
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(640.0F, 480.0F);
    io.DeltaTime = 1.0F / 60.0F;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    const render::Presentation where{.logical = {640, 480}, .dest = {0, 0, 640, 480}, .scale = 1, .smooth = false};
    for (int frame = 0; frame < 2; ++frame) {
        ImGui::NewFrame();
        shell.frame(where);
        ImGui::Render();
    }
    CHECK(ImGui::GetDrawData()->TotalVtxCount > 0);
    ImGui::DestroyContext();
}
