#pragma once
// The Super Project tool of the editor shell (SP.2, docs/design/super-project.md 3): a click on a map cell picks the
// line through it (the allowed start found by walking back against the direction, super-projects.md 9) and sets the
// chosen project there with the chosen stage (state 0 / 1 with k cells / 2 finished) through set_super_project; a
// project already set is cleared first (one undo step for both). The right button clears the chosen project.
#include <cstdint>
#include <optional>
#include <vector>

#include "oa4/editor/commands.hpp"
#include "oa4/editor_ui/texts.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::editor {
class Document;
}

namespace oa4::editor_ui {

struct SuperProjectSettings {
    std::int32_t project = 1;  // 0 HGV, 1 Schwebebahn
    std::int32_t flag = 1;     // 0: d = 3, 1: d = 5
    std::int32_t state = 1;    // 0 picked, 1 under construction, 2 finished
    std::int32_t cells = 5;    // state 1: cells built
};

class SuperProjectTool {
public:
    [[nodiscard]] SuperProjectSettings& settings() noexcept { return settings_; }

    // The commands of a click on `cell` (empty when the cell has no pick: rows 0..5, 127).
    [[nodiscard]] std::vector<editor::Command> click_commands(const editor::Document& doc, render::Point cell,
                                                              bool remove) const;
    // The settings panel with the chosen project's words, its line length and total; returns the command of the
    // panel's remove button.
    [[nodiscard]] std::optional<editor::Command> ui_panel(Lang lang, const editor::Document* doc);

private:
    SuperProjectSettings settings_{};
};

}  // namespace oa4::editor_ui
