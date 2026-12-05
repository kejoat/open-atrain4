#pragma once
// The vehicle tool of the editor shell (roadmap M9.8, docs/design/map-editor.md 4.8, ui.md 16.4): buy into a slot
// without cost (model, cars, name), place and remove on the map with the game's placement (transport.md 6.2), reverse,
// the month mask, the schedule window's stop list and edits (with the game's router), the raw departure nibbles and
// PM / TURN bits per station, and the AP / PB junction choices. Every action is a command of editor/vehicle_tools.hpp
// or a sim command in free mode; this class maps the panel and the mouse to them and caches the cursor preview.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "oa4/editor/vehicle_tools.hpp"
#include "oa4/editor_ui/texts.hpp"
#include "oa4/editor_ui/transport_tool.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::editor {
class Document;
}

namespace oa4::editor_ui {

// Left click: place the selected vehicle, or reverse the vehicle under the pointer. The right button removes the
// vehicle under the pointer in both modes.
enum class VehicleMode : std::uint8_t { place, reverse };

struct VehicleSettings {
    std::int32_t slot = 0;    // selected slot 0..49 (50 / 51 are read-only, E10)
    std::int32_t model = 18;  // purchase: model of the slot's range
    std::int32_t cars = 3;    // purchase: 2..5 for trains (buses have one)
    VehicleMode mode = VehicleMode::place;
};

class VehicleTool {
public:
    [[nodiscard]] VehicleSettings& settings() noexcept { return settings_; }
    [[nodiscard]] const VehicleSettings& settings() const noexcept { return settings_; }

    // The command of a map click at `cell`, `level` (editor::vehicle_level); `remove` = right button.
    [[nodiscard]] ToolCommand command(const editor::Document& doc, render::Point cell, std::int32_t level,
                                      bool remove) const;
    // Dry run of command(): the clicked cell and the selected vehicle's cars (cached while the document and the inputs
    // stay the same).
    [[nodiscard]] const TransportPreview& preview(const editor::Document& doc, render::Point cell, std::int32_t level,
                                                  bool remove) const;

    // The panel (ImGui; call inside a window). Returns a command of its buttons for the shell to execute as one undo
    // step.
    std::optional<editor::Command> ui_panel(Lang lang, const editor::Document* doc);

private:
    std::optional<editor::Command> ui_purchase(Lang lang, const editor::Document& doc);
    std::optional<editor::Command> ui_schedule(Lang lang, const editor::Document& doc);
    std::optional<editor::Command> ui_junctions(Lang lang, const editor::Document& doc);

    VehicleSettings settings_{};
    // Panel state: the name being edited (for name_slot_), the selected stop row and its time, the station picked.
    std::int32_t name_slot_ = -1;
    std::string name_edit_{};
    std::int32_t row_ = 0;
    std::int32_t hour_ = 8;
    std::int32_t station_ = 0;

    mutable std::string cache_hash_{};
    mutable std::string cache_key_{};
    mutable TransportPreview cache_{};
};

}  // namespace oa4::editor_ui
