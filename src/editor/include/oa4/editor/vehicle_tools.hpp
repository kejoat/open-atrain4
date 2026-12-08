#pragma once
// Vehicles and schedules in the map editor (roadmap M9.8, docs/design/map-editor.md 4.8): the inputs of the game's
// vehicle and schedule commands computed from map cells and slots, and the readers the editor's panels show (schedule
// nibbles, junction choices). No ImGui: the shell (editor_ui) turns clicks and buttons into these commands, tests use
// them directly. Every change still goes through Document::execute, in free mode for the sim commands.
//
//   doc.execute(SimCommand{sim::cmd::VehicleBuy{.slot = 0, .model = 18, .cars = 3}});  // free: nothing booked
//   const auto level = editor::vehicle_level(doc.map(), cell, std::nullopt);
//   doc.execute(SimCommand{editor::place_command(0, cell, level)});                 // the game's placement (6.2)

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "oa4/editor/transport_commands.hpp"
#include "oa4/sim/commands/command.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::editor {

// Model ranges of the purchase dialogs (transport.md 2.1, 6.1): trains, monorails and freight trains 1..42 in slots
// 0..29 with 2..5 cars; buses 43..52 in slots 30..49 and 52..61 (one car).
inline constexpr std::int32_t kFirstTrainModel = 1;
inline constexpr std::int32_t kLastTrainModel = 42;
inline constexpr std::int32_t kFirstBusModel = 43;
inline constexpr std::int32_t kLastBusModel = 52;
inline constexpr std::int32_t kMinTrainCars = 2;
inline constexpr std::int32_t kMaxTrainCars = 5;
// First slot the editor does not edit. It edits trains 0..29, buses 30..49 and the buses 21..30 of tweak.more_buses
// in slots 52..61 (#377, #382). The Super Project trains in 50 / 51 are created by the project code (E10: a later
// package, super-project.md) and stay read-only.
inline constexpr std::int32_t kEditableSlots = 50;

[[nodiscard]] bool editable_slot(std::int32_t slot) noexcept;
[[nodiscard]] bool bus_slot(std::int32_t slot) noexcept;
// The model range that fits `slot` (trains 1..42, buses 43..52); {0, 0} for slots that are not editable.
[[nodiscard]] std::array<std::int32_t, 2> model_range(std::int32_t slot) noexcept;

// The level of a vehicle click at `cell`: the working level when one is set (clamped to the track levels 0..11), else
// the highest track level with a piece at the cell, else the cell's ground level (ui.md 16.4: the placement tool's
// click level).
[[nodiscard]] std::int32_t vehicle_level(const sim::transport::MapLayers& map, MapCell cell,
                                         std::optional<std::int32_t> working);
// The vehicle (slot 0..51) with a car on `cell` at `level`.
[[nodiscard]] std::optional<std::int32_t> vehicle_at(const sim::transport::Network& net, MapCell cell,
                                                     std::int32_t level);

// The game's commands for a click at map cell `cell`, level `level` (tools 1 / 6 of transport.md 6.2).
[[nodiscard]] sim::cmd::VehiclePlace place_command(std::int32_t slot, MapCell cell, std::int32_t level);
// Removal of the vehicle there with the tool of its class and that vehicle selected; nullopt when there is none or
// it is a Super Project train.
[[nodiscard]] std::optional<sim::cmd::VehicleRemove> remove_command(const sim::transport::Network& net, MapCell cell,
                                                                    std::int32_t level);
// Reversal of the vehicle there (the game reverses marked vehicles when tool 1 / 6 closes; the editor at once).
[[nodiscard]] std::optional<sim::cmd::VehicleReverse> reverse_command(const sim::transport::Network& net, MapCell cell,
                                                                      std::int32_t level);

// The schedule of `slot` at station / stop record `stop` (AS for trains, SB for buses; transport.md 4.8): departure
// nibble (0..11 hour, 14 one-hour stop, 15 pass; 12 / 13 have no UI path), PM and TURN bits.
struct ScheduleEntry {
    std::int32_t departure = 14;
    bool pm = false;
    bool turn = false;
    bool operator==(const ScheduleEntry&) const = default;
};
[[nodiscard]] ScheduleEntry schedule_entry(const sim::transport::Network& net, std::int32_t slot, std::size_t stop);

// The junction choices of `slot` (AP for trains, PB for buses), one row per record of the table in order. Trains use
// values[0] (0 / 1); buses the four 2-bit fields of their PB byte.
struct JunctionChoiceRow {
    std::size_t record = 0;
    MapCell cell{};
    std::int32_t level = 0;
    std::uint8_t piece = 0xFF;  // the track piece at the key (a junction piece unless the record is stale)
    std::array<std::int32_t, 4> values{};
    bool operator==(const JunctionChoiceRow&) const = default;
};
[[nodiscard]] std::vector<JunctionChoiceRow> junction_choices(const sim::transport::Network& net, std::int32_t slot);

}  // namespace oa4::editor
