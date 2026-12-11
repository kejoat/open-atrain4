#pragma once
// Terrain and vegetation statistics of a map (#426): the yardstick for "does a generated map look like a shipped one".
// Integer-only. The test measures the player's own maps with it when A4_SHIPPED_MAPS names a folder of MAPnn folders
// (local only, the numbers are never committed); the generator tests check fixed ranges written as plain numbers.

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <functional>
#include <queue>
#include <string>
#include <utility>
#include <vector>

#include "oa4/editor/ground.hpp"
#include "oa4/editor/terrain.hpp"
#include "oa4/sim/transport/map_layers.hpp"

namespace oa4::test {

struct MapStats {
    // Shares are permille. A water cell has a corner below the ground level 12, a land cell none.
    unsigned water = 0;                     // of all cells
    unsigned slope = 0;                     // of the land cells: corners not all equal
    unsigned elevated = 0;                  // of the land cells: lowest corner at least one level (4) above the ground
    unsigned elevated_flat = 0;             // of the elevated cells: flat (terrace-like plateaus)
    std::array<unsigned, 6> height_hist{};  // land corners: 12, 13-15, 16-19, 20-27, 28-39, 40+
    unsigned hill_count = 0;                // 8-connected groups of elevated cells, at least 4 cells
    unsigned hill_median = 0;               // cells
    unsigned hill_max = 0;
    unsigned hill_mean_weighted = 0;  // size of the hill an elevated cell belongs to, on average
    unsigned land_islands = 0;        // land groups of at least 40 cells
    unsigned largest_land = 0;        // permille of the land in the biggest group
    unsigned border_land = 0;         // permille of the outer 8-cell band that is land
    unsigned core_water = 0;          // permille of the water that is wide (5 cells across): sea and lakes
    unsigned river_count = 0;         // narrow water groups of at least 12 cells
    unsigned river_cells = 0;
    unsigned river_sinuosity = 0;  // median path length / straight distance, in 1/1000 (1000 = straight)
    unsigned forest = 0;           // of the land cells
    unsigned patch_count = 0;      // forest groups (8-connected)
    unsigned patch_median = 0;
    unsigned patch_max = 0;
    unsigned patch_fill = 0;  // permille, area weighted: group area / bounding box (100 % = rectangle)
    unsigned patch_edge = 0;  // permille, area weighted: perimeter / (4 sqrt(area)) (1000 = square)
    unsigned town_cells = 0;
    unsigned forest_near_town = 0;  // permille of the forest cells within 6 cells of a town cell
    unsigned land_near_town = 0;    // the same for all land cells (the chance level)
};

namespace stats_detail {

constexpr int kN = 128;
using Mask = std::vector<std::uint8_t>;

inline std::size_t at(int x, int y) {
    return static_cast<std::size_t>(y) * kN + static_cast<std::size_t>(x);
}

struct Group {
    std::vector<std::size_t> cells{};
    int x0 = kN, y0 = kN, x1 = -1, y1 = -1;
};

// 8-connected groups of set cells.
inline std::vector<Group> groups_of(const Mask& m) {
    std::vector<Group> out;
    Mask seen(m.size(), 0);
    for (int y = 0; y < kN; ++y) {
        for (int x = 0; x < kN; ++x) {
            if (m[at(x, y)] == 0 || seen[at(x, y)] != 0) {
                continue;
            }
            Group g;
            std::vector<std::size_t> stack{at(x, y)};
            seen[at(x, y)] = 1;
            while (!stack.empty()) {
                const std::size_t i = stack.back();
                stack.pop_back();
                const int cx = static_cast<int>(i % kN);
                const int cy = static_cast<int>(i / kN);
                g.cells.push_back(i);
                g.x0 = std::min(g.x0, cx);
                g.y0 = std::min(g.y0, cy);
                g.x1 = std::max(g.x1, cx);
                g.y1 = std::max(g.y1, cy);
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int nx = cx + dx;
                        const int ny = cy + dy;
                        if (nx < 0 || ny < 0 || nx >= kN || ny >= kN || m[at(nx, ny)] == 0 || seen[at(nx, ny)] != 0) {
                            continue;
                        }
                        seen[at(nx, ny)] = 1;
                        stack.push_back(at(nx, ny));
                    }
                }
            }
            out.push_back(std::move(g));
        }
    }
    return out;
}

