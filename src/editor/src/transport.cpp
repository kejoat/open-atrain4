// Tracks, roads and stations in the map editor (roadmap M9.7): the editor-only commands (portals, raw pieces,
// junction records, stop names), the game tools' inputs from map cells and the demolish candidates.
#include <algorithm>
#include <array>
#include <format>
#include <limits>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/portal.hpp"
#include "transport_detail.hpp"

namespace oa4::editor {
namespace {

namespace tr = sim::transport;

constexpr std::uint8_t kPortal = 0x08;
constexpr std::size_t kStopNameOffset = 0x10;
constexpr std::size_t kStopNameBytes = 16;
// Row direction a of a station orientation (DS:0x47C6, transport.md 3.8.4a).
constexpr std::array<int, 4> kRowDirection{3, 5, 5, 3};
// Track direction c (DS:0x47C2): the track row is the cursor's row moved by c.
constexpr std::array<int, 4> kTrackDirection{1, 7, 3, 5};

Result refuse(Refusal r, std::string message) {
    Result out;
    out.refusal = r;
    out.message = std::move(message);
    return out;
}

bool known_kind(int k) noexcept {
    return (k >= -8 && k <= 13) || k == -98 || k == -99;
}

bool valid_level(std::int32_t level) noexcept {
    return level >= 0 && level < tr::kDrLevels;
}

// Pixel position of a cell centre on one level plane (maps.md "The isometric view": 32 x 16 pixel diamonds, odd rows
// shifted by half a cell).
std::pair<std::int64_t, std::int64_t> screen_xy(MapCell c) noexcept {
    return {static_cast<std::int64_t>(c.x) * 32 + (c.y & 1) * 16, static_cast<std::int64_t>(c.y) * 8};
}

tr::StopTable& table_of(tr::Network& net, bool bus) {
    return bus ? net.bus_stops : net.stations;
}

std::vector<std::uint8_t>& junctions_of(tr::Network& net, JunctionTable t) {
    return t == JunctionTable::pb ? net.pb : net.ap;
}

// Rebuilds one junction table (RepairJunctions): keeps the records on junction pieces of the table (first one per
// key, in order), appends the missing keys while there is room.
struct RepairCount {
    int removed = 0;
    int added = 0;
    int no_room = 0;
};
RepairCount repair_table(tr::Network& net, JunctionTable table) {
    const bool road = table == JunctionTable::pb;
    const std::size_t stride = road ? tr::kPbBytes : tr::kApBytes;
    const std::size_t records = road ? tr::kPbRecords : tr::kApRecords;
    std::vector<std::array<std::uint8_t, 3>> want;
    const tr::MapLayers& m = net.map;
    for (int y = 0; y < tr::kMapSize; ++y) {
        for (int x = 1; x < tr::kMapSize; ++x) {  // x = 0 cannot be a key: byte 0 = 0 ends the table
            for (int level = 0; level < tr::kDrLevels; ++level) {
                if (junction_table(m.track_sprite(x, y, level)) == table) {
                    want.push_back(
                        {static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y), static_cast<std::uint8_t>(level)});
                }
            }
        }
    }
    std::vector<std::uint8_t>& bytes = junctions_of(net, table);
    std::vector<std::uint8_t> out(bytes.size(), 0);
    std::vector<std::array<std::uint8_t, 3>> kept;
    tr::ExtraBuses extra = net.extra_buses;  // the PB fields of buses 21..30 (#377) follow their records
    for (auto& row : extra.pb) {
        row.fill(0);
    }
    RepairCount n;
    bool ended = false;
    for (std::size_t i = 0; i < records; ++i) {
        const std::uint8_t* r = bytes.data() + i * stride;
        if (ended || r[0] == 0) {
            if (ended && std::any_of(r, r + stride, [](std::uint8_t b) { return b != 0; })) {
                ++n.removed;  // a record behind the terminator
            }
            ended = true;
            continue;
        }
        const std::array<std::uint8_t, 3> key{r[0], r[1], r[2]};
        if (std::ranges::find(want, key) == want.end() || std::ranges::find(kept, key) != kept.end()) {
            ++n.removed;
            continue;
        }
        std::copy_n(r, stride, out.begin() + static_cast<std::ptrdiff_t>(kept.size() * stride));
        if (road) {
            extra.pb[kept.size()] = net.extra_buses.pb[i];
        }
        kept.push_back(key);
    }
    for (const auto& key : want) {
        if (std::ranges::find(kept, key) != kept.end()) {
            continue;
        }
        if (kept.size() == records) {
            ++n.no_room;
            continue;
        }
        std::copy(key.begin(), key.end(), out.begin() + static_cast<std::ptrdiff_t>(kept.size() * stride));
        kept.push_back(key);
        ++n.added;
    }
    bytes = std::move(out);
    if (road) {
        net.extra_buses = std::move(extra);
    }
    return n;
}

}  // namespace

