// The remake's removal helpers (demolish.hpp; transport.md 3.8.5h, issues #81, #117, #119).
#include "oa4/sim/commands/demolish.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/goods.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim::cmd {
namespace {

namespace tr = sim::transport;
using TT = tr::TrackTool;

// Row direction a of a station orientation (DS:0x47C6, transport.md 3.8.4a): the station tool's cursor is two steps
// back along it from the record's anchor.
constexpr std::array<int, 4> kRowDirection{3, 5, 5, 3};
// How far around the clicked cell the station's cells are looked up (a station is at most 5 x 5 cells).
constexpr int kStationReach = 6;
// The build tools of stations and bus stops (events 0x103 / 0x108).
constexpr int kStationTool = 3;
constexpr int kBusStopTool = 8;

Result refusal(std::int32_t a, std::int32_t b) {
    Result r;
    r.reason = Reason::start_refused;
    r.message_a = a;
    r.message_b = b;
    return r;
}

bool axis_only(TT tool) noexcept {
    return tool == TT::road || tool == TT::bridge_road || tool == TT::tunnel_rail || tool == TT::tunnel_road;
}

// The track tools that remove a piece of this kind (transport.md 3.1, 3.8.1); all of them for a kind the tables do not
// know. The same order as the map editor's demolish.
std::vector<TT> tools_for(int kind, std::uint8_t piece) {
    if (kind == 1 || kind == 9) {
        return {TT::rail, TT::bridge_rail};
    }
    if (kind == 12 || kind == 13) {
        return {TT::rail, TT::road};
    }
    if (kind == 6 || (kind == 7 && piece != 0x79 && piece != 0x7B)) {
        return {TT::road, TT::bridge_road};
    }
    if (kind == 2 || kind == 3) {
        return {TT::monorail};
    }
    if (kind == 5) {
        return {TT::tunnel_rail};
    }
    if (kind == 7) {
        return {TT::tunnel_road};
    }
    return {TT::rail, TT::road, TT::monorail, TT::bridge_rail, TT::bridge_road, TT::tunnel_rail, TT::tunnel_road};
}

std::optional<std::size_t> bus_stop_at(const tr::Network& net, int x, int y, int level) {
    for (std::size_t i = 0; i < net.bus_stops.count() && net.bus_stops.active(i); ++i) {
        if (net.bus_stops.x(i) == x && net.bus_stops.y(i) == y && net.bus_stops.level(i) == level) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> station_at(const tr::Network& net, int x, int y, int level) {
    const tr::PlatformCell p = tr::platform_lookup(net, x, y, level);
    if (p.station < 0 || !net.stations.active(static_cast<std::size_t>(p.station))) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(p.station);
}

// The transport object found on one level of the cell.
struct Found {
    DemolishKind kind = DemolishKind::none;
    int level = -1;
    tr::Cell cell{};
    std::size_t record = 0;
};

Found find_transport(const tr::Network& net, int x, int ys, int view_level) {
    for (int l = std::min(view_level, tr::kDrLevels - 1); l >= 0; --l) {
        const tr::Cell c{.x = x, .y = ys + 2 * l};
        if (!tr::MapLayers::inside(c.x, c.y)) {
            continue;
        }
        // An above-ground view does not reach into the terrain: tunnels are removed from the underground view.
        if (view_level >= tr::kDrLevels && l < net.map.ground_level(c.x, c.y)) {
            break;
        }
        if (const auto st = station_at(net, c.x, c.y, l)) {
            return {.kind = DemolishKind::station, .level = l, .cell = c, .record = *st};
        }
        if (const auto stop = bus_stop_at(net, c.x, c.y, l)) {
            return {.kind = DemolishKind::bus_stop, .level = l, .cell = c, .record = *stop};
        }
        const std::uint8_t piece = net.map.track_sprite(c.x, c.y, l);
        if (city::is_goods_pile(piece)) {
            return {.kind = DemolishKind::goods, .level = l, .cell = c};
        }
        if (piece != tr::kNoSprite) {
            const int kind = net.tables.track_kind(piece);
            return {.kind = kind == 4 || kind == 8 ? DemolishKind::slope : DemolishKind::track, .level = l, .cell = c};
        }
    }
    return {};
}

// Every map cell of station `st` on its level around `at` (the outline of the removal).
std::vector<tr::Cell> station_cells(const tr::Network& net, std::size_t st, tr::Cell at, int level) {
    std::vector<tr::Cell> out;
    for (int y = at.y - 2 * kStationReach; y <= at.y + 2 * kStationReach; ++y) {
        for (int x = at.x - kStationReach; x <= at.x + kStationReach; ++x) {
            if (tr::MapLayers::inside(x, y) && station_at(net, x, y, level) == st) {
                out.push_back({.x = x, .y = y});
            }
        }
    }
    return out;
}

// Whether the remove drag changes the piece of the found cell: run free on copies (no cash test, nothing booked).
bool drag_changes(const tr::Network& net, const GameState& state, const TrackDrag& c, const Found& f) {
    tr::Network copy = net;
    GameState scratch = state;
    const tr::DragResult r = tr::track_drag(copy, scratch,
                                            {.tool = static_cast<TT>(c.tool),
                                             .remove = true,
                                             .x = c.x,
                                             .ys = c.ys,
                                             .view_level = c.view_level,
                                             .tunnel_level = c.tunnel_level,
                                             .dir = c.dir,
                                             .steps = c.steps},
                                            true, true);
    return r.ok() &&
           copy.map.track_sprite(f.cell.x, f.cell.y, f.level) != net.map.track_sprite(f.cell.x, f.cell.y, f.level);
}

// `only_tools`: the track tools the removal may use (the object-specific plans of the track tools); null = by kind.
void plan_transport(const tr::Network& net, const GameState& state, const Found& f, const CommandCheck& check,
                    DemolishPlan& out, const std::vector<TT>* only_tools = nullptr) {
    out.kind = f.kind;
    out.level = f.level;
    out.cells = {f.cell};
    const int ys = f.cell.y - 2 * f.level;
    std::vector<Command> candidates;
    switch (f.kind) {
        case DemolishKind::station: {
            out.own = true;
            const auto type = static_cast<std::int32_t>(net.stations.size_class(f.record));
            const int back = (kRowDirection[static_cast<std::size_t>(type & 3)] + 4) & 7;
            tr::Cell cursor{.x = net.stations.x(f.record), .y = net.stations.y(f.record)};
            for (int i = 0; i < 2; ++i) {
                cursor = tr::neighbour(net.tables, cursor.x, cursor.y, back);
            }
            candidates.emplace_back(StationTool{.bus = 0,
                                                .type = type,
                                                .remove = 1,
                                                .x = cursor.x,
                                                .ys = cursor.y - 2 * f.level,
                                                .view_level = f.level});
            out.cells = station_cells(net, f.record, f.cell, f.level);
            break;
        }
        case DemolishKind::bus_stop:
            out.own = true;
            candidates.emplace_back(StationTool{.bus = 1,
                                                .type = static_cast<std::int32_t>(net.bus_stops.size_class(f.record)),
                                                .remove = 1,
                                                .x = f.cell.x,
                                                .ys = ys,
                                                .view_level = f.level});
            break;
        case DemolishKind::slope: {
            const std::uint8_t piece = net.map.track_sprite(f.cell.x, f.cell.y, f.level);
            const int road = net.tables.track_kind(piece) == 8 ? 1 : 0;
            candidates.emplace_back(
                TrackSlope{.road = road, .variant = 1, .remove = 1, .x = f.cell.x, .ys = ys, .view_level = f.level});
            break;
        }
        case DemolishKind::track: {
            const std::uint8_t piece = net.map.track_sprite(f.cell.x, f.cell.y, f.level);
            for (const TT tool : only_tools != nullptr ? *only_tools : tools_for(net.tables.track_kind(piece), piece)) {
                const bool tunnel = tool == TT::tunnel_rail || tool == TT::tunnel_road;
                // A one-cell drag (steps 0) in direction d takes away the cell's connection d (the start rule of
                // 3.8.2: a = d, b = none): a straight piece goes without touching its neighbours, a switch loses one
                // branch; a tunnel goes as a whole along its axis.
                const int step = axis_only(tool) ? 2 : 1;
                for (int d = axis_only(tool) ? 1 : 0; d < (tunnel ? 4 : 8); d += step) {
                    candidates.emplace_back(TrackDrag{.tool = static_cast<std::int32_t>(tool),
                                                      .remove = 1,
                                                      .x = f.cell.x,
                                                      .ys = ys,
                                                      .view_level = f.level,
                                                      .tunnel_level = f.level,
                                                      .dir = d,
                                                      .steps = 0});
                }
            }
            break;
        }
        default:
            break;
    }
    if (f.kind != DemolishKind::track) {
        // The object is known: its own tool's remove click, with that tool's refusals (station, stop, slope).
        out.command = candidates.front();
        out.result = check(*out.command);
        OA4_LOG_DEBUG("cmd", "demolish plan at ({}, {}) L{}: {} -> {} amount {}", f.cell.x, f.cell.y, f.level,
                      to_string(*out.command), reason_name(out.result.reason), out.result.amount);
        return;
    }
    for (const Command& c : candidates) {
        // A drag that passes may still leave the piece as it was (a direction the piece has no branch in, a piece of
        // another family, a vehicle on the cell): only one that changes the cell is offered.
        if (!drag_changes(net, state, std::get<TrackDrag>(c), f)) {
            continue;
        }
        out.command = c;
        out.result = check(c);
        OA4_LOG_DEBUG("cmd", "demolish plan at ({}, {}) L{}: {} -> {} amount {}", f.cell.x, f.cell.y, f.level,
                      to_string(c), reason_name(out.result.reason), out.result.amount);
        return;
    }
    const Result first = candidates.empty() ? Result{} : check(candidates.front());
    out.result = first.ok() ? refusal(0x14, 0x28) : first;
    OA4_LOG_DEBUG("cmd", "demolish plan at ({}, {}) L{}: {} candidates, none removes anything (message {:#x}, {:#x})",
                  f.cell.x, f.cell.y, f.level, candidates.size(), out.result.message_a, out.result.message_b);
}

// A material pile (#365): the click moves it to the nearest free cell, Ctrl + click (goods_delete) removes it. Free.
void plan_goods(const tr::Network& net, const city::City* city, const Found& f, int x, int ys, int view_level,
                const CommandCheck& check, DemolishPlan& out) {
    out.kind = DemolishKind::goods;
    out.level = f.level;
    out.cells = {f.cell};
    out.goods_delete = DemolishGoods{.x = x, .ys = ys, .view_level = view_level, .remove = 1};
    const std::optional<city::GoodsPile> pile = city::find_goods(net, x, ys, view_level);
    out.goods_target = pile ? city::goods_target(net, city, *pile) : std::nullopt;
    if (!out.goods_target) {
        out.result.reason = Reason::no_goods_room;
        return;
    }
    out.command = DemolishGoods{.x = x, .ys = ys, .view_level = view_level, .remove = 0};
    out.result = check(*out.command);
}

// Lowest level of an elevated line the bridge tools work on (transport.md 3.8.2).
constexpr int kBridgeLevel = 4;

}  // namespace

DemolishPlan plan_object_removal(const transport::Network& net, const GameState& state, int x, int ys, int view_level,
                                 RemovalObject object, const CommandCheck& check) {
    DemolishPlan out;
    const Found f = find_transport(net, x, ys, view_level);
    if (f.kind != DemolishKind::track && f.kind != DemolishKind::slope) {
        return out;
    }
    const std::uint8_t piece = net.map.track_sprite(f.cell.x, f.cell.y, f.level);
    const int kind = net.tables.track_kind(piece);
    std::vector<TT> tools;
    switch (object) {
        case RemovalObject::ramp:
            if (f.kind != DemolishKind::slope) {
                return out;
            }
            plan_transport(net, state, f, check, out);
            return out;
        case RemovalObject::tunnel:
            if (kind == 5) {
                tools = {TT::tunnel_rail};
            } else if (kind == 7 && (piece == 0x79 || piece == 0x7B)) {
                tools = {TT::tunnel_road};
            }
            break;
        case RemovalObject::bridge:
            if (f.level >= kBridgeLevel) {
                if (kind == 1 || kind == 9) {
                    tools = {TT::bridge_rail};
                } else if (kind == 6 || (kind == 7 && piece != 0x79 && piece != 0x7B)) {
                    tools = {TT::bridge_road};
                }
            }
            break;
    }
    if (f.kind != DemolishKind::track || tools.empty()) {
        return out;
    }
    plan_transport(net, state, f, check, out, &tools);
    return out;
}

DemolishPlan plan_demolish(const transport::Network& net, const city::City* city, const GameState& state, int x, int ys,
                           int view_level, DemolishScope scope, const CommandCheck& check) {
    DemolishPlan out;
    const BuildingDemolish building_cmd{.x = x, .ys = ys, .view_level = view_level};
    // A reserved site (remake extra, transport.md 3.8.5i) is removed first, for nothing.
    if (city != nullptr) {
        if (const int r = city::find_reservation(*city, x, ys); r >= 0) {
            const city::Reservation& res = city->state.reservations[static_cast<std::size_t>(r)];
            out.kind = DemolishKind::building;
            out.level = res.level;
            out.cells = res.cells;
            out.own = true;
            out.command = building_cmd;
            out.result = check(building_cmd);
            return out;
        }
    }
    std::optional<city::DemolishResult> building;
    if (city != nullptr && city->net != nullptr) {
        building = city::demolish_target(*city, state, x, ys, view_level);
    }
    // A building the tool acts on (own, town) or refuses as not the player's (-9).
    const Found transport = find_transport(net, x, ys, view_level);
    // A building the player may act on, or (not over a pile) one refused as not the player's. A pile's cell holds land
    // or a yard that the building search takes for a foreign building (#389): the pile is what the click is for.
    const bool building_found =
        building && (building->target != city::DemolishTarget::none ||
                     (building->code == city::kRemoveNotOwned && transport.kind != DemolishKind::goods));
    if (building_found && building->level >= transport.level) {
        out.kind = DemolishKind::building;
        out.level = building->level;
        out.cells = building->cells;
        out.own = building->target == city::DemolishTarget::own;
        out.tool = out.own ? building->request.tool : -1;
        if (scope == DemolishScope::own_buildings && !out.own) {
            return DemolishPlan{};
        }
        out.result = check(building_cmd);
        if (building->target != city::DemolishTarget::none) {
            out.command = building_cmd;
        }
        return out;
    }
    if (transport.kind == DemolishKind::goods) {
        if (scope == DemolishScope::own_buildings) {
            return DemolishPlan{};
        }
        plan_goods(net, city, transport, x, ys, view_level, check, out);
        return out;
    }
    if (transport.kind != DemolishKind::none) {
        const bool own_kind = transport.kind == DemolishKind::station || transport.kind == DemolishKind::bus_stop;
        if (scope == DemolishScope::own_buildings && !own_kind) {
            return DemolishPlan{};
        }
        plan_transport(net, state, transport, check, out);
        if (own_kind) {
            out.tool = transport.kind == DemolishKind::station ? kStationTool : kBusStopTool;
        }
        return out;
    }
    if (scope == DemolishScope::own_buildings) {
        return out;
    }
    // Nothing to remove: building_demolish's own refusal (ground, water: (0x14, 0x28)).
    out.result = check(building_cmd);
    if (out.result.ok()) {
        out.result = refusal(0x14, 0x28);  // cannot happen: demolish_target found nothing
    }
    return out;
}

}  // namespace oa4::sim::cmd