inline std::int64_t isqrt(std::int64_t v) {
    std::int64_t r = 0;
    while ((r + 1) * (r + 1) <= v) {
        ++r;
    }
    return r;
}

inline unsigned median_of(std::vector<unsigned> v) {
    if (v.empty()) {
        return 0;
    }
    std::ranges::sort(v);
    return v[v.size() / 2];
}

// Cells within Chebyshev distance r of a set cell.
inline Mask dilate(const Mask& m, int r) {
    Mask out(m.size(), 0);
    for (int y = 0; y < kN; ++y) {
        for (int x = 0; x < kN; ++x) {
            if (m[at(x, y)] == 0) {
                continue;
            }
            for (int dy = -r; dy <= r; ++dy) {
                for (int dx = -r; dx <= r; ++dx) {
                    const int nx = x + dx;
                    const int ny = y + dy;
                    if (nx >= 0 && ny >= 0 && nx < kN && ny < kN) {
                        out[at(nx, ny)] = 1;
                    }
                }
            }
        }
    }
    return out;
}

// Longest shortest path inside a group (two Dijkstra sweeps, straight step 10, diagonal 14) against the straight
// distance of its ends: 1000 = straight line, a meandering river is well above 1200.
inline unsigned sinuosity_of(const Group& g, const Mask& member) {
    using Item = std::pair<int, std::size_t>;
    const auto sweep = [&](std::size_t from, std::vector<int>& dist) {
        std::ranges::fill(dist, -1);
        std::priority_queue<Item, std::vector<Item>, std::greater<>> queue;
        std::vector<int> best(dist.size(), 1 << 30);
        best[from] = 0;
        queue.emplace(0, from);
        std::size_t far = from;
        while (!queue.empty()) {
            const auto [cost, i] = queue.top();
            queue.pop();
            if (dist[i] >= 0) {
                continue;
            }
            dist[i] = cost;
            if (cost > dist[far]) {
                far = i;
            }
            const int cx = static_cast<int>(i % kN);
            const int cy = static_cast<int>(i / kN);
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = cx + dx;
                    const int ny = cy + dy;
                    if ((dx == 0 && dy == 0) || nx < 0 || ny < 0 || nx >= kN || ny >= kN || member[at(nx, ny)] == 0) {
                        continue;
                    }
                    const int next = cost + (dx != 0 && dy != 0 ? 14 : 10);
                    if (next < best[at(nx, ny)]) {
                        best[at(nx, ny)] = next;
                        queue.emplace(next, at(nx, ny));
                    }
                }
            }
        }
        return far;
    };
    std::vector<int> dist(member.size(), -1);
    const std::size_t a = sweep(g.cells.front(), dist);
    const std::size_t b = sweep(a, dist);
    const std::int64_t dx = static_cast<int>(a % kN) - static_cast<int>(b % kN);
    const std::int64_t dy = static_cast<int>(a / kN) - static_cast<int>(b / kN);
    const std::int64_t straight = isqrt(dx * dx * 100 + dy * dy * 100);  // x10
    return straight == 0 ? 1000U : static_cast<unsigned>(std::max<std::int64_t>(1000, dist[b] * 1000 / straight));
}

}  // namespace stats_detail