// --- tiers and rules ---------------------------------------------------------------------------------------------

std::string_view strictness_name(Strictness s) noexcept {
    return s == Strictness::format_only ? "format_only" : "game_rules";
}

bool needs_format_tier(const Command& c) noexcept {
    if (const auto* p = std::get_if<SetPortal>(&c)) {
        return p->remove == 0;
    }
    return std::holds_alternative<SetTrackPiece>(c) || std::holds_alternative<SetTrackSprite>(c);
}

bool large_station(const tr::Network& net, std::size_t st) noexcept {
    return st < net.stations.count() && net.stations.active(st) && net.stations.size_class(st) >= 4;
}

std::string tier_refusal(const tr::Network& net, const Command& c, Strictness s) {
    if (needs_format_tier(c) && s == Strictness::game_rules) {
        return std::format("{}: needs the strictness \"format only\"", to_string(c));
    }
    const auto* sim_command = std::get_if<SimCommand>(&c);
    const auto* stage = sim_command != nullptr ? std::get_if<sim::cmd::StationStage>(&sim_command->command) : nullptr;
    if (stage == nullptr || stage->station < 0) {
        return {};
    }
    const auto st = static_cast<std::size_t>(stage->station);
    if (st >= net.stations.count() || !net.stations.active(st) || large_station(net, st)) {
        return {};  // a missing record is the sim's refusal
    }
    if (s == Strictness::format_only && stage->expand == 0) {
        return {};
    }
    return std::format(
        "{}: station {} is small (type {}) and keeps its size; only a large station (type 4-7) can be expanded or "
        "reduced",
        to_string(c), st, net.stations.size_class(st));
}

bool is_map_edge_cell(std::int32_t x, std::int32_t y) noexcept {
    if (!tr::MapLayers::inside(x, y)) {
        return false;
    }
    // The two outermost columns and rows: the shipped maps have their portals there (also at x = 126).
    constexpr int kBand = 2;
    return x < kBand || y < kBand || x >= tr::kMapSize - kBand || y >= tr::kMapSize - kBand;
}

JunctionTable junction_table(std::uint8_t sprite) noexcept {
    if (sprite >= 0x50 && sprite <= 0x5F) {
        return JunctionTable::ap;
    }
    return sprite == 0x8E ? JunctionTable::pb : JunctionTable::none;
}

bool axis_only(tr::TrackTool tool) noexcept {
    return tool == tr::TrackTool::road || tool == tr::TrackTool::bridge_road || tool == tr::TrackTool::tunnel_rail ||
           tool == tr::TrackTool::tunnel_road;
}

// --- tool inputs -------------------------------------------------------------------------------------------------

DragLine drag_line(const tr::Tables& tables, MapCell start, MapCell target, bool axis) {
    DragLine best{.dir = -1, .steps = 0, .end = start};
    if (start == target) {
        return best;
    }
    const auto [tx, ty] = screen_xy(target);
    std::int64_t best_dist = std::numeric_limits<std::int64_t>::max();
    for (int d = 0; d < 8; ++d) {
        if (axis && d % 2 == 0) {
            continue;
        }
        MapCell c = start;
        for (int k = 1; k <= 127; ++k) {
            const tr::Cell n = tr::neighbour(tables, c.x, c.y, d);
            if (!tr::MapLayers::inside(n.x, n.y) || (n.x == c.x && n.y == c.y)) {
                break;  // the map edge (or tables without directions)
            }
            c = {n.x, n.y};
            const auto [cx, cy] = screen_xy(c);
            const std::int64_t dist = (cx - tx) * (cx - tx) + (cy - ty) * (cy - ty);
            if (dist < best_dist) {
                best_dist = dist;
                best = {.dir = d, .steps = k, .end = c};
            }
        }
    }
    return best;
}

