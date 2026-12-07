// The scenario tool of the editor shell (key C, M9.9): the panel's values are read from AV and OPENA4.JSON, "Apply"
// turns the differences into the scenario commands as one undo step (all or none) plus the remake-only options, and
// the panel draws in a bare ImGui frame without changing the document.
#include "oa4/editor_ui/scenario_tool.hpp"

#include <imgui.h>

#include <catch2/catch_test_macros.hpp>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/editor_ui/shell.hpp"

using namespace oa4;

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

TEST_CASE("scenario tool: values come from AV and the map info", "[editor_ui][scenario]") {
    auto doc = editor::Document::create_blank(editor::Tables{}, 4, "HAFEN");
    const editor_ui::ScenarioValues v = editor_ui::read_scenario(*doc);
    CHECK(v.name == "HAFEN");
    CHECK(v.profile == 4);
    CHECK(v.camera[0].zoom == 1);  // the template's layout words (F-AV-ZOOM)
    CHECK(v.camera[1].zoom == 1);
    CHECK(v.options.empty());
    CHECK(editor_ui::scenario_edit(v, v).empty());
    for (const editor_ui::StartLoan& l : v.loans) {
        CHECK(l.amount == 0);
    }
}

TEST_CASE("scenario tool: Apply is one undo step and every field round-trips", "[editor_ui][scenario]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(2);
    auto& doc = *shell.document();
    shell.set_tool(editor_ui::Tool::scenario);
    REQUIRE(shell.tool() == editor_ui::Tool::scenario);

    editor_ui::ScenarioTool& tool = shell.scenario_tool();
    tool.sync(doc);
    const editor_ui::ScenarioValues before = editor_ui::read_scenario(doc);
    editor_ui::ScenarioValues& v = tool.values();
    v.name = "INSELSTADT";
    v.profile = 7;
    v.camera[0] = {.x = 30, .y = 50, .zoom = 2, .level = 12};
    v.camera[1] = {.x = 60, .y = 10, .zoom = 1, .level = 15};
    v.loans[2] = {.amount = 250'000, .rate = 45, .year = 3, .month = 6, .day = 30};
    v.stammkapital = 3'000'000;
    v.economy_index = 140;
    v.options.start_cash = 4'000'000;
    v.options.start_date = std::array<unsigned, 3>{2, 1, 15};
    v.options.description_de = "Eine Insel.";
    v.options.description_en = "An island.";
    REQUIRE(tool.modified());
    const editor_ui::ScenarioEdit edit = editor_ui::scenario_edit(before, v);
    CHECK(edit.commands.size() == 7);  // name, profile, two cameras, one loan, Stammkapital, economy index
    REQUIRE(edit.options.has_value());

    const std::size_t cursor = doc.history().cursor();
    REQUIRE(shell.apply_scenario(edit));
    CHECK(doc.history().cursor() == cursor + 1);
    const editor_ui::ScenarioValues after = editor_ui::read_scenario(doc);
    CHECK(after == v);
    CHECK(doc.av().state.loan_slots[2].amount == 4 * 250'000);  // stored x 4
    CHECK(doc.av().state.loans == 4 * 250'000);
    tool.sync(doc);
    CHECK_FALSE(tool.modified());

    // Undo takes the AV fields back in one step; the map info is not in the history.
    REQUIRE(shell.undo());
    editor_ui::ScenarioValues undone = editor_ui::read_scenario(doc);
    CHECK(undone.options == v.options);
    undone.options = before.options;
    CHECK(undone == before);
    tool.sync(doc);
    CHECK(tool.values() == editor_ui::read_scenario(doc));  // the panel follows undo
}

TEST_CASE("scenario tool: a refused value applies nothing", "[editor_ui][scenario]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(1);
    auto& doc = *shell.document();
    const std::string hash = doc.state_hash();
    const std::size_t cursor = doc.history().cursor();
    editor_ui::ScenarioValues v = editor_ui::read_scenario(doc);
    editor_ui::ScenarioValues bad = v;
    bad.name = "OK";
    bad.economy_index = 3;  // outside 5..220: the command refuses
    CHECK_FALSE(shell.apply_scenario(editor_ui::scenario_edit(v, bad)));
    CHECK(doc.state_hash() == hash);
    CHECK(doc.history().cursor() == cursor);
    CHECK_FALSE(doc.in_transaction());
    CHECK_FALSE(shell.status().empty());

    bad = v;
    bad.options.start_date = std::array<unsigned, 3>{1, 2, 30};  // 30 February
    CHECK_FALSE(shell.apply_scenario(editor_ui::scenario_edit(v, bad)));
    CHECK(editor::scenario_options_from_json(doc.map_info()).empty());
}

TEST_CASE("scenario tool: the panel draws in a bare ImGui frame", "[editor_ui][scenario]") {
    const auto res = resources();
    editor_ui::EditorShell shell(res, {.autosave = false});
    shell.new_blank(3);
    auto& doc = *shell.document();
    const std::string hash = doc.state_hash();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800.0F, 900.0F);
    io.DeltaTime = 1.0F / 60.0F;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    for (const editor_ui::Lang lang : {editor_ui::Lang::de, editor_ui::Lang::en}) {
        for (const bool remake : {false, true}) {
            for (const bool expert : {false, true}) {
                shell.scenario_tool().values().options.start_cash =
                    remake ? std::optional<std::int32_t>{1'000'000} : std::nullopt;
                for (int frame = 0; frame < 2; ++frame) {
                    ImGui::NewFrame();
                    ImGui::Begin("scenario");
                    CHECK_FALSE(shell.scenario_tool().ui_panel(lang, &doc, render::Point{12, 34}, expert).has_value());
                    CHECK_FALSE(shell.scenario_tool().ui_panel(lang, nullptr).has_value());
                    ImGui::End();
                    ImGui::Render();
                }
                CHECK(ImGui::GetDrawData()->TotalVtxCount > 0);
            }
        }
    }
    ImGui::DestroyContext();
    CHECK(doc.state_hash() == hash);
}

TEST_CASE("scenario tool: the profile by map name, loans in percent and date", "[editor_ui][scenario]") {
    using editor_ui::Lang;
    CHECK(editor_ui::scenario_profile_name(1, Lang::de) == "Berlin");
    CHECK(editor_ui::scenario_profile_name(5, Lang::de) == "Wien");
    CHECK(editor_ui::scenario_profile_name(5, Lang::en) == "Vienna");
    CHECK(editor_ui::scenario_profile_name(10, Lang::en) == "Washington D.C.");
    CHECK(editor_ui::scenario_profile_name(0, Lang::en).empty());
    CHECK(editor_ui::scenario_profile_name(11, Lang::de).empty());

    const auto lines = editor_ui::scenario_profile_lines(save::scenario_profile(5), Lang::en);
    REQUIRE(lines.size() == 3);  // slot 5 switches two news items off
    CHECK(lines[0].find("shares") != std::string::npos);
    CHECK(editor_ui::scenario_profile_lines(save::scenario_profile(1), Lang::de).size() == 2);

    editor_ui::StartLoan loan;
    CHECK(editor_ui::loan_summary(loan, Lang::de).empty());
    loan = {.amount = 50'000, .rate = 9, .year = 3, .month = 4, .day = 1};
    CHECK(editor_ui::loan_summary(loan, Lang::de) == "9 % pro Jahr, fällig 1.4. im Jahr 3");
    CHECK(editor_ui::loan_summary(loan, Lang::en) == "9 % per year, due 4/1 in year 3");
}