[[nodiscard]] inline MapStats measure_map(const sim::transport::MapLayers& map) {
    using namespace stats_detail;
    namespace terrain = editor::terrain;
    MapStats s;
    Mask water(kN * kN, 0);
    Mask land(kN * kN, 0);
    Mask elev(kN * kN, 0);
    Mask forest(kN * kN, 0);
    Mask town(kN * kN, 0);
    unsigned land_n = 0;
    unsigned water_n = 0;
    unsigned slope_n = 0;
    unsigned elev_n = 0;
    unsigned elev_flat_n = 0;
    std::array<unsigned, 6> hist{};
    unsigned corners = 0;
    for (int y = 0; y < kN; ++y) {
        for (int x = 0; x < kN; ++x) {
            int lo = 255;
            int hi = 0;
            for (const auto& c : terrain::cell_corners(x, y)) {
                const int h = map.height_raw(c.x, c.y) & 0x3F;
                lo = std::min(lo, h);
                hi = std::max(hi, h);
            }
            if (lo < 12) {
                water[at(x, y)] = 1;
                ++water_n;
                continue;
            }
            land[at(x, y)] = 1;
            ++land_n;
            slope_n += hi != lo ? 1U : 0U;
            if (lo >= 16) {
                elev[at(x, y)] = 1;
                ++elev_n;
                elev_flat_n += hi == lo ? 1U : 0U;
            }
            for (const auto& c : terrain::cell_corners(x, y)) {
                const int h = map.height_raw(c.x, c.y) & 0x3F;
                const std::size_t bucket = h == 12 ? 0 : h < 16 ? 1 : h < 20 ? 2 : h < 28 ? 3 : h < 40 ? 4 : 5;
                ++hist[bucket];
                ++corners;
            }
            const editor::CellInfo info = editor::describe_cell(map, x, y);
            switch (info.kind) {
                case editor::CellKind::forest:
                    forest[at(x, y)] = 1;
                    break;
                case editor::CellKind::houses:
                case editor::CellKind::apartments:
                case editor::CellKind::tower:
                case editor::CellKind::building:
                    town[at(x, y)] = 1;
                    ++s.town_cells;
                    break;
                default:
                    break;
            }
        }
    }
    const auto permille = [](unsigned a, unsigned b) { return b == 0 ? 0U : a * 1000 / b; };
    s.water = permille(water_n, kN * kN);
    s.slope = permille(slope_n, land_n);
    s.elevated = permille(elev_n, land_n);
    s.elevated_flat = permille(elev_flat_n, elev_n);
    for (std::size_t i = 0; i < hist.size(); ++i) {
        s.height_hist[i] = permille(hist[i], corners);
    }

    // Hills.
    {
        std::vector<unsigned> sizes;
        std::uint64_t weighted = 0;
        std::uint64_t total = 0;
        for (const Group& g : groups_of(elev)) {
            if (g.cells.size() < 4) {
                continue;
            }
            const auto n = static_cast<unsigned>(g.cells.size());
            sizes.push_back(n);
            weighted += static_cast<std::uint64_t>(n) * n;
            total += n;
            s.hill_max = std::max(s.hill_max, n);
        }
        s.hill_count = static_cast<unsigned>(sizes.size());
        s.hill_median = median_of(sizes);
        s.hill_mean_weighted = total == 0 ? 0 : static_cast<unsigned>(weighted / total);
    }

    // Land masses and the border band.
    {
        unsigned biggest = 0;
        for (const Group& g : groups_of(land)) {
            const auto n = static_cast<unsigned>(g.cells.size());
            biggest = std::max(biggest, n);
            s.land_islands += n >= 40 ? 1U : 0U;
        }
        s.largest_land = permille(biggest, land_n);
        unsigned band = 0;
        unsigned band_land = 0;
        for (int y = 0; y < kN; ++y) {
            for (int x = 0; x < kN; ++x) {
                if (std::min({x, y, kN - 1 - x, kN - 1 - y}) < 8) {
                    ++band;
                    band_land += land[at(x, y)];
                }
            }
        }
        s.border_land = permille(band_land, band);
    }

    // Water: the core (wide water) and the narrow channels (rivers).
    {
        Mask core(kN * kN, 0);
        unsigned core_n = 0;
        for (int y = 0; y < kN; ++y) {
            for (int x = 0; x < kN; ++x) {
                bool all = true;
                for (int dy = -2; dy <= 2 && all; ++dy) {
                    for (int dx = -2; dx <= 2 && all; ++dx) {
                        const int nx = x + dx;
                        const int ny = y + dy;
                        all = nx < 0 || ny < 0 || nx >= kN || ny >= kN || water[at(nx, ny)] != 0;
                    }
                }
                if (all && water[at(x, y)] != 0) {
                    core[at(x, y)] = 1;
                    ++core_n;
                }
            }
        }
        s.core_water = permille(core_n, water_n);
        const Mask opened = dilate(core, 2);
        Mask channel(kN * kN, 0);
        for (std::size_t i = 0; i < channel.size(); ++i) {
            channel[i] = (water[i] != 0 && opened[i] == 0) ? std::uint8_t{1} : std::uint8_t{0};
        }
        std::vector<unsigned> sins;
        for (const Group& g : groups_of(channel)) {
            if (g.cells.size() < 12) {
                continue;
            }
            ++s.river_count;
            s.river_cells += static_cast<unsigned>(g.cells.size());
            sins.push_back(sinuosity_of(g, channel));
        }
        s.river_sinuosity = median_of(sins);
    }

    // Forest.
    {
        std::vector<unsigned> sizes;
        std::uint64_t fill_sum = 0;
        std::uint64_t edge_sum = 0;
        std::uint64_t area_sum = 0;
        unsigned forest_n = 0;
        for (const Group& g : groups_of(forest)) {
            const auto n = static_cast<unsigned>(g.cells.size());
            forest_n += n;
            if (n < 3) {
                continue;
            }
            sizes.push_back(n);
            s.patch_max = std::max(s.patch_max, n);
            const unsigned bbox = static_cast<unsigned>((g.x1 - g.x0 + 1) * (g.y1 - g.y0 + 1));
            unsigned perimeter = 0;
            for (const std::size_t i : g.cells) {
                const int cx = static_cast<int>(i % kN);
                const int cy = static_cast<int>(i / kN);
                for (const auto& d : std::array<std::array<int, 2>, 4>{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}}) {
                    const int nx = cx + d[0];
                    const int ny = cy + d[1];
                    perimeter += (nx < 0 || ny < 0 || nx >= kN || ny >= kN || forest[at(nx, ny)] == 0) ? 1U : 0U;
                }
            }
            fill_sum += static_cast<std::uint64_t>(n) * permille(n, bbox);
            edge_sum += static_cast<std::uint64_t>(n) * (perimeter * 1000 / static_cast<unsigned>(4 * isqrt(n)));
            area_sum += n;
        }
        s.forest = permille(forest_n, land_n);
        s.patch_count = static_cast<unsigned>(sizes.size());
        s.patch_median = median_of(sizes);
        s.patch_fill = area_sum == 0 ? 0 : static_cast<unsigned>(fill_sum / area_sum);
        s.patch_edge = area_sum == 0 ? 0 : static_cast<unsigned>(edge_sum / area_sum);
        const Mask near_town = dilate(town, 6);
        unsigned forest_near = 0;
        unsigned land_near = 0;
        for (std::size_t i = 0; i < near_town.size(); ++i) {
            forest_near += (near_town[i] != 0 && forest[i] != 0) ? 1U : 0U;
            land_near += (near_town[i] != 0 && land[i] != 0) ? 1U : 0U;
        }
        s.forest_near_town = permille(forest_near, forest_n);
        s.land_near_town = permille(land_near, land_n);
    }
    return s;
}

