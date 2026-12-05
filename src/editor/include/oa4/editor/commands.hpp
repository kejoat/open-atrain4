#pragma once
// Editor commands (docs/design/map-editor.md 6): plain value types with parameters only; they never carry undo data
// (the Document records byte-diff mementos). Two families:
//   - SimCommand wraps a player command of oa4::sim::cmd, executed with the `free` flag (no affordability test, no
//     booking): the editor changes the map with the game's own rules.
//   - Editor-only edits for what the game has no tool for (raw heights, catalogue-setter sprite edits, MA bytes, the
//     map name). They go through the shared setters of sim where one exists (1f6e:00aa, 1f6e:037e).
//
// Every command has a stable name and named fields, so the journal can store and replay it (journal.hpp).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "oa4/editor/catalogue_commands.hpp"
#include "oa4/editor/super_project_commands.hpp"
#include "oa4/editor/terrain.hpp"
#include "oa4/editor/tower_commands.hpp"
#include "oa4/editor/transport_commands.hpp"
#include "oa4/editor/vehicle_commands.hpp"
#include "oa4/save/json.hpp"
#include "oa4/sim/commands/command.hpp"

namespace oa4::editor {

// A player command of the simulation, executed in free mode.
struct SimCommand {
    sim::cmd::Command command{};
};

// MH corner point (x, y): height bits 0..5 (quarter levels 0..63); bits 6..7 are kept (maps.md "Heights"). A raw
// edit: the corner spread and propagation rules are the terrain tools' job (M9.4).
struct SetHeight {
    static constexpr std::string_view kName = "set_height";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t height = 12;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("height", s.height);
    }
};

// One level of a cell's DB stack through the cell-type setter 1f6e:00aa (catalogue reuse, DC kept).
struct SetCellSprite {
    static constexpr std::string_view kName = "set_cell_sprite";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t level = 3;   // 0..15
    std::int32_t sprite = 0;  // 0..255, 0xFF = nothing
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("level", s.level);
        f("sprite", s.sprite);
    }
};

// One level of a cell's DR stack through the track setter 1f6e:037e (transport.md 3.6a).
struct SetTrackSprite {
    static constexpr std::string_view kName = "set_track_sprite";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t level = 3;   // 0..11
    std::int32_t sprite = 0;  // 0..255, 0xFF = nothing
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("level", s.level);
        f("sprite", s.sprite);
    }
};

// The MA byte of a cell (maps.md "Office towers", saves.md 9). Towers have their own commands (SetTower).
struct SetBuildingState {
    static constexpr std::string_view kName = "set_building_state";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t value = 0;  // 0..255
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("value", s.value);
    }
};

// AV 0x0020: map name, at most 16 characters of printable ASCII (the game charset beyond ASCII is open).
struct SetMapName {
    static constexpr std::string_view kName = "set_map_name";
    std::string name{};
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("name", s.name);
    }
};

// AV 0x0000: the scenario number = target slot nn of MAPnn (1..10), the scenario profile (save::scenario_profile lists
// its effects: outside holder, A-IV shares, volume divisor, news).
struct SetScenarioProfile {
    static constexpr std::string_view kName = "set_scenario_profile";
    std::int32_t slot = 1;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
    }
};

// Start camera of map window 0 or 1 (AV 0x003E.., 0x0054.., 0x005C..; the original keeps them at a new game): top-left
// cell, zoom (1 normal, 2 wide) and the deepest visible level.
struct SetStartCamera {
    static constexpr std::string_view kName = "set_start_camera";
    std::int32_t window = 0;  // 0..1
    std::int32_t x = 0;       // 0..127
    std::int32_t y = 0;       // 0..127
    std::int32_t zoom = 1;    // 1..2
    std::int32_t level = 15;  // 0..15
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("window", s.window);
        f("x", s.x);
        f("y", s.y);
        f("zoom", s.zoom);
        f("level", s.level);
    }
};

// Loan slot 0..4 as the player starts with it. The file stores the amount x 4 (the new game divides by 4), the sum
// of the slots is kept in AV 0x182C. amount 0 empties the slot (rate and due date are cleared).
struct SetLoan {
    static constexpr std::string_view kName = "set_loan";
    std::int32_t slot = 0;
    std::int32_t amount = 0;  // units of 10 DM at the start, 0..500,000,000
    std::int32_t rate = 0;    // AV 0x12AA + 2 slot, 0..1000 (as the bank writes it)
    std::int32_t year = 1;    // due date, years 1..999
    std::int32_t month = 4;
    std::int32_t day = 1;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
        f("amount", s.amount);
        f("rate", s.rate);
        f("year", s.year);
        f("month", s.month);
        f("day", s.day);
    }
};

// Stammkapital (AV 0x183C) as the player starts with it; stored x 4.
struct SetStammkapital {
    static constexpr std::string_view kName = "set_stammkapital";
    std::int32_t amount = 0;  // units of 10 DM, 0..500,000,000
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("amount", s.amount);
    }
};

// Economy index (AV 0x12A6), 5..220; the bank rate follows it.
struct SetEconomyIndex {
    static constexpr std::string_view kName = "set_economy_index";
    std::int32_t value = 100;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("value", s.value);
    }
};

// catalogue and painting (catalogue_commands.hpp, M9.5); TerrainEdit (terrain.hpp): the terrain tools with the corner
// rules of design 4.1 (M9.4); portals, raw track pieces, junction records and stop names (transport_commands.hpp,
// M9.7); office towers (tower_commands.hpp, M9.6); vehicle names and junction choices (vehicle_commands.hpp, M9.8);
// Super Projects (super_project_commands.hpp, SP.2).
using Command = std::variant<SimCommand, SetHeight, SetCellSprite, SetTrackSprite, SetBuildingState, SetMapName,
                             SetScenarioProfile, SetStartCamera, SetLoan, SetStammkapital, SetEconomyIndex,
                             SetCellStack, SetCropStage, SetMaterialPile, PlaceFactory, AddSubsidiary, RemoveSubsidiary,
                             TerrainEdit, SetPortal, SetTrackPiece, SetStopName, RepairJunctions, SetTower, RemoveTower,
                             SetVehicleName, SetJunctionChoice, SetSuperProject, ClearSuperProject>;

[[nodiscard]] std::string_view name(const Command& c) noexcept;
// "set_height x=3 y=4 height=16" for logs, the History panel and crash reports.
[[nodiscard]] std::string to_string(const Command& c);

// JSON object {"cmd": name, field: value, ...}; sim commands use their own names and fields (command.hpp).
[[nodiscard]] save::Json to_json(const Command& c);
// nullopt with `error` naming the problem (unknown name, missing or ill-typed field, value outside i32).
[[nodiscard]] std::optional<Command> from_json(const save::Json& json, std::string& error);

// Player commands the editor refuses: they change pace, money or the market, not the map (bank, shares, speed,
// pause, fast forward, view level).
[[nodiscard]] bool allowed_in_editor(const sim::cmd::Command& c) noexcept;

}  // namespace oa4::editor
