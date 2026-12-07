#pragma once
// The Super Project tool of the editor shell (SP.2, docs/design/super-project.md 3): a click on a map cell picks the
// line through it (the allowed start found by walking back against the direction, super-projects.md 9) and sets the
// chosen project there with the chosen stage (state 0 / 1 with k cells / 2 finished) through set_super_project; a
// project already set is cleared first (one undo step for both). The right button clears the chosen project. The
// cursor shows the line a click would set (SP.4 ghost line, preview()).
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

class ThumbnailCache;

struct SuperProjectSettings {
    std::int32_t project = 1;  // 0 HGV, 1 Schwebebahn
    std::int32_t flag = 1;     // 0: d = 3, 1: d = 5
    std::int32_t state = 1;    // 0 picked, 1 under construction, 2 finished
    std::int32_t cells = 5;    // state 1: cells built
};

// SP.4 ghost line of the tool (sim::transport::project_preview, the same rules as the game): the cells of the line
// through the cursor from its start to the map edge, split by validity.
struct SuperProjectPreview {
    std::int32_t level = -1;             // project_level; -1 = refused
    std::int32_t track_level = -1;       // level the cells are drawn on: the preview's cell level + 1 (the track)
    std::vector<render::Point> free;     // passes the level test
    std::vector<render::Point> blocked;  // fails it at L or L + 1 (red)
    std::vector<render::Point> stall;    // passes it, but the build step would wait there
};

class SuperProjectTool {
public:
    [[nodiscard]] SuperProjectSettings& settings() noexcept { return settings_; }

    // The ghost line of a click on `cell` (empty when the cell has no pick). Pure: the document is not changed.
    [[nodiscard]] SuperProjectPreview preview(const editor::Document& doc, render::Point cell) const;

    // The commands of a click on `cell` (empty when the cell has no pick: rows 0..5, 127).
    [[nodiscard]] std::vector<editor::Command> click_commands(const editor::Document& doc, render::Point cell,
                                                              bool remove) const;
    // The settings panel with the chosen project's words, its line length and total; returns the command of the
    // panel's remove button. Simple mode (`expert` false, #71 item 17): the progress as planned / building / finished,
    // the projects as pictures and the line directions as arrows (#93), no raw record values.
    [[nodiscard]] std::optional<editor::Command> ui_panel(Lang lang, const editor::Document* doc, bool expert = true,
                                                          ThumbnailCache* thumbs = nullptr);

private:
    SuperProjectSettings settings_{};
};

}  // namespace oa4::editor_ui
