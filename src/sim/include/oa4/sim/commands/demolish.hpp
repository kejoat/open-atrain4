#pragma once
// The remake's removal helpers (Modern only, transport.md 3.8.5h): which command takes away the object at a screen
// cell, chosen among the objects' own tools in remove mode so their rules, prices, bookings and messages apply
// unchanged. Used by the demolish tool ABREISSEN (issues #81, #119) for every kind of object and by the build tools'
// right-click removal of the player's own buildings (#117).

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "oa4/sim/commands/command.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::sim::city {
struct City;
}
namespace oa4::sim::transport {
struct Network;
}

namespace oa4::sim::cmd {

enum class DemolishKind : std::uint8_t {
    none,      // nothing a tool removes (ground, water) or nothing allowed in this scope
    building,  // building_demolish: the player's building, or a town building bought out
    station,   // station_tool remove of the train station the cell belongs to
    bus_stop,  // station_tool remove (bus) of the stop on the cell
    track,     // track_drag remove, one connection of the piece (a whole straight, one branch of a switch)
    slope,     // track_slope remove of the slope the cell belongs to
    goods,  // demolish_goods (#365): a material pile moves to the nearest free cell (`goods_target`); Ctrl deletes it
};

// Which objects a plan may pick.
enum class DemolishScope : std::uint8_t {
    everything,     // the demolish tool: every object (town buildings are bought out)
    own_buildings,  // the build tools' hover (#117): only the player's own buildings, stations and bus stops
};

struct DemolishPlan {
    DemolishKind kind = DemolishKind::none;
    std::optional<Command> command{};      // what a click issues; nullopt = refused (`result` carries the message)
    Result result{};                       // the validation of `command` (its amount is the price), or the refusal
    int level = -1;                        // the object's level
    std::vector<transport::Cell> cells{};  // the object's map cells at `level` (outline and ghost footprint)
    bool own = false;  // the player's own building, a station or a bus stop (what #117 offers for removal)
    // The build tool of the object's kind (event 0x100 + tool): an own building's tool, 3 for a station, 8 for a bus
    // stop; -1 for anything else. The build tools offer only objects of their own kind for removal (#226).
    int tool = -1;
    // kind == goods: the cell the pile moves to (nullopt: none free, `result` is Reason::no_goods_room and `command`
    // empty) and the command of the Ctrl click that deletes the pile instead.
    std::optional<transport::Cell> goods_target{};
    std::optional<Command> goods_delete{};
    [[nodiscard]] bool ok() const noexcept { return command.has_value() && result.ok(); }
};

// Validates a command (the game's WindowContext::check, or cmd::validate on a Target); never changes the game.
using CommandCheck = std::function<Result(const Command&)>;

// The topmost removable object at screen cell (x, ys) of the view level (map cell (x, ys + 2L) at level L): a building
// at or above the highest transport object takes precedence (city::demolish_target), else the station, bus stop, slope
// or track piece of the highest level <= min(view, 11) that holds one (with an above-ground view only levels from the
// cell's ground up). Candidates are validated through `check` in order; a track piece takes the first one-cell remove
// drag (the tools that remove its kind, directions 0..7) that changes the cell. When none passes, `command` is empty
// and `result` holds the first refusal ((0x14, 0x28) when no candidate gave one). A building the player does not own
// and the demolish tool cannot buy refuses with the remove click's message -9 (0x14, 0x2E).
[[nodiscard]] DemolishPlan plan_demolish(const transport::Network& net, const city::City* city, const GameState& state,
                                         int x, int ys, int view_level, DemolishScope scope, const CommandCheck& check);

// The player's tunnel, bridge or ramp the track tools of the same name remove with Ctrl in Modern (#328), whichever
// rail / road variant they have selected.
enum class RemovalObject : std::uint8_t { tunnel, bridge, ramp };

// The plan that removes the topmost track object at screen cell (x, ys) when it is of kind `object`: a tunnel piece
// (the tunnel tool of its family), a rail or road piece of an elevated line (the bridge tool of its family), a slope
// (track_slope). Anything else (and the building / station cases) gives an empty plan (no command).
[[nodiscard]] DemolishPlan plan_object_removal(const transport::Network& net, const GameState& state, int x, int ys,
                                               int view_level, RemovalObject object, const CommandCheck& check);

}  // namespace oa4::sim::cmd
