#include "oa4/mapgen/network.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <map>
#include <optional>
#include <queue>
#include <string>
#include <tuple>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/editor/terrain.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/heightfield.hpp"
#include "oa4/mapgen/random.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::mapgen {

namespace tr = sim::transport;

namespace {

constexpr int kEdgeMargin =
    2;  // cells next to the map edge stay free (portals live there, junction records need x >= 1)
constexpr int kHubRadius = 9;       // a town's end cells lie within this many cells of its centre
constexpr int kHubTries = 3;        // end cells tried per link
constexpr int kBuildAttempts = 14;  // route + build attempts per end cell, refused cells are avoided afterwards
constexpr int kTurnPenalty = 40;
constexpr int kStationRadius = 14;  // stations and stops are searched within this many cells of the town centre
constexpr int kNone = -1;
constexpr std::uint8_t kRoadStraightA = 0x8C;
constexpr std::uint8_t kRoadStraightB = 0x8D;

using Index = std::size_t;
constexpr int idx(int x, int y) {
    return y * kGridSize + x;
}
constexpr int cell_x(int i) {
    return i % kGridSize;
}
constexpr int cell_y(int i) {
    return i / kGridSize;
}

// Pixel position of a cell centre (map-editor.md: 32 px per column, rows 8 px, odd rows shifted half a cell).
std::pair<int, int> pixel(int i) {
    return {cell_x(i) * 32 + (cell_y(i) & 1) * 16, cell_y(i) * 8};
}

// Squared pixel distance between two cells.
long long pixel_distance2(int a, int b) {
    const auto [ax, ay] = pixel(a);
    const auto [bx, by] = pixel(b);
    const long long dx = ax - bx;
    const long long dy = ay - by;
    return dx * dx + dy * dy;
}

bool land_kind(editor::CellKind k) {
    switch (k) {
        case editor::CellKind::open_land:
        case editor::CellKind::field:
        case editor::CellKind::own_land:
        case editor::CellKind::houses:
        case editor::CellKind::apartments:
        case editor::CellKind::forest:
        case editor::CellKind::slope:
            return true;  // not forest: a drag may only start on cells whose occupancy is ground, soil, field or houses
        default:
            return false;
    }
}

// What it costs a line to cross a cell: open land is free, anything that has to be cleared costs a detour.
int cell_cost(editor::CellKind k) {
    switch (k) {
        case editor::CellKind::field:
            return 8;
        case editor::CellKind::own_land:
            return 4;
        case editor::CellKind::houses:
            return 16;
        case editor::CellKind::apartments:
            return 28;
        case editor::CellKind::forest:
            return 30;
        case editor::CellKind::slope:
            return 40;
        default:
            return 0;
    }
}

// Length of one step in pixels, rounded: straight on the screen 0/4 = 16, 2/6 = 32, the diagonals 1/3/5/7 = 18.
int step_cost(int heading) {
    if ((heading & 1) != 0) {
        return 18;
    }
    return (heading & 3) == 0 ? 16 : 32;
}

struct Bridge {          // a water crossing inside a straight path: ramp up, deck over the water, ramp down
    std::size_t at = 0;  // index in Path::cells of the cell before the first ramp cell (the road end B)
    int water = 0;       // water cells under the deck
    int pre = 0;         // land cells between the up ramp and the water, carried on an elevated road
    int post = 0;        // the same after the water, before the down ramp
    [[nodiscard]] std::size_t cells() const noexcept {  // cells after B up to and including the last down-ramp cell
        return static_cast<std::size_t>(2 * 4 + pre + water + post);
    }
};

struct Path {
    std::vector<int> cells{};  // from the start to the goal, both included
    std::vector<int> heads{};  // heads[i] = heading of the step cells[i] -> cells[i + 1]
    std::vector<Bridge> bridges{};
    bool terraform = false;  // some cells are gentle slopes the build levels first (the terrain tool, #451)
};

constexpr int kRamp = 4;  // cells of a ramp (the slope tool's length)
constexpr int kMaxWater = 40;
constexpr int kMaxLand = 12;     // elevated land cells on each side of the water    // water cells one bridge spans
constexpr int kLevelCost = 30;   // extra cost of a cell that has to be levelled
constexpr int kBridgeCost = 90;  // extra cost of a crossing: ramps and pillars are dear and ugly

// Headings a line must leave its first cell and enter its goal cell in (-1: any), for a station's straight track row.
struct LineEnds {
    int start_heading = -1;
    int goal_heading = -1;
    std::vector<int> pre{};  // straight track row laid before the start cell (cells in order, last one next to it)
    int pre_heading = 0;
    std::vector<int> post{};  // and after the goal cell
    int post_heading = 0;
};

// A rail station site: the station tool's cursor and type, the track row (5 straight cells) and the end the line uses.
struct Site {
    editor::MapCell cursor{};
    int type = 0;
    int end = 0;               // cell of the track row the line meets
    int outward = 0;           // heading from `end` away from the row
    std::vector<int> cells{};  // both rows
};

struct Group {  // the towns of one ground level, networked on their own
    int level = 3;
    std::vector<unsigned> towns{};
};

class Builder {
public:
    Builder(editor::Document& doc, const std::vector<TownSite>& towns, const Box& box)
        : doc_(doc),
          towns_(towns),
          box_(box),
          info_(kGridCells),
          avoid_(kGridCells, 0),
          nb_(kGridCells),
          water_dist_(kGridCells * 4, 0) {
        const tr::Tables& tables = doc.network().tables;
        for (int i = 0; i < static_cast<int>(kGridCells); ++i) {
            info_[static_cast<Index>(i)] = editor::describe_cell(doc.map(), cell_x(i), cell_y(i));
            for (int d = 0; d < 8; ++d) {
                const tr::Cell n = tr::neighbour(tables, cell_x(i), cell_y(i), d);
                const bool ok = tr::MapLayers::inside(n.x, n.y) && !(n.x == cell_x(i) && n.y == cell_y(i));
                nb_[static_cast<Index>(i)][static_cast<Index>(d)] = ok ? idx(n.x, n.y) : kNone;
            }
        }
    }

    // Steps along each axis heading (1, 3, 5, 7) to the first water cell, 0 when none within kMaxLand + 6 steps.
    void fill_water_distance() {
        for (int i = 0; i < static_cast<int>(kGridCells); ++i) {
            for (int h = 1; h < 8; h += 2) {
                int c = i;
                for (int k = 1; k <= kMaxLand + 6 && c != kNone; ++k) {
                    c = nb_[static_cast<Index>(c)][static_cast<Index>(h)];
                    if (c != kNone && info_[static_cast<Index>(c)].kind == editor::CellKind::water) {
                        water_dist_[static_cast<Index>(i * 4 + h / 2)] = static_cast<std::uint8_t>(k);
                        break;
                    }
                }
            }
        }
    }

    // True when the transport tables give every cell its eight neighbours (an EXE or the synthetic ones, not zeros).
    [[nodiscard]] bool geometry_usable() const {
        const auto& n = nb_[static_cast<Index>(idx(64, 64))];
        return std::ranges::all_of(n, [](int v) { return v != kNone; }) && n[1] != n[5] && n[3] != n[7];
    }

    NetworkReport run();

private:
    editor::Document& doc_;
    const std::vector<TownSite>& towns_;
    Box box_;
    std::vector<editor::CellInfo> info_;
    std::vector<std::uint8_t> avoid_;
    std::vector<std::array<int, 8>> nb_;
    std::vector<std::uint8_t> water_dist_;
    NetworkReport report_{};
    bool terra_ = false;  // route() may cross gentle slopes (levelled before the line is built)
    std::vector<std::uint8_t> connected_ = std::vector<std::uint8_t>(64, 0);  // by town: on a road of 2+ towns
    std::vector<std::size_t> comp_id_ = std::vector<std::size_t>(64, 0);      // by town: its road component
    std::vector<int> road_cells_{};                                           // every cell of a built road
    std::vector<int> rail_cells_{};
    std::vector<std::vector<int>> street_cells_{};  // by town: the cells of its street grid
    void lay_streets(unsigned town);

    [[nodiscard]] int town_cell(unsigned t) const { return idx(towns_[t].x, towns_[t].y); }

