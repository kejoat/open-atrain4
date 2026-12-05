#pragma once
// The scenario tool of the editor shell (key C; docs/design/map-editor.md 4.9, E6; roadmap M9.9): the AV fields the
// original keeps at a new game (map name, scenario profile = target slot, start camera of both map windows, the five
// loan slots, Stammkapital, economy index) and the remake-only options of OPENA4.JSON (start cash and date,
// description de / en, marked "DOSBox ignores this"). The panel edits a copy of the document's values; "Apply" turns
// the differences into the editor's scenario commands (one undo step) plus the new map info. Pure parts
// (read_scenario, scenario_commands) are unit-tested without ImGui.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "oa4/editor/commands.hpp"
#include "oa4/editor/scenario.hpp"
#include "oa4/editor_ui/texts.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::editor {
class Document;
}

namespace oa4::editor_ui {

struct StartCamera {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t zoom = 1;    // 1 normal, 2 wide
    std::int32_t level = 15;  // deepest visible level
    bool operator==(const StartCamera&) const = default;
};

struct StartLoan {
    std::int32_t amount = 0;  // units of 10 DM at the start (the file stores x 4); 0 = empty slot
    std::int32_t rate = 0;
    std::int32_t year = 1;  // due date
    std::int32_t month = 4;
    std::int32_t day = 1;
    bool operator==(const StartLoan&) const = default;
};

// Everything the panel shows, in the units of the commands.
struct ScenarioValues {
    std::string name{};
    std::int32_t profile = 1;  // AV 0x0000, 1..10
    std::array<StartCamera, 2> camera{};
    std::array<StartLoan, 5> loans{};
    std::int32_t stammkapital = 0;  // units of 10 DM
    std::int32_t economy_index = 100;
    editor::ScenarioOptions options{};
    bool operator==(const ScenarioValues&) const = default;
};

[[nodiscard]] ScenarioValues read_scenario(const editor::Document& doc);

// What "Apply" hands to the shell: the commands for the changed AV fields (in field order, each a scenario command of
// commands.hpp) and the remake-only options when they changed.
struct ScenarioEdit {
    std::vector<editor::Command> commands{};
    std::optional<editor::ScenarioOptions> options{};
    [[nodiscard]] bool empty() const noexcept { return commands.empty() && !options; }
};
[[nodiscard]] ScenarioEdit scenario_edit(const ScenarioValues& from, const ScenarioValues& to);

class ScenarioTool {
public:
    // The values being edited (loaded from the document when it changes outside the panel).
    [[nodiscard]] ScenarioValues& values() noexcept { return edit_; }
    // Loads the document's values unless the panel holds unapplied edits of the same document state.
    void sync(const editor::Document& doc);
    // Drops the unapplied edits.
    void reset(const editor::Document& doc);
    [[nodiscard]] bool modified() const noexcept { return edit_ != base_; }

    // The panel (ImGui; call inside a window). `view` = the top-left cell of the editor's map view (button "start
    // camera = current view"). Returns the edit of the Apply button for the shell (EditorShell::apply_scenario).
    std::optional<ScenarioEdit> ui_panel(Lang lang, const editor::Document* doc,
                                         std::optional<render::Point> view = std::nullopt);

private:
    ScenarioValues base_{};
    ScenarioValues edit_{};
    std::string base_hash_{};
    std::string base_info_{};
    std::array<char, 18> name_buf_{};
    std::array<char, 512> desc_de_{};
    std::array<char, 512> desc_en_{};
};

}  // namespace oa4::editor_ui