sim::cmd::TrackDrag track_drag_command(const tr::Tables& tables, tr::TrackTool tool, bool remove, MapCell start,
                                       MapCell target, std::int32_t level) {
    const DragLine line = drag_line(tables, start, target, axis_only(tool));
    return {.tool = static_cast<std::int32_t>(tool),
            .remove = remove ? 1 : 0,
            .x = start.x,
            .ys = start.y - 2 * level,
            .view_level = level,
            .tunnel_level = std::clamp(level, 0, tr::kDrLevels - 1),
            .dir = line.dir,
            .steps = line.steps};
}

sim::cmd::TrackSlope slope_command(bool road, std::int32_t variant, bool remove, MapCell cell, std::int32_t level,
                                   bool connect) {
    return {.road = road ? 1 : 0,
            .variant = variant,
            .remove = remove ? 1 : 0,
            .x = cell.x,
            .ys = cell.y - 2 * level,
            .view_level = level,
            .connect = connect && !remove ? 1 : 0};
}

sim::cmd::StationTool station_command(bool bus, std::int32_t type, bool remove, MapCell cell, std::int32_t level) {
    return {.bus = bus ? 1 : 0,
            .type = type,
            .remove = remove ? 1 : 0,
            .x = cell.x,
            .ys = cell.y - 2 * level,
            .view_level = level};
}

std::optional<std::int32_t> station_at(const tr::Network& net, MapCell cell, std::int32_t level) {
    if (!tr::MapLayers::inside(cell.x, cell.y)) {
        return std::nullopt;
    }
    const tr::PlatformCell p = tr::platform_lookup(net, cell.x, cell.y, level);
    if (p.station < 0 || !net.stations.active(static_cast<std::size_t>(p.station))) {
        return std::nullopt;
    }
    return p.station;
}

std::optional<std::int32_t> bus_stop_at(const tr::Network& net, MapCell cell, std::int32_t level) {
    for (std::size_t i = 0; i < net.bus_stops.count() && net.bus_stops.active(i); ++i) {
        if (net.bus_stops.x(i) == cell.x && net.bus_stops.y(i) == cell.y && net.bus_stops.level(i) == level) {
            return static_cast<std::int32_t>(i);
        }
    }
    return std::nullopt;
}

MapCell station_cursor(const tr::Network& net, std::size_t st) {
    const unsigned type = (net.stations.byte(st, tr::kStopKind) >> 4U) & 7U;
    const int back = (kRowDirection[type & 3U] + 4) & 7;
    tr::Cell c{.x = net.stations.x(st), .y = net.stations.y(st)};
    for (int i = 0; i < 2; ++i) {
        c = tr::neighbour(net.tables, c.x, c.y, back);
    }
    return {c.x, c.y};
}

std::optional<sim::cmd::StationTool> auto_station_command(const Document& doc, bool bus, std::int32_t type,
                                                          MapCell pointer, std::int32_t level, bool remove) {
    const tr::Network& net = doc.network();
    type &= 7;
    if (remove) {
        if (bus) {
            if (const auto s = bus_stop_at(net, pointer, level)) {
                const auto t = static_cast<std::int32_t>(net.bus_stops.size_class(static_cast<std::size_t>(*s)));
                return station_command(true, t, true, pointer, level);
            }
        } else if (const auto st = station_at(net, pointer, level)) {
            const auto i = static_cast<std::size_t>(*st);
            return station_command(false, static_cast<std::int32_t>(net.stations.size_class(i)), true,
                                   station_cursor(net, i), level);
        }
        return std::nullopt;
    }
    const auto accepted = [&](const sim::cmd::StationTool& c) { return doc.try_command(SimCommand{c}).result.ok(); };
    if (const auto plain = station_command(bus, type, false, pointer, level); accepted(plain)) {
        return plain;
    }
    // The pointer on the track: the cursor is c back from it (stop), and 2a further back to the row start (station).
    for (int k = 0; k < 4; ++k) {
        const int o = ((type & 3) + k) & 3;
        const int a = kRowDirection[static_cast<std::size_t>(o)];
        const int c = kTrackDirection[static_cast<std::size_t>(o)];
        tr::Cell cur = tr::neighbour(net.tables, pointer.x, pointer.y, (c + 4) & 7);
        if (!bus) {
            for (int i = 0; i < 2; ++i) {
                cur = tr::neighbour(net.tables, cur.x, cur.y, (a + 4) & 7);
            }
        }
        if (!tr::MapLayers::inside(cur.x, cur.y)) {
            continue;
        }
        const auto cmd = station_command(bus, (type & 4) | o, false, {cur.x, cur.y}, level);
        if (accepted(cmd)) {
            return cmd;
        }
    }
    return std::nullopt;
}

