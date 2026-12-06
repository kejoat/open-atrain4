#pragma once
// The rail, road, station and demolish tools of the editor shell (roadmap M9.7, docs/design/map-editor.md 4.5-4.7).
// They send the game's own construction commands in free mode (track drag, slope, station / bus stop, stage) built from
// map cells by editor/transport_tools.hpp, plus the format-tier edits (portals, raw pieces; E3). The rules live in sim
// and editor; this class only maps the mode, the cells and the mouse button to a command and caches the cursor
// preview (a dry run of that command: the cells it would change, or why it is refused).
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "oa4/editor/document.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/editor_ui/texts.hpp"
#include "oa4/editor_ui/tools.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::editor {
class Document;
}

namespace oa4::editor_ui {

class ThumbnailCache;

// Modes of the rail and road tools. Monorail exists for the rail tool only; portal and piece need the format tier.
enum class TrackMode : std::uint8_t { track, tunnel, bridge, monorail, slope, portal, piece };
// Modes of the station tool: build/remove a station or bus stop, EXPAND / REDUCE the station under the cursor.
enum class StationMode : std::uint8_t { station, bus_stop, expand, reduce };

struct TransportSettings {
    TrackMode rail = TrackMode::track;
    TrackMode road = TrackMode::track;
    std::int32_t slope_variant = 1;  // 1..4: rising in direction 1, 3, 5, 7
    bool slope_connect = false;      // remake extra P3: open a blocking end piece first (transport.md 3.8.3a)
    std::int32_t station_type = 0;   // T 0..7 (T & 3 orientation, T >= 4 elevated / underground)
    std::int32_t stop_type = 0;      // 0..7
    bool auto_orient = true;         // #65: turn the station / stop to the track under the pointer
    StationMode station = StationMode::station;
    std::int32_t piece = 0x40;  // raw piece of the piece mode
    editor::Strictness strictness = editor::Strictness::game_rules;
};

// A tool action at the cursor: the command, or why there is none.
struct ToolCommand {
    std::optional<editor::Command> command{};
    std::string label{};    // undo label ("rail", "remove road", ...)
    std::string refusal{};  // set when there is no command
};

struct TransportPreview {
    std::vector<render::Point> cells{};  // cells the command would change (refused station build: its footprint)
    bool ok = false;
    std::string message{};  // refusal or result text
    std::int32_t code = 0;  // the game tool's status code of a refusal (transport.md 3.8.4b), 0 = none
    bool station = false;   // a station / bus-stop command (build, remove or stage)
    std::optional<editor::Command> command{};  // what a click would send (the ghost preview draws it)
    editor::Result result{};                   // the dry run's result (plain refusals, #71 item 8)
};

class TransportTool {
public:
    [[nodiscard]] TransportSettings& settings() noexcept { return settings_; }
    [[nodiscard]] const TransportSettings& settings() const noexcept { return settings_; }

    // True when `tool` in its current mode drags a line from the press to the release (track, tunnel, bridge,
    // monorail); the other modes act on a click.
    [[nodiscard]] bool drags(Tool tool) const noexcept;
    // #65, R / mouse wheel: the next (dir > 0) or previous station / bus-stop type of the current mode (rotation 1..4,
    // then the large kind). False when the station tool is in another mode.
    bool rotate(int dir) noexcept;
    // #71 item 14, R / mouse wheel in the slope mode of the rail or road tool: the next (dir > 0) or previous rising
    // direction (variant 1..4). False in the other modes.
    bool rotate_slope(Tool tool, int dir) noexcept;
    // The refusal of `p` in words for the pointer (the game tool's status code, the tier rule, plain_refusal); in
    // `expert` mode the technical message follows.
    [[nodiscard]] static std::string reason(const TransportPreview& p, Lang lang, bool expert = false);
    // The command of `tool` from `start` to `end` (the same cell for a click) at `level`; `remove` = right button
    // (remove mode; EXPAND becomes REDUCE). Format-tier edits are refused while the strictness is "game rules".
    [[nodiscard]] ToolCommand command(const editor::Document& doc, Tool tool, render::Point start, render::Point end,
                                      std::int32_t level, bool remove) const;
    // Dry run of command() (cached while the document and the inputs stay the same).
    [[nodiscard]] const TransportPreview& preview(const editor::Document& doc, Tool tool, render::Point start,
                                                  render::Point end, std::int32_t level, bool remove) const;

    // The settings panel of `tool` (ImGui; call inside a window). Returns a command of the panel's buttons (rename a
    // station or stop, EXPAND / REDUCE the selected station, repair junction records) for the shell to execute.
    // `thumbs` (may be null) draws the pictures of the type lists (#67). Simple mode (`expert` false, #71): no
    // strictness choice (game rules), no portal, raw piece or junction repair, no raw numbers.
    std::optional<editor::Command> ui_panel(Tool tool, Lang lang, const editor::Document* doc,
                                            ThumbnailCache* thumbs = nullptr, bool expert = true);

private:
    TransportSettings settings_{};
    // Panel state: the selected AS / SB record and its name being edited.
    bool selected_bus_ = false;
    std::int32_t selected_ = -1;
    std::string name_edit_{};

    mutable std::string cache_hash_{};
    mutable std::string cache_key_{};
    mutable TransportPreview cache_{};
};

}  // namespace oa4::editor_ui