    // The 6 x 6 plaza towns.cpp keeps open at a city's rim (#429, #449): line ends and stations go there first.
    [[nodiscard]] bool in_plaza(unsigned t, int c) const {
        if (towns_[t].size_class != 2) {
            return false;
        }
        const int dx = cell_x(c) - towns_[t].plaza_x;
        const int dy = cell_y(c) - towns_[t].plaza_y;
        return dx >= 0 && dx <= 5 && dy >= 0 && dy <= 5;
    }

    [[nodiscard]] bool passable(int i, int level) const {
        const int x = cell_x(i);
        const int y = cell_y(i);
        const editor::CellInfo& c = info_[static_cast<Index>(i)];
        return land_kind(c.kind) && c.flat && c.level == level && !c.track && !c.underground && !c.elevated &&
               avoid_[static_cast<Index>(i)] == 0 && x >= kEdgeMargin && x < kGridSize - kEdgeMargin &&
               y >= 2 * level + 2 && y < kGridSize - kEdgeMargin - 2;
    }

    // A cell a line may be levelled on: land at the normal level or one below, no building, track or forest.
    [[nodiscard]] bool levellable(int i, int level) const {
        const int x = cell_x(i);
        const int y = cell_y(i);
        const editor::CellInfo& c = info_[static_cast<Index>(i)];
        const bool soil = c.kind == editor::CellKind::slope || c.kind == editor::CellKind::open_land;
        return soil && !c.flat && (c.level == level || c.level == level - 1) && !c.track && !c.underground &&
               !c.elevated && avoid_[static_cast<Index>(i)] == 0 && x >= kEdgeMargin + 1 &&
               x < kGridSize - kEdgeMargin - 1 && y >= 2 * level + 3 && y < kGridSize - kEdgeMargin - 3;
    }

    // A drag may only start on open ground (not forest, not a slope): the occupancy rule of the start cell.
    static bool start_ok(const editor::CellInfo& c) {
        return c.flat && c.kind != editor::CellKind::forest && c.kind != editor::CellKind::slope;
    }

    void refresh(const std::vector<int>& cells) {
        for (const int i : cells) {
            info_[static_cast<Index>(i)] = editor::describe_cell(doc_.map(), cell_x(i), cell_y(i));
        }
    }