std::vector<MapCell> station_footprint(const tr::Tables& tables, const sim::cmd::StationTool& c) {
    const MapCell cursor{c.x, c.ys + 2 * c.view_level};
    if (c.bus != 0) {
        return {cursor};
    }
    const auto o = static_cast<std::size_t>(c.type & 3);
    std::vector<MapCell> out;
    tr::Cell row{.x = cursor.x, .y = cursor.y};
    for (int r = 0; r < 2; ++r) {
        tr::Cell cell = row;
        for (int j = 0; j < 5; ++j) {
            if (tr::MapLayers::inside(cell.x, cell.y)) {
                out.push_back({cell.x, cell.y});
            }
            cell = tr::neighbour(tables, cell.x, cell.y, kRowDirection[o]);
        }
        row = tr::neighbour(tables, row.x, row.y, kTrackDirection[o]);
    }
    return out;
}

std::optional<sim::cmd::StationStage> stage_command(const tr::Network& net, MapCell cell, std::int32_t level,
                                                    bool expand) {
    const auto st = station_at(net, cell, level);
    if (!st) {
        return std::nullopt;
    }
    return sim::cmd::StationStage{.station = *st, .expand = expand ? 1 : 0, .view_level = level};
}

std::vector<Command> demolish_candidates(const Document& doc, MapCell cell, std::int32_t level, Strictness strictness) {
    std::vector<Command> out;
    const tr::Network& net = doc.network();
    if (!tr::MapLayers::inside(cell.x, cell.y) || level < 0 || level > 15) {
        return out;
    }
    if (const auto st = station_at(net, cell, level)) {
        const auto s = static_cast<std::size_t>(*st);
        const int type = static_cast<int>((net.stations.byte(s, tr::kStopKind) >> 4U) & 7U);
        const int l = net.stations.level(s);
        out.emplace_back(SimCommand{station_command(false, type, true, station_cursor(net, s), l)});
    }
    if (const auto stop = bus_stop_at(net, cell, level)) {
        const int type =
            static_cast<int>((net.bus_stops.byte(static_cast<std::size_t>(*stop), tr::kStopKind) >> 4U) & 7U);
        out.emplace_back(SimCommand{station_command(true, type, true, cell, level)});
    }
    const std::uint8_t piece = valid_level(level) ? net.map.track_sprite(cell.x, cell.y, level) : tr::kNoSprite;
    if (piece != tr::kNoSprite) {
        if (piece == kPortal && strictness == Strictness::format_only) {
            out.emplace_back(SetPortal{.x = cell.x, .y = cell.y, .level = level, .remove = 1});
        }
        // The tools that can remove a piece of this kind (transport.md 3.1, 3.8.1); all of them when the tables do not
        // know the kind.
        const int kind = net.tables.track_kind(piece);
        using TT = tr::TrackTool;
        std::vector<TT> tools;
        bool slopes = false;
        if (kind == 1 || kind == 9) {
            tools = {TT::rail, TT::bridge_rail};
        } else if (kind == 12 || kind == 13) {
            tools = {TT::rail, TT::road};
        } else if (kind == 6 || (kind == 7 && piece != 0x79 && piece != 0x7B)) {
            tools = {TT::road, TT::bridge_road};
        } else if (kind == 2 || kind == 3) {
            tools = {TT::monorail};
        } else if (kind == 5) {
            tools = {TT::tunnel_rail};
        } else if (kind == 7) {
            tools = {TT::tunnel_road};
        } else if (kind == 4 || kind == 8) {
            slopes = true;
        } else {
            tools = {TT::rail,        TT::road,        TT::monorail,   TT::bridge_rail,
                     TT::bridge_road, TT::tunnel_rail, TT::tunnel_road};
            slopes = true;
        }
        if (slopes) {
            for (const bool road : {false, true}) {
                out.emplace_back(SimCommand{slope_command(road, 1, true, cell, level)});
            }
        }
        for (const TT tool : tools) {
            const bool tunnel = tool == TT::tunnel_rail || tool == TT::tunnel_road;
            // A one-cell drag (steps 0) in direction d removes the cell's connection d (the start rule of 3.8.2:
            // a = d, b = none), so a straight piece goes without touching its neighbours; tunnels go as a whole along
            // their axis.
            for (int d = axis_only(tool) ? 1 : 0; d < (tunnel ? 4 : 8); d += axis_only(tool) ? 2 : 1) {
                sim::cmd::TrackDrag c = track_drag_command(net.tables, tool, true, cell, cell, level);
                c.dir = d;
                c.steps = 0;
                out.emplace_back(SimCommand{c});
            }
        }
    }
    out.emplace_back(SimCommand{sim::cmd::Demolish{.x = cell.x, .y = cell.y, .level = level}});
    return out;
}