[[nodiscard]] inline std::string format_stats(const MapStats& s) {
    return std::format(
        "water {} slope {} elev {} elevflat {} hist[{} {} {} {} {} {}] hills {} med {} max {} wmean {} | islands {} "
        "largest {} border {} corewater {} | rivers {} cells {} sin {} | forest {} patches {} med {} max {} fill {} "
        "edge {} | town {} fnear {} lnear {}",
        s.water, s.slope, s.elevated, s.elevated_flat, s.height_hist[0], s.height_hist[1], s.height_hist[2],
        s.height_hist[3], s.height_hist[4], s.height_hist[5], s.hill_count, s.hill_median, s.hill_max,
        s.hill_mean_weighted, s.land_islands, s.largest_land, s.border_land, s.core_water, s.river_count, s.river_cells,
        s.river_sinuosity, s.forest, s.patch_count, s.patch_median, s.patch_max, s.patch_fill, s.patch_edge,
        s.town_cells, s.forest_near_town, s.land_near_town);
}

// Towns of a map (#429): groups of town cells (houses, apartments, towers, other buildings; 8-connected after a
// one-cell dilation, so a street gap does not split a town), their size, the building mix and the protected towers.
struct TownStats {
    unsigned groups = 0;            // groups of at least 8 town cells
    std::vector<unsigned> sizes{};  // town cells per group, largest first
    unsigned town_cells = 0;        // in those groups
    unsigned houses = 0;            // cells (all groups)
    unsigned apartments = 0;
    unsigned towers = 0;                              // single town towers 0x96..0xA7
    unsigned protected_towers = 0;                    // MA bit 3
    unsigned other = 0;                               // other buildings (parks, shops, hotels, ...)
    unsigned parks = 0;                               // park tool sprites 0xB4..0xB7
    std::vector<std::pair<int, unsigned>> sprites{};  // sprite -> cells for towers and other buildings
    unsigned dense_share = 0;                         // permille of the group cells that are tower or apartment
};

