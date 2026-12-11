#include "oa4/mapgen/towns.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <queue>
#include <set>
#include <utility>

#include "noise.hpp"
#include "oa4/core/log.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/editor/tower.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/heightfield.hpp"
#include "oa4/mapgen/random.hpp"

namespace oa4::mapgen {

namespace {

constexpr int kOffset = 16 * 512;
constexpr int kWindow = 4;     // flat-patch window: (2 * 4 + 1)^2 cells around a candidate
constexpr int kMaxRadius = 8;  // a town never grows further than this from its centre
constexpr int kNoWater = 99;
constexpr std::array<int, 4> kSpacing{22, 16, 11, 8};  // minimum distance between towns, relaxed until one fits
constexpr std::array<int, 3> kMinPatch{46, 32, 20};    // minimum flat cells in the window

using Index = std::size_t;
constexpr Index idx(int x, int y) {
    return static_cast<Index>(y) * kGridSize + static_cast<Index>(x);
}
bool inside(int x, int y) {
    return x >= 0 && y >= 0 && x < kGridSize && y < kGridSize;
}

// Cells a town may be built on: flat open land or field inside the used box, no track.
bool buildable(const editor::CellInfo& i) {
    return (i.kind == editor::CellKind::open_land || i.kind == editor::CellKind::field) && i.flat && !i.track &&
           !i.underground && !i.elevated;
}

struct Grid {
    std::vector<editor::CellInfo> info = std::vector<editor::CellInfo>(kGridCells);
    std::vector<std::uint8_t> free = std::vector<std::uint8_t>(kGridCells, 0);  // buildable and not taken
    std::vector<std::uint8_t> water_dist = std::vector<std::uint8_t>(kGridCells, kNoWater);
    std::vector<std::uint8_t> town_of = std::vector<std::uint8_t>(kGridCells, 0xFF);  // town index or 0xFF
};

// Distance (4-neighbourhood, capped) to the nearest water cell, by a multi-source flood.
void water_distance(Grid& g) {
    std::queue<std::pair<int, int>> q;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            if (g.info[idx(x, y)].kind == editor::CellKind::water) {
                g.water_dist[idx(x, y)] = 0;
                q.emplace(x, y);
            }
        }
    }
    constexpr std::array<std::pair<int, int>, 4> dirs{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    while (!q.empty()) {
        const auto [x, y] = q.front();
        q.pop();
        const int d = g.water_dist[idx(x, y)];
        if (d >= 30) {
            continue;
        }
        for (const auto& [dx, dy] : dirs) {
            const int nx = x + dx;
            const int ny = y + dy;
            if (inside(nx, ny) && g.water_dist[idx(nx, ny)] == kNoWater) {
                g.water_dist[idx(nx, ny)] = static_cast<std::uint8_t>(d + 1);
                q.emplace(nx, ny);
            }
        }
    }
}

// Water is wanted close but not at the doorstep: harbour and river towns, with room to grow inland.
int water_bonus(int d) {
    if (d >= 2 && d <= 4) {
        return 220;
    }
    if (d == 1 || (d >= 5 && d <= 7)) {
        return 150;
    }
    if (d >= 8 && d <= 12) {
        return 70;
    }
    return 0;
}

struct Candidate {
    int x = 0;
    int y = 0;
    int patch = 0;
    int score = 0;
};

// The cell with the best score that keeps `spacing` to every chosen town and has `min_patch` flat cells around it.
bool best_site(const std::vector<Candidate>& cands, const std::vector<TownSite>& chosen, int spacing, int min_patch,
               Candidate& out) {
    bool found = false;
    for (const Candidate& c : cands) {
        if (c.patch < min_patch || (found && c.score <= out.score)) {
            continue;
        }
        bool apart = true;
        for (const TownSite& t : chosen) {
            if (std::abs(t.x - c.x) + std::abs(t.y - c.y) < spacing) {
                apart = false;
                break;
            }
        }
        if (apart) {
            out = c;
            found = true;
        }
    }
    return found;
}

struct Blob {
    std::vector<std::pair<int, int>> cells{};  // from the centre outwards
};

// Grows a blob of `want` cells from (cx, cy): the cheapest frontier cell first, cost = squashed squared distance plus
// jitter, so the outline is oval and ragged like the original's towns.
Blob grow(const Grid& g, int cx, int cy, unsigned want, Rng& rng, std::uint8_t town) {
    const int ax = static_cast<int>(rng.range(8, 13));
    const int ay = static_cast<int>(rng.range(8, 13));
    using Entry = std::tuple<int, int, int>;  // cost, y, x (ties broken by position: deterministic)
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> frontier;
    std::set<std::pair<int, int>> seen;
    const auto push = [&](int x, int y) {
        if (!inside(x, y) || std::abs(x - cx) > kMaxRadius || std::abs(y - cy) > kMaxRadius ||
            !seen.insert({x, y}).second || g.free[idx(x, y)] == 0 || g.town_of[idx(x, y)] != 0xFF) {
            return;
        }
        const int dx = (x - cx) * ax;
        const int dy = (y - cy) * ay;
        const int cost = dx * dx + dy * dy + static_cast<int>(rng.below(900));
        frontier.emplace(cost, y, x);
    };
    (void)town;
    Blob blob;
    push(cx, cy);
    while (!frontier.empty() && blob.cells.size() < want) {
        const auto [cost, y, x] = frontier.top();
        frontier.pop();
        (void)cost;
        blob.cells.emplace_back(x, y);
        push(x + 1, y);
        push(x - 1, y);
        push(x, y + 1);
        push(x, y - 1);
    }
    return blob;
}

}  // namespace