std::optional<Command> demolish_command(const Document& doc, MapCell cell, std::int32_t level, Strictness strictness) {
    for (const Command& c : demolish_candidates(doc, cell, level, strictness)) {
        const CommandPreview p = doc.try_command(c);
        // A command that changes nothing (a drag over a piece of another family) is no removal.
        if (p.result.ok() && !p.cells.empty()) {
            OA4_LOG_DEBUG("editor.cmd", "demolish ({}, {}) L{}: {}", cell.x, cell.y, level, to_string(c));
            return c;
        }
    }
    return std::nullopt;
}

std::vector<MapCell> changed_cells(const tr::MapLayers& a, const tr::MapLayers& b) {
    std::vector<MapCell> out;
    for (int y = 0; y < tr::kMapSize; ++y) {
        for (int x = 0; x < tr::kMapSize; ++x) {
            const std::size_t i = tr::MapLayers::index(x, y);
            bool diff = a.mb[i] != b.mb[i] || a.mr[i] != b.mr[i] || a.mh[i] != b.mh[i] || a.ma[i] != b.ma[i];
            for (int level = 0; level < tr::kDbLevels && !diff; ++level) {
                diff = a.cell_sprite(x, y, level) != b.cell_sprite(x, y, level) ||
                       a.track_sprite(x, y, level) != b.track_sprite(x, y, level);
            }
            if (diff) {
                out.push_back({x, y});
            }
        }
    }
    return out;
}

// --- editor-only commands ----------------------------------------------------------------------------------------

namespace detail {

Result run_transport(const SetPortal& e, tr::Network& net) {
    tr::MapLayers& m = net.map;
    if (!tr::MapLayers::inside(e.x, e.y) || !valid_level(e.level) || (e.remove != 0 && e.remove != 1)) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_portal ({}, {}) L{}: outside the map or levels 0..11", e.x, e.y, e.level));
    }
    if (!tr::in_portal_band(e.x, e.y, e.level)) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_portal ({}, {}) L{}: portals only in the map-edge band (x or y "
                                  "0, 1, 126, 127) or the last two screen rows the view shows of the level",
                                  e.x, e.y, e.level));
    }
    const std::uint8_t t = m.track_sprite(e.x, e.y, e.level);
    if (const auto st = station_at(net, {e.x, e.y}, e.level)) {
        return refuse(Refusal::occupied,
                      std::format("set_portal ({}, {}) L{}: the cell belongs to station {}", e.x, e.y, e.level, *st));
    }
    if (e.remove != 0) {
        if (t != kPortal) {
            return refuse(
                Refusal::invalid_argument,
                std::format("set_portal ({}, {}) L{} remove: piece {:#04x} is no portal", e.x, e.y, e.level, t));
        }
    } else if (t == kPortal) {
        return {};
    } else if (t != tr::kNoSprite) {
        return refuse(Refusal::occupied, std::format("set_portal ({}, {}) L{}: track piece {:#04x} is already there",
                                                     e.x, e.y, e.level, t));
    }
    if (!m.set_track_sprite(e.x, e.y, e.level, e.remove != 0 ? tr::kNoSprite : kPortal)) {
        return refuse(Refusal::catalogue_full,
                      std::format("set_portal ({}, {}) L{}: the track catalogue is full", e.x, e.y, e.level));
    }
    return {};
}