[[nodiscard]] inline TownStats measure_towns(const sim::transport::MapLayers& map) {
    using namespace stats_detail;
    TownStats t;
    Mask town(kN * kN, 0);
    std::vector<std::uint8_t> kind(kN * kN, 0);  // 1 house, 2 apartment, 3 tower, 4 other
    std::array<unsigned, 256> hist{};
    for (int y = 0; y < kN; ++y) {
        for (int x = 0; x < kN; ++x) {
            const editor::CellInfo info = editor::describe_cell(map, x, y);
            std::uint8_t k = 0;
            switch (info.kind) {
                case editor::CellKind::houses:
                    k = 1;
                    ++t.houses;
                    break;
                case editor::CellKind::apartments:
                    k = 2;
                    ++t.apartments;
                    break;
                case editor::CellKind::tower:
                    k = 3;
                    ++t.towers;
                    t.protected_towers += (map.ma[at(x, y)] & 0x08) != 0 ? 1U : 0U;
                    ++hist[info.sprite];
                    break;
                case editor::CellKind::building:
                    k = 4;
                    ++t.other;
                    t.parks += (info.sprite >= 0xB4 && info.sprite <= 0xB7) ? 1U : 0U;
                    ++hist[info.sprite];
                    break;
                default:
                    break;
            }
            kind[at(x, y)] = k;
            town[at(x, y)] = k != 0 ? 1 : 0;
        }
    }
    for (std::size_t i = 0; i < hist.size(); ++i) {
        if (hist[i] != 0) {
            t.sprites.emplace_back(static_cast<int>(i), hist[i]);
        }
    }
    unsigned dense = 0;
    for (const Group& g : groups_of(dilate(town, 1))) {
        unsigned n = 0;
        for (const std::size_t i : g.cells) {
            if (town[i] != 0) {
                ++n;
                dense += (kind[i] == 2 || kind[i] == 3) ? 1U : 0U;
            }
        }
        if (n >= 8) {
            t.sizes.push_back(n);
            t.town_cells += n;
        }
    }
    std::ranges::sort(t.sizes, std::greater<>{});
    t.groups = static_cast<unsigned>(t.sizes.size());
    t.dense_share = t.town_cells == 0 ? 0 : dense * 1000 / t.town_cells;
    return t;
}

[[nodiscard]] inline std::string format_towns(const TownStats& t) {
    std::string sizes;
    for (const unsigned s : t.sizes) {
        sizes += std::format(" {}", s);
    }
    std::string sprites;
    for (const auto& [sprite, n] : t.sprites) {
        sprites += std::format(" {:02X}:{}", sprite, n);
    }
    return std::format(
        "towns {} cells {} sizes[{} ] house {} apt {} tower {} prot {} other {} parks {} dense {} | sprites[{} ]",
        t.groups, t.town_cells, sizes, t.houses, t.apartments, t.towers, t.protected_towers, t.other, t.parks,
        t.dense_share, sprites);
}

}  // namespace oa4::test
