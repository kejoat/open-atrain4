#pragma once
// Stage 6 of the generator (design 4): the transport network, only with the check box "transport network". The towns
// are connected by road as a spanning tree (nearest unconnected town first, joining the roads built so far), then one
// starting rail line runs between the best town and its nearest neighbour. Every piece comes from the game's own tools
// (`track_drag_command`, `auto_station_command`, the sim commands in free mode), so the pieces, junction records and
// catalogue rows are exactly what a player's clicks produce; a link a tool refuses is dropped, never forced. First
// stations: a rail station at both ends of the line and a bus stop in every connected town.
//
// Lines run on flat cells of the town's ground level; forest on the route is cleared with the ground tool first.
// Water (road or rail, ground level 3) is crossed by a bridge made of the game's own tools: a ramp (slope tool) on flat
// land, an elevated line over the shore slopes, the bridge drag over the water, and a ramp down on the far side.
// Gentle slopes (lowest corner at the normal level or one below) are levelled with the terrain tool when no flat way
// exists (#451).
// Hills above level 3 are not crossed. The generator never touches the editor's strictness
// tier: everything is
// "game rules". Needs the game's transport tables (the EXE); with synthetic or empty tables it builds what they allow.

#include <cstdint>
#include <utility>
#include <vector>

#include "oa4/editor/document.hpp"
#include "oa4/mapgen/params.hpp"
#include "oa4/mapgen/towns.hpp"

namespace oa4::mapgen {

struct NetworkLink {
    unsigned from = 0;  // town index (placement order of TownReport::towns)
    unsigned to = 0;
    bool rail = false;
    unsigned cells = 0;                       // cells of the built path (both ends included)
    std::vector<std::pair<int, int>> path{};  // the cells (x, y) from the start to the goal, for tests (#459)
};

struct NetworkReport {
    std::vector<NetworkLink> links{};  // built links in build order
    unsigned links_dropped = 0;        // links no attempt could build (refused by a tool, no path)
    unsigned road_cells = 0;
    unsigned street_cells = 0;  // road cells of the city street grids (#449), also counted in road_cells
    unsigned rail_cells = 0;
    unsigned stations = 0;
    unsigned bus_stops = 0;
    unsigned stations_missing = 0;  // stations and bus stops no site was found for (#456); the design wants 0
    unsigned towns_connected = 0;   // towns on a road tree of at least two towns
    unsigned db_used = 0;
    unsigned dr_used = 0;
};

// Catalogue rows the stage may bring the maps to (511 DB rows, 1023 DR rows exist).
inline constexpr unsigned kNetworkDbBudget = 500;
inline constexpr unsigned kNetworkDrBudget = 1000;

// Pure function of (params, seed, the map in `doc`, `towns`); changes `doc` only through the game's commands, one
// transaction per link (a refused link is rolled back). Never throws for a refused link; MapgenError only for a
// state that cannot be recovered.
NetworkReport apply_network(editor::Document& doc, const Params& params, std::uint64_t seed,
                            const std::vector<TownSite>& towns);

}  // namespace oa4::mapgen
