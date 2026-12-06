#pragma once
// Tracks, roads and stations in the map editor (roadmap M9.7, docs/design/map-editor.md 4.5-4.7, E3): the inputs of
// the game's construction tools computed from map cells, the two strictness tiers, and the editor-only rules (map-edge
// cells, junction pieces). No ImGui: the editor shell (editor_ui) turns mouse input into these commands, tests use
// them directly.
//
// The game's tools read a screen cell (x, ys) and the window's level V; the map cell at level L is (x, ys + 2L)
// (transport.md 3.8.2). The editor works on a map cell and a level: it passes V = L and ys = y - 2L, so level L of the
// search is exactly the picked cell, and lower levels see the cells the game shows below it.
//
//   const auto drag = editor::track_drag_command(doc.network().tables, TrackTool::rail, false, {40, 40}, {44, 44}, 3);
//   doc.execute(SimCommand{drag});  // the same command the game's rail tool sends, in free mode

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/editor/commands.hpp"
#include "oa4/sim/transport/construction.hpp"

namespace oa4::editor {

class Document;

// E3: the game's build rules (default), or format validity only. Format-only adds the edits the shipped maps contain
// but a player cannot make (portals, raw track pieces); the game's tools behave the same in both tiers, and format
// errors are impossible in both.
enum class Strictness : std::uint8_t { game_rules, format_only };
[[nodiscard]] std::string_view strictness_name(Strictness s) noexcept;
// True for the commands only the format tier offers: SetPortal (build), SetTrackPiece, SetTrackSprite.
[[nodiscard]] bool needs_format_tier(const Command& c) noexcept;
// A large station (type 4..7, the manual's city station): the game's station window offers EXPAND / REDUCE only for
// these (window 86); a small one (type 0..3, window 85, the country station) keeps its size (ui.md 16.6).
[[nodiscard]] bool large_station(const sim::transport::Network& net, std::size_t st) noexcept;
// Why the tier refuses `c` on `net` (empty when allowed): the format-tier edits in "game rules", and EXPAND / REDUCE
// of a small station - never in "game rules"; in "format only" REDUCE is allowed (it repairs an expanded small
// station), EXPAND is not, since no shipped map has an expanded small station.
[[nodiscard]] std::string tier_refusal(const sim::transport::Network& net, const Command& c, Strictness s);

// A cell of the map-edge band, the two outermost columns and rows (x or y 0, 1, 126, 127): where the shipped maps have
// their portals (transport.md 4.5) and the only place the editor puts one.
[[nodiscard]] bool is_map_edge_cell(std::int32_t x, std::int32_t y) noexcept;

// The junction table a track piece needs (transport.md 3.8.2a): AP for the rail switches 0x50..0x5F, PB for the road
// junction 0x8E.
enum class JunctionTable : std::uint8_t { none, ap, pb };
[[nodiscard]] JunctionTable junction_table(std::uint8_t sprite) noexcept;

// The track tools' axis-only rule (3.8.2): road, road bridge and tunnels drag only in directions 1, 3, 5, 7.
[[nodiscard]] bool axis_only(sim::transport::TrackTool tool) noexcept;

// The straight line of a drag: the direction d (allowed ones only) and the number of steps k whose cell start + k d
// (neighbours of transport.md 3.2) comes closest to `target` on the screen; start = target gives d = -1, k = 0.
struct DragLine {
    std::int32_t dir = -1;
    std::int32_t steps = 0;
    MapCell end{};
};
[[nodiscard]] DragLine drag_line(const sim::transport::Tables& tables, MapCell start, MapCell target, bool axis_only);

// The game tools' commands for map cell inputs at level `level` (see the header comment).
[[nodiscard]] sim::cmd::TrackDrag track_drag_command(const sim::transport::Tables& tables,
                                                     sim::transport::TrackTool tool, bool remove, MapCell start,
                                                     MapCell target, std::int32_t level);
// Slope variant 1..4 rises in direction 1, 3, 5, 7 (3.8.3); `cell` is the tool's cursor cell. `connect`: the remake
// extra auto-connect (3.8.3a), the end drags and the slope are one command and so one undo step.
[[nodiscard]] sim::cmd::TrackSlope slope_command(bool road, std::int32_t variant, bool remove, MapCell cell,
                                                 std::int32_t level, bool connect = false);
// Station (type 0..7) or bus stop: `cell` is the cursor cell (a station's building row starts there, 3.8.4b).
[[nodiscard]] sim::cmd::StationTool station_command(bool bus, std::int32_t type, bool remove, MapCell cell,
                                                    std::int32_t level);
// #65: the station tool with the type picked for the pointer. Build: the given type with the pointer as the cursor
// cell (the game's input) when the document accepts it; else, with the pointer on the straight rails (bus stop: the
// road), the orientation of the same kind whose track row runs through the pointer, the given rotation first, the
// building on either side (dry runs). Remove: the station or stop under the pointer with its own type. nullopt when
// nothing fits; the caller then sends the plain command for its refusal.
[[nodiscard]] std::optional<sim::cmd::StationTool> auto_station_command(const Document& doc, bool bus,
                                                                        std::int32_t type, MapCell pointer,
                                                                        std::int32_t level, bool remove);
// The cells a station / bus-stop build covers: the building row and the track row (stage 1), or the stop cell.
[[nodiscard]] std::vector<MapCell> station_footprint(const sim::transport::Tables& tables,
                                                     const sim::cmd::StationTool& c);

// The station whose rows hold `cell` at `level` (platform lookup 1f6e:1a4e over the records in use).
[[nodiscard]] std::optional<std::int32_t> station_at(const sim::transport::Network& net, MapCell cell,
                                                     std::int32_t level);
// The bus stop record at `cell` and `level`.
[[nodiscard]] std::optional<std::int32_t> bus_stop_at(const sim::transport::Network& net, MapCell cell,
                                                      std::int32_t level);
// The cursor cell the station tool needs to reach station `st` again (anchor - 2a, a = the row direction of the
// station's orientation, 3.8.4a).
[[nodiscard]] MapCell station_cursor(const sim::transport::Network& net, std::size_t st);
// EXPAND / REDUCE of the station at `cell` (nullopt when there is none).
[[nodiscard]] std::optional<sim::cmd::StationStage> stage_command(const sim::transport::Network& net, MapCell cell,
                                                                  std::int32_t level, bool expand);

// Demolish (remake convenience): the game tool commands that could remove what stands at `cell` and `level`, in the
// order they are tried: the station or bus stop there, the track piece (a portal in the format tier; slopes; the
// tools of the piece's kind as one-cell remove drags in each direction, which take one connection of the cell and
// leave the neighbours alone; tunnels as a whole along their axis), then a building.
[[nodiscard]] std::vector<Command> demolish_candidates(const Document& doc, MapCell cell, std::int32_t level,
                                                       Strictness strictness);
// The first candidate the document accepts (dry run), or nullopt when nothing can be removed there.
[[nodiscard]] std::optional<Command> demolish_command(const Document& doc, MapCell cell, std::int32_t level,
                                                      Strictness strictness);

// Cells whose map layers differ between `a` and `b` (MB, MR, MH, MA, the DB stack or the DR stack of the cell).
[[nodiscard]] std::vector<MapCell> changed_cells(const sim::transport::MapLayers& a,
                                                 const sim::transport::MapLayers& b);

}  // namespace oa4::editor
