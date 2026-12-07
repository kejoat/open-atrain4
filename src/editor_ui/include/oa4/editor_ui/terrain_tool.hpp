#pragma once
// The terrain tool of the editor shell (roadmap M9.4): raise/lower, level, smooth, set height and water with the
// round brush of editor/terrain.hpp. A mouse stroke is one transaction (one undo step, opened by the shell); the tool
// turns pointer positions into TerrainEdit commands (once per cell and stroke) and computes the brush preview: the
// brush cells, the cells the propagation moves as well, and the occupied cells that refuse the edit.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "oa4/editor/terrain.hpp"
#include "oa4/editor_ui/texts.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::editor {
class Document;
}

namespace oa4::editor_ui {

struct TerrainSettings {
    editor::TerrainOp op = editor::TerrainOp::raise;
    std::int32_t strength = 4;      // quarters per application (raise, lower, smooth)
    std::int32_t height = 12;       // set height
    std::int32_t water_height = 8;  // corners of water cells (below 12)
    bool smooth_slopes = false;     // raise/lower: build a dome with even slopes instead of a terraced hill (#151)
};

struct TerrainPreview {
    std::vector<render::Point> brush{};    // cells of the brush
    std::vector<render::Point> follow{};   // other cells whose corners move (propagation)
    std::vector<render::Point> blocked{};  // occupied cells that refuse the edit
    bool ok = true;
    std::string message{};
};

// A game level by name for the simple mode: "Meeresgrund" (0), shore (1, 2), "Normales Land" (3), "Hügel 1".. (4..15).
[[nodiscard]] std::string terrain_level_name(int level, Lang lang);

class TerrainTool {
public:
    [[nodiscard]] TerrainSettings& settings() noexcept { return settings_; }
    [[nodiscard]] const TerrainSettings& settings() const noexcept { return settings_; }

    // Starts a stroke at `cell`; `secondary` (right button) turns raise into lower and lower into raise. The level
    // tool takes the height of the centre point here for the whole stroke.
    void start(const editor::Document& doc, render::Point cell, bool secondary);
    // The command for the brush at `cell` inside the stroke; nullopt when the stroke was already applied there.
    [[nodiscard]] std::optional<editor::TerrainEdit> next(render::Point cell, std::int32_t radius);
    void finish() noexcept;
    [[nodiscard]] bool in_stroke() const noexcept { return stroke_; }
    // Undo label of the stroke ("terrain raise").
    [[nodiscard]] std::string stroke_label() const;

    // The command the tool would send at `cell` now (outside a stroke: the primary button).
    [[nodiscard]] editor::TerrainEdit edit_at(render::Point cell, std::int32_t radius) const;
    // Dry run of edit_at (cached while the document, cell, radius and settings stay the same).
    [[nodiscard]] const TerrainPreview& preview(const editor::Document& doc, render::Point cell,
                                                std::int32_t radius) const;

    // The settings panel (ImGui; call inside a window). Simple mode (`expert` false, #71 item 13): strength gentle /
    // medium / strong, the height as a game level by name, water shallow / deep / very deep.
    void ui_panel(Lang lang, bool expert = true);

private:
    void ui_simple(Lang lang);
    void ui_smooth_toggle(Lang lang);
    [[nodiscard]] editor::TerrainOp effective_op() const noexcept;

    TerrainSettings settings_{};
    bool stroke_ = false;
    bool secondary_ = false;
    std::int32_t level_height_ = 12;
    std::vector<render::Point> applied_{};

    // The last preview with its key (state hash, edit): the overlay asks every frame.
    mutable std::string cache_hash_{};
    mutable std::string cache_edit_{};
    mutable TerrainPreview cache_{};
};

}  // namespace oa4::editor_ui
