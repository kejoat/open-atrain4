#include "oa4/mapgen/network.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <optional>
#include <queue>
#include <tuple>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/ground.hpp"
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
constexpr int kHubRadius = 9;      // a town's end cells lie within this many cells of its centre
constexpr int kHubTries = 3;       // end cells tried per link
constexpr int kBuildAttempts = 6;  // route + build attempts per end cell, refused cells are avoided afterwards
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

struct Path {
    std::vector<int> cells{};  // from the start to the goal, both included
    std::vector<int> heads{};  // heads[i] = heading of the step cells[i] -> cells[i + 1]
};

struct Group {  // the towns of one ground level, networked on their own
    int level = 3;
    std::vector<unsigned> towns{};
};

class Builder {
public:
    Builder(editor::Document& doc, const std::vector<TownSite>& towns, const Box& box)
        : doc_(doc), towns_(towns), box_(box), info_(kGridCells), avoid_(kGridCells, 0), nb_(kGridCells) {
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
    NetworkReport report_{};
    std::vector<std::uint8_t> connected_ = std::vector<std::uint8_t>(64, 0);  // by town: on a road of 2+ towns
    std::vector<std::size_t> comp_id_ = std::vector<std::size_t>(64, 0);      // by town: its road component
    std::vector<int> road_cells_{};                                           // every cell of a built road
    std::vector<int> rail_cells_{};

    [[nodiscard]] int town_cell(unsigned t) const { return idx(towns_[t].x, towns_[t].y); }

    [[nodiscard]] bool passable(int i, int level) const {
        const int x = cell_x(i);
        const int y = cell_y(i);
        const editor::CellInfo& c = info_[static_cast<Index>(i)];
        return land_kind(c.kind) && c.flat && c.level == level && !c.track && !c.underground && !c.elevated &&
               avoid_[static_cast<Index>(i)] == 0 && x >= kEdgeMargin && x < kGridSize - kEdgeMargin &&
               y >= 2 * level + 2 && y < kGridSize - kEdgeMargin - 2;
    }

    void refresh(const std::vector<int>& cells) {
        for (const int i : cells) {
            info_[static_cast<Index>(i)] = editor::describe_cell(doc_.map(), cell_x(i), cell_y(i));
        }
    }

    [[nodiscard]] std::vector<int> hubs(unsigned town, int level) const;
    [[nodiscard]] std::optional<Path> route(bool rail, int level, const std::vector<int>& starts,
                                            const std::vector<std::uint8_t>& goals, int aim) const;
    [[nodiscard]] bool build(const Path& path, bool rail, int level, std::vector<int>& culprits);
    [[nodiscard]] bool verify(const Path& path, bool rail, int level) const;
    bool link(bool rail, int level, unsigned from, unsigned to, const std::vector<std::uint8_t>& goals,
              const std::vector<int>& own);
    void connect_group(const Group& g);
    void rail_line(const Group& g);
    void place_stations(const std::vector<int>& cells, unsigned town, bool bus, int level);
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
            if (passable(idx(x, y), level)) {
                out.push_back(idx(x, y));
            }
        }
    }
    std::ranges::sort(out, [&](int a, int b) {
        const long long da = pixel_distance2(a, c);
        const long long db = pixel_distance2(b, c);
        return da != db ? da < db : a < b;
    });
    return out;
}

// A* over (cell, heading). Rail turns by 45 degrees, road by 90 degrees (the game's pieces); the start may leave in any
// heading. A goal cell ends the route (it is entered, never crossed). Integer costs, ties broken by node number.
std::optional<Path> Builder::route(bool rail, int level, const std::vector<int>& starts,
                                   const std::vector<std::uint8_t>& goals, int aim) const {
    constexpr int kInf = 1 << 28;
    const auto node = [](int cell, int heading) { return cell * 8 + heading; };
    std::vector<int> cost(kGridCells * 8, kInf);
    std::vector<int> parent(kGridCells * 8, kNone);
    using Entry = std::tuple<int, int, int>;  // f, g, node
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
        if (is_start[static_cast<Index>(cell)] == 0 && goals[static_cast<Index>(cell)] != 0) {
            goal_node = n;
            break;
        }
        const std::array<int, 3> turns = rail ? std::array<int, 3>{0, 1, 7} : std::array<int, 3>{0, 2, 6};
        for (const int turn : turns) {
            const int h2 = (heading + turn) & 7;
            const int next = nb_[static_cast<Index>(cell)][static_cast<Index>(h2)];
            if (next == kNone) {
                continue;
            }
            const bool is_goal = goals[static_cast<Index>(next)] != 0;
            if (!is_goal && !passable(next, level)) {
                continue;
            }
            int g2 = g + step_cost(h2) + (turn != 0 ? kTurnPenalty : 0);
            if (!is_goal) {
                g2 += cell_cost(info_[static_cast<Index>(next)].kind);
            }
            const int n2 = node(next, h2);
            if (g2 < cost[static_cast<Index>(n2)]) {
                cost[static_cast<Index>(n2)] = g2;
                parent[static_cast<Index>(n2)] = n;
                open.emplace(g2 + heuristic(next), g2, n2);
            }
        }
    }
    if (goal_node == kNone) {
        return std::nullopt;
    }
    Path path;
    for (int n = goal_node; n != kNone; n = parent[static_cast<Index>(n)]) {
        path.cells.push_back(n / 8);
        path.heads.push_back(n % 8);
    }
    std::ranges::reverse(path.cells);
    std::ranges::reverse(path.heads);
    // heads[i] was the arrival heading of cells[i]; the step cells[i] -> cells[i + 1] has heading arrival[i + 1].
    path.heads.erase(path.heads.begin());
    return path;
}