TownReport apply_towns(editor::Document& doc, const Params& params, std::uint64_t seed) {
    OA4_LOG_SCOPE("mapgen::apply_towns", "seed={} towns={} size={}", seed, params.towns, to_string(params.town_size));
    Rng rng(sub_seed(seed, Stage::towns));
    const std::uint64_t seed_grove = rng.next();
    const Box box = extent_box(params.extent);

    Grid g;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            g.info[idx(x, y)] = editor::describe_cell(doc.map(), x, y);
            g.free[idx(x, y)] = box.contains(x, y) && buildable(g.info[idx(x, y)]) ? 1 : 0;
        }
    }
    water_distance(g);

    // Candidate sites: the flat free cells around a cell, near water, plus a random tie-breaker.
    std::vector<Candidate> cands;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            if (g.free[idx(x, y)] == 0) {
                continue;
            }
            int patch = 0;
            for (int dy = -kWindow; dy <= kWindow; ++dy) {
                for (int dx = -kWindow; dx <= kWindow; ++dx) {
                    patch += inside(x + dx, y + dy) ? g.free[idx(x + dx, y + dy)] : 0;
                }
            }
            const int score = patch * 8 + water_bonus(g.water_dist[idx(x, y)]) + static_cast<int>(rng.below(160));
            cands.push_back({.x = x, .y = y, .patch = patch, .score = score});
        }
    }

    TownReport report;
    const unsigned wanted = params.towns;
    std::vector<TownSite> sites;
    std::vector<Blob> blobs;
    for (unsigned n = 0; n < wanted; ++n) {
        Candidate c;
        bool found = false;
        for (const int spacing : kSpacing) {
            for (const int patch : kMinPatch) {
                found = best_site(cands, sites, spacing, patch, c);
                if (found) {
                    break;
                }
            }
            if (found) {
                break;
            }
        }
        if (!found) {
            OA4_LOG_WARN("mapgen", "towns: only {} of {} sites found (no flat land left)", sites.size(), wanted);
            break;
        }
        // Size class: the best site is never a village in "mixed" and "large" (the camera goes to the largest town).
        unsigned size_class = 1;
        switch (params.town_size) {
            case TownSize::small:
                size_class = rng.chance(1, 5) ? 1 : 0;
                break;
            case TownSize::large:
                size_class = rng.chance(1, 3) ? 1 : 2;
                break;
            case TownSize::mixed: {
                const auto roll = rng.below(10);
                size_class = roll < 4 ? 0 : (roll < 8 ? 1 : 2);
                if (n == 0) {
                    size_class = std::max(size_class, 1U);
                }
                break;
            }
        }
        const unsigned want = size_class == 0   ? static_cast<unsigned>(rng.range(10, 22))
                              : size_class == 1 ? static_cast<unsigned>(rng.range(30, 55))
                                                : static_cast<unsigned>(rng.range(65, 110));
        Blob blob = grow(g, c.x, c.y, want, rng, static_cast<std::uint8_t>(n));
        for (const auto& [x, y] : blob.cells) {
            g.town_of[idx(x, y)] = static_cast<std::uint8_t>(n);
        }
        OA4_LOG_DEBUG("mapgen", "town {}: centre ({}, {}) class {} wanted {} cells got {} (score {}, patch {})", n, c.x,
                      c.y, size_class, want, blob.cells.size(), c.score, c.patch);
        sites.push_back({.x = c.x, .y = c.y, .size_class = size_class, .cells = 0, .towers = 0});
        blobs.push_back(std::move(blob));
    }

    // Build: towers in the centre, apartment blocks around them, small houses outside; a few cells stay open as
    // streets and gardens. Towers go first, so the houses never lie where a tower is planned.
    doc.begin_bulk("generate towns");
    std::set<std::pair<int, int>> combos;  // (what, level) already in the catalogue
    const auto budget_ok = [&](int what, int level) {
        if (!combos.contains({what, level})) {
            if (editor::catalogue_usage(doc.map()).db_used >= kTownStackBudget) {
                ++report.skipped_budget;
                return false;
            }
            combos.insert({what, level});
        }
        return true;
    };
    const auto run = [&](const editor::Command& command, int x, int y, const char* what) {
        const editor::Result r = doc.execute(command);
        if (!r.ok()) {
            OA4_LOG_ERROR("mapgen", "towns: {} at ({}, {}) refused: {}", what, x, y, r.message);
            doc.rollback();
            throw MapgenError(std::format("generator bug: towns: {} at ({}, {}): {}", what, x, y, r.message));
        }
    };
    for (std::size_t t = 0; t < sites.size(); ++t) {
        TownSite& site = sites[t];
        const std::vector<std::pair<int, int>>& cells = blobs[t].cells;
        const auto n = static_cast<unsigned>(cells.size());
        const unsigned tower_cells = site.size_class == 0   ? (rng.chance(1, 3) ? 1U : 0U)
                                     : site.size_class == 1 ? std::max(1U, n / 14)
                                                            : std::max(3U, n / 9);
        const unsigned block_cells = n * (site.size_class == 0 ? 20U : 40U) / 100;
        for (unsigned i = 0; i < n; ++i) {
            const auto [x, y] = cells[i];
            const std::int32_t level = g.info[idx(x, y)].level;
            // Streets: a lattice of free cells outside the centre.
            const bool street =
                i >= tower_cells + 4 && ((x - site.x) % 4 == 0 || (y - site.y) % 4 == 0) && rng.chance(2, 3);
            if (street) {
                continue;
            }
            // Storeys fall off from the centre; the roof must stay within level 15 (F-TOWER-RANGE), so high ground
            // gets apartment blocks instead.
            const int most = std::min(13 - level, site.size_class == 2 ? 6 : (site.size_class == 1 ? 4 : 2));
            if (i < tower_cells && most >= 1) {
                const int target =
                    static_cast<int>(rng.range(std::min(1, most), std::max(1, most - static_cast<int>(i) / 3)));
                const int built = rng.chance(2, 3) ? target : static_cast<int>(rng.range(0, target));
                const int sprite = 0x98 + static_cast<int>(rng.below(8));
                if (!budget_ok(sprite, level)) {
                    continue;
                }
                run(
                    editor::SetTower{
                        .x = x, .y = y, .sprite = sprite, .built = built, .target = target, .growing = 1, .protect = 0},
                    x, y, "tower");
                ++site.towers;
                ++report.tower_cells;
            } else {
                const bool block = i < tower_cells + block_cells;
                const editor::Surface surface = block ? editor::Surface::apartments : editor::Surface::houses;
                if (!budget_ok(100 + static_cast<int>(surface), level)) {
                    continue;
                }
                const editor::SurfacePlan plan = editor::surface_commands(doc.map(), x, y, surface, 0, {});
                if (!plan.ok()) {
                    OA4_LOG_ERROR("mapgen", "towns: cell ({}, {}) refused: refusal {}", x, y,
                                  static_cast<int>(plan.refusal));
                    doc.rollback();
                    throw MapgenError(std::format("generator bug: towns refused at ({}, {})", x, y));
                }
                for (const editor::Command& command : plan.commands) {
                    run(command, x, y, "house");
                }
                ++(block ? report.apartment_cells : report.house_cells);
            }
            ++site.cells;
        }
        report.towns.push_back(site);
    }

    // Groves: forest near the towns (the vegetation stage runs before the towns and leaves their surroundings
    // bare because the land was still free). Only with vegetation on.
    if (params.opt_vegetation && params.forest_share > 0 && !sites.empty()) {
        std::vector<std::int64_t> weight(kGridCells, -1);
        std::vector<Index> grove;
        for (int y = 0; y < kGridSize; ++y) {
            for (int x = 0; x < kGridSize; ++x) {
                if (g.free[idx(x, y)] == 0 || g.town_of[idx(x, y)] != 0xFF) {
                    continue;
                }
                // Distance to the nearest town cell of a site (Chebyshev, 1..5).
                int near = 99;
                for (const TownSite& s : sites) {
                    near = std::min(near, std::max(std::abs(s.x - x), std::abs(s.y - y)));
                }
                if (near > kMaxRadius + 4) {
                    continue;
                }
                bool touches = false;
                for (int dy = -4; dy <= 4 && !touches; ++dy) {
                    for (int dx = -4; dx <= 4 && !touches; ++dx) {
                        touches = inside(x + dx, y + dy) && g.town_of[idx(x + dx, y + dy)] != 0xFF;
                    }
                }
                if (touches) {
                    weight[idx(x, y)] = noise::fbm(seed_grove, x * 16 + kOffset, y * 16 + kOffset, 6, 3, 1);
                    grove.push_back(idx(x, y));
                }
            }
        }
        std::ranges::sort(grove,
                          [&](Index a, Index b) { return weight[a] != weight[b] ? weight[a] > weight[b] : a < b; });
        unsigned town_cells = 0;
        for (const TownSite& s : report.towns) {
            town_cells += s.cells;
        }
        const std::size_t want =
            std::min<std::size_t>(grove.size() * 55 / 100, std::max<unsigned>(12, town_cells * 4 / 5));
        for (std::size_t r = 0; r < want; ++r) {
            const int x = static_cast<int>(grove[r] % kGridSize);
            const int y = static_cast<int>(grove[r] / kGridSize);
            const std::int32_t level = g.info[grove[r]].level;
            if (!budget_ok(200, level)) {
                continue;
            }
            const std::int32_t stage = static_cast<std::int32_t>(rng.range(1, 3));
            const editor::SurfacePlan plan =
                editor::surface_commands(doc.map(), x, y, editor::Surface::forest, stage, {});
            if (!plan.ok()) {
                OA4_LOG_ERROR("mapgen", "towns: grove cell ({}, {}) refused: refusal {}", x, y,
                              static_cast<int>(plan.refusal));
                doc.rollback();
                throw MapgenError(std::format("generator bug: grove refused at ({}, {})", x, y));
            }
            for (const editor::Command& command : plan.commands) {
                run(command, x, y, "grove");
            }
            ++report.grove_cells;
        }
    }
    doc.commit();
    report.stacks_in_use = editor::catalogue_usage(doc.map()).db_used;
    OA4_LOG_INFO("mapgen",
                 "towns: {} of {} placed, {} house, {} apartment, {} tower cells, {} grove cells, {} skipped by the "
                 "budget, {} stacks in use",
                 report.towns.size(), wanted, report.house_cells, report.apartment_cells, report.tower_cells,
                 report.grove_cells, report.skipped_budget, report.stacks_in_use);
    return report;
}

}  // namespace oa4::mapgen