    [[nodiscard]] std::vector<int> hubs(unsigned town, int level) const;
    [[nodiscard]] Bridge bridge_span(int from, int heading, const std::vector<std::uint8_t>& goals) const;
    [[nodiscard]] std::optional<Path> route(bool rail, int level, const std::vector<int>& starts,
                                            const std::vector<std::uint8_t>& goals, int aim,
                                            const LineEnds& ends = {}) const;
    [[nodiscard]] bool build(const Path& path, bool rail, int level, std::vector<int>& culprits);
    [[nodiscard]] bool level_cell(int c, int level);
    [[nodiscard]] bool build_bridge(const Path& path, const Bridge& br, bool rail, std::vector<int>& culprits);
    [[nodiscard]] bool verify(const Path& path, bool rail, int level, std::vector<int>& bad) const;
    bool link(bool rail, int level, unsigned from, unsigned to, const std::vector<std::uint8_t>& goals,
              const std::vector<int>& own, const LineEnds& ends = {}, const std::vector<int>& first = {});
    void connect_group(const Group& g);
    void rail_line(const Group& g);
    void place_stations(const std::vector<int>& cells, unsigned town, bool bus, int level, int reach = 1);
    [[nodiscard]] std::vector<Site> station_sites(unsigned town, int level);
    [[nodiscard]] bool station_line(const Group& g, unsigned a, unsigned b);
    [[nodiscard]] bool hub_station_line(const Group& g, unsigned a, unsigned b);
    std::map<std::string, unsigned> site_refusals_{};  // why a rail station site was refused, for the log
    [[nodiscard]] bool room() {
        const editor::CatalogueUsage u = editor::catalogue_usage(doc_.map());
        return u.db_used < kNetworkDbBudget && u.dr_used < kNetworkDrBudget;
    }
};

// The cells around a town centre that can take a line end, nearest first.
std::vector<int> Builder::hubs(unsigned town, int level) const {
    const int c = town_cell(town);
    std::vector<int> out;
    for (int dy = -kHubRadius; dy <= kHubRadius; ++dy) {
        for (int dx = -kHubRadius; dx <= kHubRadius; ++dx) {
            const int x = cell_x(c) + dx;
            const int y = cell_y(c) + dy;
            if (x < 0 || y < 0 || x >= kGridSize || y >= kGridSize || !box_.contains(x, y)) {
                continue;
            }
            if (passable(idx(x, y), level) && start_ok(info_[static_cast<Index>(idx(x, y))])) {
                out.push_back(idx(x, y));
            }
        }
    }
    std::ranges::sort(out, [&](int a, int b) {
        const bool pa = in_plaza(town, a);
        const bool pb = in_plaza(town, b);
        if (pa != pb) {
            return pa;
        }
        const long long da = pixel_distance2(a, c);
        const long long db = pixel_distance2(b, c);
        return da != db ? da < db : a < b;
    });
    return out;
}

// The bridge from the road end `from` going `heading`, if one fits: four flat open cells for the ramp, up to kMaxLand
// land cells the elevated road crosses (slopes down to the shore), 1..kMaxWater water cells, again land cells and four
// flat open cells for the far ramp, then a landing cell (all at ground level 3). Empty `water` = none.
Bridge Builder::bridge_span(int from, int heading, const std::vector<std::uint8_t>& goals) const {
    int c = from;
    const auto step = [&]() {
        c = c == kNone ? kNone : nb_[static_cast<Index>(c)][static_cast<Index>(heading)];
        return c;
    };
    const auto kind = [&](int i) { return info_[static_cast<Index>(i)].kind; };
    const auto elevated_ok = [&](int i) {  // a cell the elevated road may cross (slopes included: level 4 is free air)
        if (i == kNone) {
            return false;
        }
        const editor::CellInfo& ci = info_[static_cast<Index>(i)];
        return land_kind(ci.kind) && ci.level == 3 && !ci.track && !ci.underground && !ci.elevated &&
               avoid_[static_cast<Index>(i)] == 0 && kind(i) != editor::CellKind::houses &&
               kind(i) != editor::CellKind::apartments && cell_x(i) >= kEdgeMargin &&
               cell_x(i) < kGridSize - kEdgeMargin && cell_y(i) >= 8 && cell_y(i) < kGridSize - kEdgeMargin - 2;
    };
    const auto ramp_ok = [&](int i) {
        return i != kNone && passable(i, 3) && kind(i) != editor::CellKind::houses &&
               kind(i) != editor::CellKind::apartments;
    };
    Bridge none;
    if (const int wd = water_dist_[static_cast<Index>(from * 4 + heading / 2)]; wd < kRamp + 1) {
        return none;  // no water ahead, or too close for the ramp
    }
    for (int i = 0; i < kRamp; ++i) {
        if (!ramp_ok(step())) {
            return none;
        }
    }
    Bridge br;
    step();
    while (c != kNone && kind(c) != editor::CellKind::water && elevated_ok(c) && br.pre < kMaxLand) {
        ++br.pre;
        step();
    }
    // A deck already on the water (rail or road, level 4) blocks the cell: two pieces never share one (#459).
    while (c != kNone && kind(c) == editor::CellKind::water && !info_[static_cast<Index>(c)].elevated &&
           br.water < kMaxWater) {
        ++br.water;
        step();
    }
    if (br.water == 0 || c == kNone) {
        OA4_LOG_TRACE("mapgen", "bridge_span: no water after pre {} (cell kind {})", br.pre,
                      c == kNone ? "none" : editor::cell_kind_name(kind(c)));
        return none;
    }
    OA4_LOG_TRACE("mapgen", "bridge_span: water {} after pre {} from ({}, {}) heading {}", br.water, br.pre,
                  cell_x(from), cell_y(from), heading);
    // c is the first cell after the water: elevated land until four flat cells follow.
    for (; br.post <= kMaxLand; ++br.post, step()) {
        int probe = c;
        bool flat4 = true;
        for (int i = 0; i < kRamp && flat4; ++i) {
            flat4 = ramp_ok(probe);
            probe = probe == kNone ? kNone : nb_[static_cast<Index>(probe)][static_cast<Index>(heading)];
        }
        if (flat4) {
            c = probe;
            break;
        }
        if (!elevated_ok(c)) {
            OA4_LOG_TRACE("mapgen", "bridge_span: far shore blocked at post {} kind {}", br.post,
                          editor::cell_kind_name(kind(c)));
            return none;
        }
    }
    if (br.post > kMaxLand || c == kNone || (!passable(c, 3) && goals[static_cast<Index>(c)] == 0)) {
        return none;
    }
    return br;
}

// A* over (cell, heading). Rail turns by 45 degrees, road by 90 degrees (the game's pieces); the start may leave in any
// heading. A goal cell ends the route (it is entered, never crossed). Integer costs, ties broken by node number.
std::optional<Path> Builder::route(bool rail, int level, const std::vector<int>& starts,
                                   const std::vector<std::uint8_t>& goals, int aim, const LineEnds& ends) const {
    constexpr int kInf = 1 << 28;
    const auto node = [](int cell, int heading) { return cell * 8 + heading; };
    std::vector<int> cost(kGridCells * 8, kInf);
    std::vector<int> parent(kGridCells * 8, kNone);
    std::vector<int> span(kGridCells * 8, kNone);  // index into `jumps` of the bridge that led into the node, or none
    std::vector<Bridge> jumps;                     // the bridges found (few), not one 32-byte slot per node
    using Entry = std::tuple<int, int, int>;       // f, g, node
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
    const auto [aim_x, aim_y] = pixel(aim);
    const auto heuristic = [&](int cell) {
        const auto [px, py] = pixel(cell);
        return std::max(std::abs(px - aim_x), std::abs(py - aim_y));
    };
    std::vector<std::uint8_t> is_start(kGridCells, 0);
    for (const int start : starts) {
        is_start[static_cast<Index>(start)] = 1;
        for (int h = rail ? 0 : 1; h < 8; h += rail ? 1 : 2) {
            if (ends.start_heading >= 0 && h != ends.start_heading) {
                continue;
            }
            cost[static_cast<Index>(node(start, h))] = 0;
            open.emplace(heuristic(start), 0, node(start, h));
        }
    }
    int goal_node = kNone;
    while (!open.empty()) {
        const auto [f, g, n] = open.top();
        open.pop();
        (void)f;
        if (g > cost[static_cast<Index>(n)]) {
            continue;
        }
        const int cell = n / 8;
        const int heading = n % 8;
        if (is_start[static_cast<Index>(cell)] == 0 && goals[static_cast<Index>(cell)] != 0 &&
            (ends.goal_heading < 0 || heading == ends.goal_heading)) {
            goal_node = n;
            break;
        }
        const std::array<int, 3> turns = rail ? std::array<int, 3>{0, 1, 7} : std::array<int, 3>{0, 2, 6};
        const bool straight_only = is_start[static_cast<Index>(cell)] != 0 && ends.start_heading >= 0;
        for (const int turn : turns) {
            if (straight_only && turn != 0) {
                continue;  // a station's track row runs on straight from its end
            }
            const int h2 = (heading + turn) & 7;
            const int next = nb_[static_cast<Index>(cell)][static_cast<Index>(h2)];
            if (next == kNone) {
                continue;
            }
            const bool is_goal =
                goals[static_cast<Index>(next)] != 0 && (ends.goal_heading < 0 || h2 == ends.goal_heading);
            const bool slope_ok = terra_ && !is_goal && levellable(next, level);
            if (!is_goal && !passable(next, level) && !slope_ok) {
                continue;
            }
            int g2 = g + step_cost(h2) + (turn != 0 ? kTurnPenalty : 0);
            if (!is_goal) {
                g2 += cell_cost(info_[static_cast<Index>(next)].kind) + (slope_ok ? kLevelCost : 0);
            }
            const int n2 = node(next, h2);
            if (g2 < cost[static_cast<Index>(n2)]) {
                cost[static_cast<Index>(n2)] = g2;
                parent[static_cast<Index>(n2)] = n;
                span[static_cast<Index>(n2)] = kNone;
                open.emplace(g2 + heuristic(next), g2, n2);
            }
        }
        if (level == 3 && (heading & 1) != 0 && is_start[static_cast<Index>(cell)] == 0) {
            const Bridge br = bridge_span(cell, heading, goals);
            if (br.water > 0) {
                int land = cell;
                for (std::size_t i = 0; i <= br.cells(); ++i) {
                    land = nb_[static_cast<Index>(land)][static_cast<Index>(heading)];
                }
                const int g2 = g + step_cost(heading) * static_cast<int>(br.cells() + 1) + kBridgeCost + 6 * br.water +
                               12 * (br.pre + br.post);
                const int n2 = node(land, heading);
                if (g2 < cost[static_cast<Index>(n2)]) {
                    cost[static_cast<Index>(n2)] = g2;
                    parent[static_cast<Index>(n2)] = n;
                    span[static_cast<Index>(n2)] = static_cast<int>(jumps.size());
                    jumps.push_back(br);
                    open.emplace(g2 + heuristic(land), g2, n2);
                }
            }
        }
    }
    if (goal_node == kNone) {
        return std::nullopt;
    }
    Path path;
    path.terraform = terra_;
    // Backwards; a bridge node expands to the cells it jumped over (1 + ... + the landing), nearest the landing first.
    std::vector<std::pair<std::size_t, Bridge>> found;  // (index in the backwards list of the cell B, bridge)
    for (int n = goal_node; n != kNone; n = parent[static_cast<Index>(n)]) {
        path.cells.push_back(n / 8);
        path.heads.push_back(n % 8);
        if (const int j = span[static_cast<Index>(n)]; j != kNone) {
            const Bridge& jump = jumps[static_cast<Index>(j)];
            int c = n / 8;
            for (std::size_t i = 0; i < jump.cells(); ++i) {
                c = nb_[static_cast<Index>(c)][static_cast<Index>((n % 8 + 4) & 7)];
                path.cells.push_back(c);
                path.heads.push_back(n % 8);
            }
            found.emplace_back(path.cells.size(), jump);  // the next pushed cell is B; fixed up after the reverse
        }
    }
    std::ranges::reverse(path.cells);
    std::ranges::reverse(path.heads);
    for (const auto& [back_index, jump] : found) {
        Bridge br = jump;
        br.at = path.cells.size() - 1 - back_index;
        path.bridges.push_back(br);
    }
    std::ranges::sort(path.bridges, [](const Bridge& l, const Bridge& r) { return l.at < r.at; });
    // heads[i] was the arrival heading of cells[i]; the step cells[i] -> cells[i + 1] has heading arrival[i + 1].
    path.heads.erase(path.heads.begin());
    return path;
}

// The drags of a path: one per run of equal headings, each starting where the last ended (the game combines the pieces
// at the turn). Returns false and the cells of the refused run when a tool refuses.
bool Builder::build(const Path& path, bool rail, int level, std::vector<int>& culprits) {
    const tr::Tables& tables = doc_.network().tables;
    const tr::TrackTool tool = rail ? tr::TrackTool::rail : tr::TrackTool::road;
    // Forest on the route is cleared with the ground tool first (a drag starts on open ground only).
    for (const int c : path.cells) {
        if (info_[static_cast<Index>(c)].kind != editor::CellKind::forest) {
            continue;
        }
        const editor::SurfacePlan plan =
            editor::surface_commands(doc_.map(), cell_x(c), cell_y(c), editor::Surface::open_land, 0, {});
        bool ok = plan.ok();
        for (const editor::Command& cmd : plan.commands) {
            ok = ok && doc_.execute(cmd).ok();
        }
        if (!ok) {
            culprits.assign(1, c);
            OA4_LOG_DEBUG("mapgen", "network: cannot clear the forest at ({}, {})", cell_x(c), cell_y(c));
            return false;
        }
    }
    if (path.terraform) {
        for (std::size_t i = 0; i < path.cells.size(); ++i) {
            const int c = path.cells[i];
            const bool on_bridge = std::ranges::any_of(
                path.bridges, [&](const Bridge& br) { return i > br.at && i <= br.at + br.cells(); });
            if (!on_bridge && !level_cell(c, level)) {
                culprits.assign(1, c);
                return false;
            }
        }
    }
    const auto bridge_at = [&](std::size_t i) { return std::ranges::find(path.bridges, i, &Bridge::at); };
    std::size_t a = 0;
    while (a + 1 < path.cells.size()) {
        if (const auto br = bridge_at(a); br != path.bridges.end()) {
            if (!build_bridge(path, *br, rail, culprits)) {
                return false;
            }
            a += br->cells();  // the last cell of the far ramp
            continue;
        }
        std::size_t b = a + 1;
        while (b < path.heads.size() && path.heads[b] == path.heads[a] && bridge_at(b) == path.bridges.end()) {
            ++b;
        }
        const int d = path.heads[a];
        const int steps = static_cast<int>(b - a);
        const editor::MapCell from{cell_x(path.cells[a]), cell_y(path.cells[a])};
        const editor::MapCell to{cell_x(path.cells[b]), cell_y(path.cells[b])};
        const sim::cmd::TrackDrag drag = editor::track_drag_command(tables, tool, false, from, to, level);
        auto fail = [&](const std::string& why) {
            culprits.assign(path.cells.begin() + static_cast<std::ptrdiff_t>(a + (a == 0 ? 1 : 0)),
                            path.cells.begin() + static_cast<std::ptrdiff_t>(b + 1));
            const editor::CellInfo& ci = info_[static_cast<Index>(path.cells[a])];
            OA4_LOG_DEBUG("mapgen",
                          "network: {} drag ({}, {}) dir {} steps {} level {}: {} [start {} L{} flat {} a={}]",
                          rail ? "rail" : "road", from.x, from.y, d, steps, level, why, editor::cell_kind_name(ci.kind),
                          ci.level, ci.flat, a);
            return false;
        };
        if (drag.dir != d || drag.steps != steps) {
            return fail(std::format("the tool reads dir {} steps {} instead", drag.dir, drag.steps));
        }
        const editor::Result r = doc_.execute(editor::SimCommand{drag});
        if (!r.ok()) {
            return fail(r.message);
        }
        a = b;
    }
    return true;
}

// Levels a sloped cell to the ground height of `level` with the terrain tool (the four corners, neighbours follow
// within the corner spread rule) and puts open ground on it. Flat cells are left alone.
bool Builder::level_cell(int c, int level) {
    const int x = cell_x(c);
    const int y = cell_y(c);
    if (editor::flat_cell(doc_.map(), x, y) && info_[static_cast<Index>(c)].kind != editor::CellKind::slope) {
        return true;
    }
    if (!editor::flat_cell(doc_.map(), x, y)) {
        for (const editor::terrain::GridPoint& p : editor::terrain::cell_corners(x, y)) {
            editor::TerrainEdit edit;
            edit.tool = "level";
            edit.x = p.x;
            edit.y = p.y;
            edit.radius = 0;
            edit.height = 4 * level;
            const editor::Result r = doc_.execute(edit);
            if (!r.ok()) {
                OA4_LOG_DEBUG("mapgen", "network: cannot level ({}, {}) corner ({}, {}) to {}: {}", x, y, p.x, p.y,
                              edit.height, r.message);
                return false;
            }
        }
    }
    const editor::SurfacePlan plan = editor::surface_commands(doc_.map(), x, y, editor::Surface::open_land, 0, {});
    bool ok = plan.ok();
    for (const editor::Command& cmd : plan.commands) {
        ok = ok && doc_.execute(cmd).ok();
    }
    if (!ok) {
        OA4_LOG_DEBUG("mapgen",
                      "network: cannot put open ground on the levelled cell ({}, {}): refusal {} kind {} flat {}", x, y,
                      static_cast<int>(plan.refusal), editor::cell_kind_name(plan.cell.kind), plan.cell.flat);
    }
    return ok;
}

// Ramp up, deck over the water, ramp down, all with the game's own tools: the slope tool at both ends (the far one
// joins the deck's end), the road bridge drag at level 4 between the two ramp tops (transport.md 3.8.2, 3.8.3).
bool Builder::build_bridge(const Path& path, const Bridge& br, bool rail, std::vector<int>& culprits) {
    const tr::TrackTool land_tool = rail ? tr::TrackTool::rail : tr::TrackTool::road;
    const tr::TrackTool deck_tool = rail ? tr::TrackTool::bridge_rail : tr::TrackTool::bridge_road;
    const tr::Tables& tables = doc_.network().tables;
    const std::size_t b = br.at;
    const std::size_t pre = static_cast<std::size_t>(br.pre);
    const std::size_t n = static_cast<std::size_t>(br.water);
    const std::size_t post = static_cast<std::size_t>(br.post);
    const int d = path.heads[b];
    const auto cell_at = [&](std::size_t i) { return editor::MapCell{cell_x(path.cells[i]), cell_y(path.cells[i])}; };
    const auto ramp = [&](int dir, editor::MapCell low_first, editor::MapCell top) {
        // The slope tool's cursor: the top cell for the variants rising in 1 and 7, the first cell for 3 and 5.
        return editor::slope_command(!rail, (dir + 1) / 2, false, (dir == 1 || dir == 7) ? top : low_first, 3, true);
    };
    auto fail = [&](const std::string& why) {
        culprits.assign(1, path.cells[b + 1]);
        OA4_LOG_DEBUG("mapgen", "network: bridge at ({}, {}) dir {} pre {} water {} post {}: {}", cell_at(b).x,
                      cell_at(b).y, d, br.pre, br.water, br.post, why);
        return false;
    };
    const auto run = [&](const char* what, tr::TrackTool tool, std::size_t from, std::size_t to) {
        const sim::cmd::TrackDrag drag = editor::track_drag_command(tables, tool, false, cell_at(from), cell_at(to), 4);
        if (drag.dir != d || drag.steps != static_cast<int>(to - from)) {
            return std::string(what) + std::format(": the tool reads dir {} steps {}", drag.dir, drag.steps);
        }
        const editor::Result r = doc_.execute(editor::SimCommand{drag});
        return r.ok() ? std::string{} : std::string(what) + ": " + r.message;
    };
    const std::size_t top1 = b + 4;                  // top cell of the up ramp
    const std::size_t shore1 = top1 + pre;           // last elevated land cell before the water
    const std::size_t last_water = shore1 + n;       // last deck cell
    const std::size_t top2 = last_water + post + 1;  // top cell of the down ramp
    for (std::size_t i = top1; i <= top2; ++i) {     // never build over an earlier piece (#459)
        if (doc_.map().track_sprite(cell_at(i).x, cell_at(i).y, 4) != tr::kNoSprite) {
            culprits.assign(1, path.cells[i]);
            return fail(std::format("level 4 is taken at ({}, {})", cell_at(i).x, cell_at(i).y));
        }
    }
    const editor::Result up = doc_.execute(editor::SimCommand{ramp(d, cell_at(b + 1), cell_at(top1))});
    if (!up.ok()) {
        return fail("ramp up: " + up.message);
    }
    if (pre > 0) {
        if (const std::string e = run("elevated track", land_tool, top1, shore1); !e.empty()) {
            return fail(e);
        }
    }
    if (const std::string e = run("deck", deck_tool, shore1, last_water); !e.empty()) {
        return fail(e);
    }
    if (post > 0) {
        if (const std::string e = run("elevated track", land_tool, last_water, top2); !e.empty()) {
            return fail(e);
        }
    } else if (const std::string e = run("deck end", deck_tool, last_water, top2); !e.empty()) {
        return fail(e);
    }
    const int d2 = (d + 4) & 7;
    const editor::Result down = doc_.execute(editor::SimCommand{ramp(d2, cell_at(top2 + 3), cell_at(top2))});
    if (!down.ok()) {
        return fail("ramp down: " + down.message);
    }
    OA4_LOG_DEBUG("mapgen",
                  "network: {} bridge at ({}, {}) dir {}: {} land + {} water + {} land cells between the ramps",
                  rail ? "rail" : "road", cell_at(b).x, cell_at(b).y, d, br.pre, br.water, br.post);
    return true;
}

// The finished line must be drivable: both pieces of every step have the side that faces the other (a vehicle may
// enter each of them along the step, forwards and backwards).
bool Builder::verify(const Path& path, bool rail, int level, std::vector<int>& bad) const {
    const tr::Tables& tables = doc_.network().tables;
    const int cls = rail ? tr::kClassRail : tr::kClassRoad;
    const auto piece_at = [&](int cell, int lv) { return doc_.map().track_sprite(cell_x(cell), cell_y(cell), lv); };
    const auto piece = [&](int cell) { return piece_at(cell, level); };
    for (std::size_t i = 0; i < path.heads.size(); ++i) {
        const bool in_bridge =
            std::ranges::any_of(path.bridges, [&](const Bridge& br) { return i >= br.at && i <= br.at + br.cells(); });
        if (in_bridge) {
            continue;  // ramps and deck are the slope and bridge tools' pieces, checked below
        }
        const std::uint8_t into = piece(path.cells[i + 1]);
        const std::uint8_t from = piece(path.cells[i]);
        if (into == tr::kNoSprite || from == tr::kNoSprite) {
            OA4_LOG_DEBUG("mapgen", "network: step {} of {}: no piece at ({}, {}) or ({}, {}) level {}", i,
                          path.heads.size(), cell_x(path.cells[i]), cell_y(path.cells[i]), cell_x(path.cells[i + 1]),
                          cell_y(path.cells[i + 1]), level);
            if (into == tr::kNoSprite) {
                bad.push_back(path.cells[i + 1]);
            }
            if (from == tr::kNoSprite) {
                bad.push_back(path.cells[i]);
            }
            return false;
        }
        const int forward = tr::route_next(tables, cls, into, path.heads[i]);
        const int back = tr::route_next(tables, cls, from, (path.heads[i] + 4) & 7);
        if (forward == -1 || back == -1) {
            OA4_LOG_DEBUG("mapgen", "network: step {} of {} ({}, {}) heading {}: pieces {:#x} -> {:#x}, fwd {} back {}",
                          i, path.heads.size(), cell_x(path.cells[i]), cell_y(path.cells[i]), path.heads[i], from, into,
                          forward, back);
            for (const Bridge& br : path.bridges) {
                OA4_LOG_DEBUG("mapgen", "network:   bridge at index {} (cell {}, {}) cells {}", br.at,
                              cell_x(path.cells[br.at]), cell_y(path.cells[br.at]), br.cells());
            }
            bad.push_back(path.cells[i]);
            bad.push_back(path.cells[i + 1]);
            return false;
        }
    }
    // Bridges: every cell from the first ramp cell to the landing holds a piece of this class: the ramps on the ground
    // level (their top cells may carry the slope's piece there), the elevated line and the deck on level 4. A later
    // build must not have overwritten one (#459).
    for (const Bridge& br : path.bridges) {
        const std::size_t top1 = br.at + 4;
        const std::size_t top2 = br.at + br.cells() - 3;
        for (std::size_t i = br.at + 1; i <= br.at + br.cells(); ++i) {
            const bool deck = i > top1 && i < top2;
            const std::uint8_t high = piece_at(path.cells[i], 4);
            const std::uint8_t p =
                (deck || ((i == top1 || i == top2) && high != tr::kNoSprite)) ? high : piece_at(path.cells[i], level);
            const bool ok =
                p != tr::kNoSprite && (p != high || tr::route_next(tables, cls, p, path.heads[br.at]) != -1);
            if (!ok) {
                OA4_LOG_DEBUG("mapgen", "network: bridge cell {} ({}, {}) holds piece {:#x} (level 4: {:#x})", i,
                              cell_x(path.cells[i]), cell_y(path.cells[i]), p, high);
                bad.push_back(path.cells[i]);
                return false;
            }
        }
    }
    return true;
}

// One link: route, build in one transaction, verify; on a refusal avoid the culprit cells and try again.
bool Builder::link(bool rail, int level, unsigned from, unsigned to, const std::vector<std::uint8_t>& goals,
                   const std::vector<int>& own, const LineEnds& ends, const std::vector<int>& first) {
    OA4_LOG_SCOPE("mapgen::network::link", "{} {} -> {} level {}", rail ? "rail" : "road", from, to, level);
    const int aim = town_cell(to);
    for (int hub_try = 0; hub_try < (own.empty() && first.empty() ? kHubTries : 1); ++hub_try) {
        for (int attempt = 0; attempt < kBuildAttempts; ++attempt) {
            if (!room()) {
                OA4_LOG_WARN("mapgen", "network: catalogue budget reached, no more links");
                return false;
            }
            std::vector<int> starts = own;
            if (!first.empty()) {
                starts = first;
            } else if (own.empty()) {
                const std::vector<int> hub_cells = hubs(from, level);
                if (static_cast<int>(hub_cells.size()) <= hub_try) {
                    break;
                }
                starts.push_back(hub_cells[static_cast<Index>(hub_try)]);
            }
            std::optional<Path> path = route(rail, level, starts, goals, aim, ends);
            if (!path && !terra_) {  // no flat way: allow gentle slopes, levelled when the line is built
                terra_ = true;
                path = route(rail, level, starts, goals, aim, ends);
                terra_ = false;
            }
            if (!path) {
                OA4_LOG_DEBUG("mapgen", "network: no route {} -> {} from start {}", from, to, hub_try);
                break;
            }
            const int start = path->cells.front();
            if (!ends.pre.empty() || !ends.post.empty()) {  // the station rows are part of the line
                const std::size_t shift = ends.pre.size();
                std::vector<int> cells = ends.pre;
                cells.insert(cells.end(), path->cells.begin(), path->cells.end());
                cells.insert(cells.end(), ends.post.begin(), ends.post.end());
                std::vector<int> heads(ends.pre.size(), ends.pre_heading);
                heads.insert(heads.end(), path->heads.begin(), path->heads.end());
                heads.insert(heads.end(), ends.post.size(), ends.post_heading);
                path->cells = std::move(cells);
                path->heads = std::move(heads);
                for (Bridge& br : path->bridges) {
                    br.at += shift;
                }
            }
            doc_.begin_bulk("network link");
            std::vector<int> culprits;
            bool built = build(*path, rail, level, culprits);
            if (built && path->terraform) {  // the terrain tool leaves soil on slopes that renders black
                repair_black_cells(doc_);
            }
            std::vector<int> bad;
            if (built && verify(*path, rail, level, bad)) {
                doc_.commit();
                if (path->terraform) {  // the neighbours of levelled cells moved too
                    std::vector<int> all(kGridCells);
                    for (std::size_t i = 0; i < kGridCells; ++i) {
                        all[i] = static_cast<int>(i);
                    }
                    refresh(all);
                } else {
                    refresh(path->cells);
                }
                auto& list = rail ? rail_cells_ : road_cells_;
                list.insert(list.end(), path->cells.begin(), path->cells.end());
                (rail ? report_.rail_cells : report_.road_cells) += static_cast<unsigned>(path->cells.size());
                NetworkLink built_link{
                    .from = from, .to = to, .rail = rail, .cells = static_cast<unsigned>(path->cells.size())};
                for (const int c : path->cells) {
                    built_link.path.emplace_back(cell_x(c), cell_y(c));
                }
                report_.links.push_back(std::move(built_link));
                OA4_LOG_INFO("mapgen", "network: {} link {} -> {} built, {} cells", rail ? "rail" : "road", from, to,
                             path->cells.size());
                return true;
            }
            doc_.rollback();
            if (built) {  // the tools accepted it but the pieces do not form a drivable line: avoid the corners
                for (std::size_t i = 1; i + 1 < path->cells.size(); ++i) {
                    if (path->heads[i] != path->heads[i - 1]) {
                        culprits.push_back(path->cells[i]);
                    }
                }
                culprits.push_back(path->cells.back());
                culprits.insert(culprits.end(), bad.begin(), bad.end());
                OA4_LOG_DEBUG("mapgen", "network: {} line {} -> {} is not drivable, trying around its corners",
                              rail ? "rail" : "road", from, to);
            }
            if (culprits.empty()) {
                break;
            }
            for (const int c : culprits) {
                if (c != start) {
                    avoid_[static_cast<Index>(c)] = 1;
                }
            }
        }
    }
    return false;
}

void Builder::connect_group(const Group& g) {
    OA4_LOG_SCOPE("mapgen::network::connect_group", "level {} towns {}", g.level, g.towns.size());
    const std::size_t n = g.towns.size();
    // Kruskal over the towns: the shortest pair first, a road for every pair of different components. A pair that no
    // road can join (water, hills, a refusal) is skipped; the next pair may reach the same component another way.
    struct Edge {
        long long d = 0;
        std::size_t a = 0;
        std::size_t b = 0;
    };
    std::vector<Edge> edges;
    for (std::size_t a = 0; a < n; ++a) {
        for (std::size_t b = a + 1; b < n; ++b) {
            edges.push_back({.d = pixel_distance2(town_cell(g.towns[a]), town_cell(g.towns[b])), .a = a, .b = b});
        }
    }
    std::ranges::sort(edges,
                      [](const Edge& l, const Edge& r) { return std::tie(l.d, l.a, l.b) < std::tie(r.d, r.a, r.b); });
    std::vector<std::size_t> comp(n);
    std::vector<std::vector<int>> straights(n);  // road cells of a component that take a side road, by component
    for (std::size_t i = 0; i < n; ++i) {
        comp[i] = i;
        straights[i] = street_cells_[g.towns[i]];
    }
    const auto live = [&](const std::vector<int>& cells) {
        std::vector<int> out;
        for (const int c : cells) {
            const std::uint8_t p = doc_.map().track_sprite(cell_x(c), cell_y(c), g.level);
            if ((p == kRoadStraightA || p == kRoadStraightB) && std::ranges::find(out, c) == out.end()) {
                out.push_back(c);
            }
        }
        return out;
    };
    for (const Edge& e : edges) {
        if (comp[e.a] == comp[e.b]) {
            continue;
        }
        const std::vector<int> own = live(straights[comp[e.a]]);
        std::vector<int> goal_cells = live(straights[comp[e.b]]);
        if (goal_cells.empty()) {
            const std::vector<int> ends = hubs(g.towns[e.b], g.level);
            if (ends.empty()) {
                continue;
            }
            goal_cells.push_back(ends.front());
        }
        std::vector<std::uint8_t> goals(kGridCells, 0);
        for (const int c : goal_cells) {
            goals[static_cast<Index>(c)] = 1;
        }
        const std::size_t before = road_cells_.size();
        if (!link(false, g.level, g.towns[e.a], g.towns[e.b], goals, own)) {
            continue;
        }
        const std::size_t ca = comp[e.a];
        const std::size_t cb = comp[e.b];
        auto& merged = straights[ca];
        merged.insert(merged.end(), straights[cb].begin(), straights[cb].end());
        merged.insert(merged.end(), road_cells_.begin() + static_cast<std::ptrdiff_t>(before), road_cells_.end());
        straights[cb].clear();
        for (std::size_t i = 0; i < n; ++i) {
            if (comp[i] == cb) {
                comp[i] = ca;
            }
        }
    }
    std::size_t components = 0;
    for (std::size_t i = 0; i < n; ++i) {
        components += comp[i] == i ? 1U : 0U;
        const bool alone = std::ranges::count(comp, comp[i]) == 1;
        connected_[g.towns[i]] = alone ? 0 : 1;
        comp_id_[g.towns[i]] = comp[i];
        report_.towns_connected += alone ? 0U : 1U;
    }
    if (components > 1) {
        report_.links_dropped += static_cast<unsigned>(components - 1);
        OA4_LOG_WARN("mapgen",
                     "network: level {}: the roads leave {} separate groups of towns (water, hills or refused)",
                     g.level, components);
    }
}

// A station or bus stop for a town: the first cell near it that the station tool accepts.
void Builder::place_stations(const std::vector<int>& cells, unsigned town, bool bus, int level, int reach) {
    const int centre = town_cell(town);
    std::vector<int> near;
    const long long limit = static_cast<long long>(kStationRadius) * 32 * reach;
    for (const int c : cells) {
        if (pixel_distance2(c, centre) <= limit * limit && std::ranges::find(near, c) == near.end()) {
            near.push_back(c);
        }
    }
    std::ranges::sort(near, [&](int a, int b) {
        const bool pa = in_plaza(town, a);
        const bool pb = in_plaza(town, b);
        if (pa != pb) {
            return pa;
        }
        const long long da = pixel_distance2(a, centre);
        const long long db = pixel_distance2(b, centre);
        return da != db ? da < db : a < b;
    });
    if (near.size() > 160) {  // the first ones nearly always work; the rest is the fallback of a hemmed-in town
        near.resize(160);
    }
    // A city gets the large station first (types 4..7), every other town the small one (0..3).
    const std::array<int, 2> types =
        (!bus && towns_[town].size_class == 2) ? std::array<int, 2>{4, 0} : std::array<int, 2>{0, 4};
    for (const int c : near) {
        for (const int type : types) {
            if (bus && type == 4) {
                continue;
            }
            const std::optional<sim::cmd::StationTool> cmd =
                editor::auto_station_command(doc_, bus, type, {cell_x(c), cell_y(c)}, level, false);
            if (!cmd) {
                continue;
            }
            const editor::Result r = doc_.execute(editor::SimCommand{*cmd});
            if (r.ok()) {
                ++(bus ? report_.bus_stops : report_.stations);
                OA4_LOG_INFO("mapgen", "network: {} for town {} at ({}, {}) type {}", bus ? "bus stop" : "station",
                             town, cell_x(c), cell_y(c), cmd->type);
                return;
            }
            OA4_LOG_DEBUG("mapgen", "network: {} at ({}, {}) refused: {}", bus ? "bus stop" : "station", cell_x(c),
                          cell_y(c), r.message);
        }
    }
    if (reach == 1) {  // nothing fits near the middle: look twice as far out before giving up
        const unsigned before = bus ? report_.bus_stops : report_.stations;
        place_stations(cells, town, bus, level, 2);
        if ((bus ? report_.bus_stops : report_.stations) > before) {
            return;
        }
        --report_.stations_missing;  // the nested call counted the failure once; this call counts it below
    }
    ++report_.stations_missing;
    OA4_LOG_WARN("mapgen", "network: no room for a {} in town {}", bus ? "bus stop" : "station", town);
}

// Where a rail station fits at `town`: free flat 5 x 2 slabs near it (plaza first, then nearest), each in the four
// orientations, accepted by the station tool itself (a dry run that lays the missing straight rails, #456). The line
// meets the track row at its last cell and leaves along the row.
std::vector<Site> Builder::station_sites(unsigned town, int level) {
    const tr::Tables& tables = doc_.network().tables;
    constexpr std::array<int, 4> row_dir{3, 5, 5, 3};
    constexpr std::array<int, 4> track_dir{1, 7, 3, 5};
    const int centre = town_cell(town);
    const long long limit = static_cast<long long>(kStationRadius) * 32;
    struct Cand {
        int cell = 0;
        int type = 0;
        bool plaza = false;
        long long d = 0;
    };
    std::vector<Cand> cands;
    const bool city = towns_[town].size_class == 2;
    for (int c = 0; c < static_cast<int>(kGridCells); ++c) {
        const long long d = pixel_distance2(c, centre);
        if (d > limit * limit || !passable(c, level)) {
            continue;
        }
        for (int o = 0; o < 4; ++o) {
            cands.push_back({.cell = c, .type = (city ? 4 : 0) + o, .plaza = in_plaza(town, c), .d = d});
            if (city) {
                cands.push_back({.cell = c, .type = o, .plaza = in_plaza(town, c), .d = d + limit * limit});
            }
        }
    }
    std::ranges::sort(cands, [](const Cand& l, const Cand& r) {
        return std::tie(r.plaza, l.d, l.cell, l.type) < std::tie(l.plaza, r.d, r.cell, r.type);
    });
    std::vector<Site> out;
    const auto refuse = [&](const std::string& why) { ++site_refusals_[why]; };
    for (const Cand& cand : cands) {
        if (out.size() >= 6) {
            break;
        }
        const int o = cand.type & 3;
        const int a = row_dir[static_cast<Index>(o)];
        const int c = track_dir[static_cast<Index>(o)];
        const int cx = cell_x(cand.cell);
        const int cy = cell_y(cand.cell);
        Site site;
        site.cursor = {cx, cy};
        site.type = cand.type;
        bool ok = true;
        std::string why;
        tr::Cell track = tr::neighbour(tables, cx, cy, c);
        tr::Cell build{cx, cy};
        for (int j = 0; j < 5 && ok; ++j) {
            for (const tr::Cell& t : {build, track}) {
                if (!tr::MapLayers::inside(t.x, t.y) || !box_.contains(t.x, t.y)) {
                    ok = false;
                    why = "off the map";
                    break;
                }
                const int i = idx(t.x, t.y);
                const editor::CellInfo& ci = info_[static_cast<Index>(i)];
                if (!passable(i, level) || !start_ok(ci)) {
                    ok = false;
                    why = ci.kind == editor::CellKind::water ? "water"
                          : !ci.flat                         ? "slope"
                          : ci.level != level                ? "other level"
                          : ci.track                         ? "track"
                                                             : "building or blocked";
                    break;
                }
                site.cells.push_back(i);
            }
            build = tr::neighbour(tables, build.x, build.y, a);
            track = tr::neighbour(tables, track.x, track.y, a);
        }
        if (!ok) {
            refuse(why);
            continue;
        }
        sim::cmd::StationTool cmd = editor::station_command(false, cand.type, false, site.cursor, level);
        cmd.rails = 1;
        const editor::Result r = doc_.try_command(editor::SimCommand{cmd}).result;
        if (!r.ok()) {
            refuse("tool: " + r.message);
            continue;
        }
        // The track row is cells[1], [3], ... (build row first in each pair); the line meets its last cell j = 4 and
        // leaves along the row (the station tool's rail drag ends there; at j = 0 it would not merge with the line's
        // end piece), so the cell beyond must be free.
        const int end = site.cells[9];
        const int beyond = nb_[static_cast<Index>(end)][static_cast<Index>(a)];
        if (beyond == kNone || !passable(beyond, level)) {
            refuse("no way out of the track row");
            continue;
        }
        site.end = end;
        site.outward = a;
        out.push_back(std::move(site));
    }
    if (out.empty()) {
        OA4_LOG_WARN("mapgen", "network: no site for a rail station in town {}", town);
    }
    return out;
}

// A rail line between the stations of towns `a` and `b`: both stations are laid out first, the line is routed from
// the end of one straight track row to the end of the other, so the pieces meet along the row (#456).
bool Builder::station_line(const Group& g, unsigned a, unsigned b) {
    const std::vector<Site> sa = station_sites(a, g.level);
    const std::vector<Site> sb = station_sites(b, g.level);
    for (const Site& s1 : sa) {
        for (const Site& s2 : sb) {
            if (std::ranges::any_of(s2.cells,
                                    [&](int c) { return std::ranges::find(s1.cells, c) != s1.cells.end(); })) {
                continue;
            }
            const std::vector<std::uint8_t> saved = avoid_;
            for (const Site* s : {&s1, &s2}) {
                for (const int c : s->cells) {
                    avoid_[static_cast<Index>(c)] = 1;  // the goal cell is entered along its heading regardless
                }
            }
            std::vector<std::uint8_t> goals(kGridCells, 0);
            goals[static_cast<Index>(s2.end)] = 1;
            LineEnds ends{.start_heading = s1.outward, .goal_heading = (s2.outward + 4) & 7};
            for (std::size_t j = 0; j < 4; ++j) {  // track row cells j = 0..3 of each station (cells[2 j + 1])
                ends.pre.push_back(s1.cells[2 * j + 1]);
                ends.post.insert(ends.post.begin(), s2.cells[2 * j + 1]);
            }
            ends.pre_heading = s1.outward;
            ends.post_heading = (s2.outward + 4) & 7;
            OA4_LOG_TRACE("mapgen",
                          "network: station pair town {} cursor ({}, {}) type {} end ({}, {}) out {}; town {} cursor "
                          "({}, {}) type {} end ({}, {}) out {}",
                          a, s1.cursor.x, s1.cursor.y, s1.type, cell_x(s1.end), cell_y(s1.end), s1.outward, b,
                          s2.cursor.x, s2.cursor.y, s2.type, cell_x(s2.end), cell_y(s2.end), s2.outward);
            const NetworkReport saved_report = report_;
            const std::vector<int> saved_rail = rail_cells_;
            const bool built = link(true, g.level, a, b, goals, {}, ends, {s1.end});
            avoid_ = saved;
            if (!built) {
                continue;
            }
            int steps = 1;  // history entries of this attempt: the line, then the stations
            bool all_placed = true;
            for (const auto& [town, s] : {std::pair{a, &s1}, std::pair{b, &s2}}) {
                sim::cmd::StationTool cmd = editor::station_command(false, s->type, false, s->cursor, g.level);
                cmd.rails = 1;
                const editor::Result r = doc_.execute(editor::SimCommand{cmd});
                if (r.ok()) {
                    ++report_.stations;
                    ++steps;
                    OA4_LOG_INFO("mapgen", "network: station for town {} at ({}, {}) type {}", town, s->cursor.x,
                                 s->cursor.y, s->type);
                } else {
                    all_placed = false;
                    OA4_LOG_WARN("mapgen", "network: no room for a station in town {}: {}", town, r.message);
                    break;
                }
            }
            if (all_placed) {
                return true;
            }
            // A station found no room after all (the line or the first station took it): take the attempt back, the
            // next site pair is tried.
            for (int k = 0; k < steps; ++k) {
                (void)doc_.undo();
            }
            report_ = saved_report;
            rail_cells_ = saved_rail;
            std::vector<int> all(kGridCells);
            for (std::size_t k = 0; k < kGridCells; ++k) {
                all[k] = static_cast<int>(k);
            }
            refresh(all);
        }
    }
    return false;
}

// Second choice: the line starts at a hub of `a` and ends at the track row of a station site of `b`, so `b` is sure to
// get its station; the station of `a` is placed on the line afterwards.
bool Builder::hub_station_line(const Group& g, unsigned a, unsigned b) {
    for (const Site& s2 : station_sites(b, g.level)) {
        const std::vector<std::uint8_t> saved = avoid_;
        for (const int c : s2.cells) {
            avoid_[static_cast<Index>(c)] = 1;
        }
        std::vector<std::uint8_t> goals(kGridCells, 0);
        goals[static_cast<Index>(s2.end)] = 1;
        LineEnds ends{.goal_heading = (s2.outward + 4) & 7};
        for (std::size_t j = 0; j < 4; ++j) {
            ends.post.insert(ends.post.begin(), s2.cells[2 * j + 1]);
        }
        ends.post_heading = (s2.outward + 4) & 7;
        const NetworkReport saved_report = report_;
        const std::vector<int> saved_rail = rail_cells_;
        const bool built = link(true, g.level, a, b, goals, {}, ends);
        avoid_ = saved;
        if (!built) {
            continue;
        }
        int steps = 1;  // history entries of this attempt: the line, then the stations
        sim::cmd::StationTool cmd = editor::station_command(false, s2.type, false, s2.cursor, g.level);
        cmd.rails = 1;
        bool placed = false;
        if (doc_.execute(editor::SimCommand{cmd}).ok()) {
            ++report_.stations;
            ++steps;
            const unsigned before = report_.stations;
            place_stations(rail_cells_, a, false, g.level);
            placed = report_.stations > before;
            steps += placed ? 1 : 0;
        }
        if (placed) {
            return true;
        }
        // No room for a station at `a` along this line: take the whole attempt back, the caller tries another pair.
        OA4_LOG_DEBUG("mapgen", "network: line {} -> {} left no room for a station, undone", a, b);
        for (int k = 0; k < steps; ++k) {
            (void)doc_.undo();
        }
        report_ = saved_report;
        rail_cells_ = saved_rail;
        std::vector<int> all(kGridCells);
        for (std::size_t k = 0; k < kGridCells; ++k) {
            all[k] = static_cast<int>(k);
        }
        refresh(all);
        return false;
    }
    return false;
}

// The starting rail line: from the best town to the nearest other town of the group, on cells the roads left free.
void Builder::rail_line(const Group& g) {
    // The best town that has a road to another town, and the towns on the same road tree.
    const auto first = std::ranges::find_if(g.towns, [&](unsigned t) { return connected_[t] != 0; });
    if (first == g.towns.end()) {
        return;
    }
    const unsigned best = *first;
    std::vector<unsigned> others;
    for (const unsigned t : g.towns) {
        if (t != best && connected_[t] != 0 && comp_id_[t] == comp_id_[best]) {
            others.push_back(t);
        }
    }
    std::ranges::sort(others, [&](unsigned a, unsigned b) {
        const long long da = pixel_distance2(town_cell(a), town_cell(best));
        const long long db = pixel_distance2(town_cell(b), town_cell(best));
        return da != db ? da < db : a < b;
    });
    if (others.size() > 6) {
        others.resize(6);
    }
    for (const unsigned other : others) {  // stations first: the line runs between their track rows (#456)
        if (station_line(g, best, other)) {
            return;
        }
    }
    // The best town may be shut in (a city between water and hills): the line may join any two towns of the tree.
    for (std::size_t i = 0; i < others.size(); ++i) {
        for (std::size_t j = i + 1; j < others.size(); ++j) {
            if (station_line(g, others[i], others[j])) {
                return;
            }
        }
    }
    for (const unsigned other : others) {
        if (hub_station_line(g, best, other) || hub_station_line(g, other, best)) {
            return;
        }
    }
    for (const unsigned other :
         others) {  // fallback: any hub cells, stations on the line afterwards (may find no room)
        const std::vector<int> ends = hubs(other, g.level);
        if (ends.empty()) {
            continue;
        }
        std::vector<std::uint8_t> goals(kGridCells, 0);
        goals[static_cast<Index>(ends.front())] = 1;
        if (link(true, g.level, best, other, goals, {})) {
            place_stations(rail_cells_, best, false, g.level);
            place_stations(rail_cells_, other, false, g.level);
            return;
        }
        ++report_.links_dropped;
        OA4_LOG_WARN("mapgen", "network: rail line {} -> {} could not be built", best, other);
    }
}

// The street grid of a city (#449): the lattice cells the towns stage left open, as straight drags of the road tool.
// Verticals first, then horizontals, which cross them (the game combines the pieces to junctions). A run the tool
// refuses is rolled back and skipped; the others stay.
void Builder::lay_streets(unsigned town) {
    const std::vector<int>& streets = towns_[town].streets;
    if (streets.empty()) {
        return;
    }
    OA4_LOG_SCOPE("mapgen::network::lay_streets", "town {} cells {}", town, streets.size());
    const tr::Tables& tables = doc_.network().tables;
    const int level = info_[static_cast<Index>(town_cell(town))].level;
    std::vector<std::uint8_t> open(kGridCells, 0);
    for (const int c : streets) {
        const editor::CellInfo& ci = info_[static_cast<Index>(c)];
        open[static_cast<Index>(c)] =
            (ci.kind == editor::CellKind::open_land && ci.flat && ci.level == level && !ci.track &&
             box_.contains(cell_x(c), cell_y(c)) && cell_x(c) >= kEdgeMargin && cell_x(c) < kGridSize - kEdgeMargin &&
             cell_y(c) >= 2 * level + 2 && cell_y(c) < kGridSize - kEdgeMargin - 2)
                ? 1
                : 0;
    }
    std::vector<int> laid;
    // Streets run along the cell axes (the road's straight directions): u counts cells along heading 5, v along 3.
    std::map<std::pair<int, int>, int> by_key;  // (fixed coordinate, running coordinate) -> cell, per direction
    const auto run_of = [&](bool along_u) {
        by_key.clear();
        for (const int c : streets) {
            if (open[static_cast<Index>(c)] != 0) {
                const int u = iso_u(cell_x(c), cell_y(c));
                const int v = iso_v(cell_x(c), cell_y(c));
                by_key[along_u ? std::pair{v, u} : std::pair{u, v}] = c;
            }
        }
        for (auto it = by_key.begin(); it != by_key.end();) {
            std::vector<int> cells{it->second};
            auto last = it++;
            while (it != by_key.end() && it->first.first == last->first.first &&
                   it->first.second == last->first.second + 1) {
                cells.push_back(it->second);
                last = it++;
            }
            if (cells.size() < 3 || !room()) {
                continue;
            }
            const int first = cells.front();
            const int end = cells.back();
            const editor::MapCell from{cell_x(first), cell_y(first)};
            const editor::MapCell to{cell_x(end), cell_y(end)};
            const sim::cmd::TrackDrag drag =
                editor::track_drag_command(tables, tr::TrackTool::road, false, from, to, level);
            if (drag.steps != static_cast<int>(cells.size()) - 1) {
                OA4_LOG_DEBUG("mapgen", "streets: run ({}, {})-({}, {}) read as {} steps dir {}", from.x, from.y, to.x,
                              to.y, drag.steps, drag.dir);
                continue;
            }
            doc_.begin_bulk("city street");
            const editor::Result r = doc_.execute(editor::SimCommand{drag});
            if (!r.ok()) {
                doc_.rollback();
                OA4_LOG_DEBUG("mapgen", "streets: run ({}, {})-({}, {}) refused: {}", from.x, from.y, to.x, to.y,
                              r.message);
                continue;
            }
            doc_.commit();
            laid.insert(laid.end(), cells.begin(), cells.end());
        }
    };
    run_of(true);
    run_of(false);
    refresh(laid);
    std::ranges::sort(laid);
    laid.erase(std::ranges::unique(laid).begin(), laid.end());
    street_cells_[town] = laid;
    road_cells_.insert(road_cells_.end(), laid.begin(), laid.end());
    report_.road_cells += static_cast<unsigned>(laid.size());
    report_.street_cells += static_cast<unsigned>(laid.size());
    OA4_LOG_INFO("mapgen", "network: street grid of town {}: {} road cells", town, laid.size());
}

NetworkReport Builder::run() {
    street_cells_.assign(towns_.size(), {});
    for (unsigned t = 0; t < towns_.size(); ++t) {
        lay_streets(t);
    }
    std::vector<Group> groups;
    for (unsigned t = 0; t < towns_.size(); ++t) {
        const int level = info_[static_cast<Index>(town_cell(t))].level;
        auto it = std::ranges::find(groups, level, &Group::level);
        if (it == groups.end()) {
            groups.push_back({.level = level, .towns = {}});
            it = groups.end() - 1;
        }
        it->towns.push_back(t);
    }
    for (const Group& g : groups) {
        unsigned free_cells = 0;
        for (int i = 0; i < static_cast<int>(kGridCells); ++i) {
            free_cells += passable(i, g.level) ? 1U : 0U;
        }
        if (log::module("netdump").enabled(log::Level::trace) && g.towns.size() > 1) {
            for (int y = 0; y < kGridSize; ++y) {
                std::string row;
                for (int x = 0; x < kGridSize; ++x) {
                    const auto& c = info_[static_cast<Index>(idx(x, y))];
                    char ch = passable(idx(x, y), g.level) ? '.'
                                                           : (c.kind == editor::CellKind::water
                                                                  ? '~'
                                                                  : (c.flat ? (c.level == g.level ? 'o' : 'L') : '/'));
                    row.push_back(ch);
                }
                OA4_LOG_TRACE("netdump", "{:3} {}", y, row);
            }
        }
        OA4_LOG_DEBUG("mapgen", "network: level {}: {} towns, {} cells a line may use", g.level, g.towns.size(),
                      free_cells);
        if (g.towns.size() < 2) {
            OA4_LOG_INFO("mapgen", "network: town {} is alone on level {}, not connected", g.towns.front(), g.level);
            continue;
        }
        connect_group(g);
    }
    for (const Group& g : groups) {
        if (g.towns.size() >= 2 && room()) {
            rail_line(g);
            if (report_.stations > 0) {
                break;  // one starting line
            }
        }
    }
    // A bus stop in every town the roads reach.
    for (const Group& g : groups) {
        for (const unsigned t : g.towns) {
            if (connected_[t] != 0) {
                place_stations(road_cells_, t, true, g.level);
            }
        }
    }
    for (const auto& [why, n] : site_refusals_) {
        OA4_LOG_INFO("mapgen", "network: station site refused {} x: {}", n, why);
    }
    const editor::CatalogueUsage u = editor::catalogue_usage(doc_.map());
    report_.db_used = u.db_used;
    report_.dr_used = u.dr_used;
    return report_;
}

}  // namespace

NetworkReport apply_network(editor::Document& doc, const Params& params, std::uint64_t seed,
                            const std::vector<TownSite>& towns) {
    OA4_LOG_SCOPE("mapgen::apply_network", "seed={} towns={}", seed, towns.size());
    NetworkReport empty;
    if (towns.size() < 2) {
        OA4_LOG_INFO("mapgen", "network: {} town(s), nothing to connect", towns.size());
        return empty;
    }
    Builder builder(doc, towns, extent_box(params.extent));
    builder.fill_water_distance();
    if (!builder.geometry_usable()) {
        OA4_LOG_WARN("mapgen",
                     "network: the transport tables have no cell directions (no game EXE loaded), no network");
        return empty;
    }
    NetworkReport report = builder.run();
    OA4_LOG_INFO("mapgen", "network: connected {} of {} towns, {} road cells, {} rail cells", report.towns_connected,
                 towns.size(), report.road_cells, report.rail_cells);
    return report;
}

}  // namespace oa4::mapgen