// The drags of a path: one per run of equal headings, each starting where the last ended (the game combines the pieces
// at the turn). Returns false and the cells of the refused run when a tool refuses.
bool Builder::build(const Path& path, bool rail, int level, std::vector<int>& culprits) {
    const tr::Tables& tables = doc_.network().tables;
    const tr::TrackTool tool = rail ? tr::TrackTool::rail : tr::TrackTool::road;
    std::size_t a = 0;
    while (a + 1 < path.cells.size()) {
        std::size_t b = a + 1;
        while (b < path.heads.size() && path.heads[b] == path.heads[a]) {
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
            OA4_LOG_DEBUG("mapgen", "network: {} drag ({}, {}) dir {} steps {} level {}: {}", rail ? "rail" : "road",
                          from.x, from.y, d, steps, level, why);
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

// The finished line must be drivable: both pieces of every step have the side that faces the other (a vehicle may
// enter each of them along the step, forwards and backwards).
bool Builder::verify(const Path& path, bool rail, int level) const {
    const tr::Tables& tables = doc_.network().tables;
    const int cls = rail ? tr::kClassRail : tr::kClassRoad;
    const auto piece = [&](int cell) { return doc_.map().track_sprite(cell_x(cell), cell_y(cell), level); };
    for (std::size_t i = 0; i < path.heads.size(); ++i) {
        const std::uint8_t into = piece(path.cells[i + 1]);
        const std::uint8_t from = piece(path.cells[i]);
        if (into == tr::kNoSprite || from == tr::kNoSprite) {
            return false;
        }
        const int forward = tr::route_next(tables, cls, into, path.heads[i]);
        const int back = tr::route_next(tables, cls, from, (path.heads[i] + 4) & 7);
        if (forward == -1 || back == -1) {
            return false;
        }
    }
    return true;
}

// One link: route, build in one transaction, verify; on a refusal avoid the culprit cells and try again.
bool Builder::link(bool rail, int level, unsigned from, unsigned to, const std::vector<std::uint8_t>& goals,
                   const std::vector<int>& own) {
    OA4_LOG_SCOPE("mapgen::network::link", "{} {} -> {} level {}", rail ? "rail" : "road", from, to, level);
    const int aim = town_cell(to);
    for (int hub_try = 0; hub_try < (own.empty() ? kHubTries : 1); ++hub_try) {
        for (int attempt = 0; attempt < kBuildAttempts; ++attempt) {
            if (!room()) {
                OA4_LOG_WARN("mapgen", "network: catalogue budget reached, no more links");
                return false;
            }
            std::vector<int> starts = own;
            if (own.empty()) {
                const std::vector<int> ends = hubs(from, level);
                if (static_cast<int>(ends.size()) <= hub_try) {
                    break;
                }
                starts.push_back(ends[static_cast<Index>(hub_try)]);
            }
            const std::optional<Path> path = route(rail, level, starts, goals, aim);
            if (!path) {
                OA4_LOG_DEBUG("mapgen", "network: no route {} -> {} from start {}", from, to, hub_try);
                break;
            }
            const int start = path->cells.front();
            doc_.begin_bulk("network link");
            std::vector<int> culprits;
            const bool built = build(*path, rail, level, culprits);
            if (built && verify(*path, rail, level)) {
                doc_.commit();
                refresh(path->cells);
                auto& list = rail ? rail_cells_ : road_cells_;
                list.insert(list.end(), path->cells.begin(), path->cells.end());
                (rail ? report_.rail_cells : report_.road_cells) += static_cast<unsigned>(path->cells.size());
                report_.links.push_back(
                    {.from = from, .to = to, .rail = rail, .cells = static_cast<unsigned>(path->cells.size())});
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
void Builder::place_stations(const std::vector<int>& cells, unsigned town, bool bus, int level) {
    const int centre = town_cell(town);
    std::vector<int> near;
    const long long limit = static_cast<long long>(kStationRadius) * 32;
    for (const int c : cells) {
        if (pixel_distance2(c, centre) <= limit * limit && std::ranges::find(near, c) == near.end()) {
            near.push_back(c);
        }
    }
    std::ranges::sort(near, [&](int a, int b) {
        const long long da = pixel_distance2(a, centre);
        const long long db = pixel_distance2(b, centre);
        return da != db ? da < db : a < b;
    });
    if (near.size() > 48) {
        near.resize(48);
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
    OA4_LOG_WARN("mapgen", "network: no room for a {} in town {}", bus ? "bus stop" : "station", town);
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
    if (others.size() > 3) {
        others.resize(3);
    }
    for (const unsigned other : others) {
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

NetworkReport Builder::run() {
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
    if (!builder.geometry_usable()) {
        OA4_LOG_WARN("mapgen",
                     "network: the transport tables have no cell directions (no game EXE loaded), no network");
        return empty;
    }
    NetworkReport report = builder.run();
    return report;
}

}  // namespace oa4::mapgen