Result run_transport(const SetTrackPiece& e, tr::Network& net) {
    tr::MapLayers& m = net.map;
    if (!tr::MapLayers::inside(e.x, e.y) || !valid_level(e.level) || e.sprite < 0 || e.sprite > 0xFF) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_track_piece ({}, {}) L{} = {:#x}: outside the map, levels 0..11 or sprites "
                                  "0..255",
                                  e.x, e.y, e.level, e.sprite));
    }
    const auto p = static_cast<std::uint8_t>(e.sprite);
    if (p != tr::kNoSprite && !known_kind(net.tables.track_kind(p))) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_track_piece {:#04x}: kind {} is outside the known set (-99, -98, -8..13)", p,
                                  net.tables.track_kind(p)));
    }
    const std::uint8_t t = m.track_sprite(e.x, e.y, e.level);
    if (t == p) {
        return {};
    }
    if (const auto st = station_at(net, {e.x, e.y}, e.level)) {
        // The station's rows belong to its stage (F-STOP-PIECE); change them with the station tool.
        return refuse(Refusal::occupied, std::format("set_track_piece ({}, {}) L{}: the cell belongs to station {}",
                                                     e.x, e.y, e.level, *st));
    }
    const JunctionTable old_table = junction_table(t);
    const JunctionTable new_table = junction_table(p);
    // The record first: a full table refuses before the map changes.
    bool inserted = false;
    if (new_table != JunctionTable::none && new_table != old_table) {
        if (e.x == 0) {
            return refuse(Refusal::invalid_argument,
                          std::format("set_track_piece ({}, {}) L{}: a junction at x = 0 cannot have a record (byte 0 "
                                      "= 0 ends the table)",
                                      e.x, e.y, e.level));
        }
        const tr::RecordInsert r = tr::junction_insert(net, new_table == JunctionTable::pb, e.x, e.y, e.level);
        if (r == tr::RecordInsert::full) {
            return refuse(Refusal::table_full,
                          std::format("set_track_piece ({}, {}) L{}: the {} table is full ({} records)", e.x, e.y,
                                      e.level, new_table == JunctionTable::pb ? "PB" : "AP",
                                      new_table == JunctionTable::pb ? tr::kPbRecords : tr::kApRecords));
        }
        inserted = r == tr::RecordInsert::inserted;
    }
    if (!m.set_track_sprite(e.x, e.y, e.level, p)) {
        if (inserted) {
            (void)tr::junction_delete(net, new_table == JunctionTable::pb, e.x, e.y, e.level);
        }
        return refuse(
            Refusal::catalogue_full,
            std::format("set_track_piece ({}, {}) L{} = {:#04x}: the track catalogue is full", e.x, e.y, e.level, p));
    }
    if (old_table != JunctionTable::none && old_table != new_table) {
        (void)tr::junction_delete(net, old_table == JunctionTable::pb, e.x, e.y, e.level);
    }
    return {};
}

Result run_transport(const SetStopName& e, tr::Network& net) {
    const bool bus = e.bus != 0;
    tr::StopTable& t = table_of(net, bus);
    if ((e.bus != 0 && e.bus != 1) || e.record < 0 || static_cast<std::size_t>(e.record) >= t.count() ||
        !t.active(static_cast<std::size_t>(e.record))) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_stop_name {} {}: no such {} record in use", bus ? "SB" : "AS", e.record,
                                  bus ? "bus stop" : "station"));
    }
    const std::string game = formats::utf8_to_game_text(e.name);
    // utf8_to_game_text writes '?' for what the font cannot show.
    const bool lossy = std::ranges::count(game, '?') != std::ranges::count(e.name, '?');
    if (game.empty() || game.size() > kStopNameBytes || lossy) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_stop_name \"{}\": 1..16 characters of the game font (letters, digits, "
                                  "punctuation, umlauts)",
                                  e.name));
    }
    const auto i = static_cast<std::size_t>(e.record);
    for (std::size_t k = 0; k < kStopNameBytes; ++k) {
        t.set_byte(i, kStopNameOffset + k, k < game.size() ? static_cast<std::uint8_t>(game[k]) : 0);
    }
    return {};
}

Result run_transport(const RepairJunctions& /*e*/, tr::Network& net) {
    const RepairCount ap = repair_table(net, JunctionTable::ap);
    const RepairCount pb = repair_table(net, JunctionTable::pb);
    Result r;
    r.message = std::format("AP: {} removed, {} added, {} without room; PB: {} removed, {} added, {} without room",
                            ap.removed, ap.added, ap.no_room, pb.removed, pb.added, pb.no_room);
    if (ap.no_room + pb.no_room > 0) {
        OA4_LOG_WARN("editor.cmd", "repair_junctions: {}", r.message);
    } else {
        OA4_LOG_DEBUG("editor.cmd", "repair_junctions: {}", r.message);
    }
    return r;
}

}  // namespace detail

}  // namespace oa4::editor
