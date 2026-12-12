#include "oa4/mapgen/towns.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <map>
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
constexpr int kWindow = 4;      // flat-patch window: (2 * 4 + 1)^2 cells around a candidate
constexpr int kMaxRadius = 26;  // no town grows further than this from its centre (cities; villages and towns less)
constexpr int kBigWindow = 12;  // city sites: free cells in the (2 * 12 + 1)^2 window around a candidate
// Maximum radius, per size class (village, town, city).
constexpr std::array<int, 3> kClassRadius{6, 11, kMaxRadius};
// Town business buildings the town growth itself builds (docs/spec/city-and-market.md 1.3: base 0xE8, 0xEB, 0xF0,
// 0xF3, variant +0 / +1) and the parks of the park tool (tool 15 variants 0..3).
constexpr std::array<std::uint8_t, 8> kBusiness{0xE8, 0xE9, 0xEB, 0xEC, 0xF0, 0xF1, 0xF3, 0xF4};
constexpr std::uint8_t kParkFirst = 0xB4;
constexpr int kMaxProtected = 3;  // protected towers (owned by the player at the start) per map
constexpr int kNoWater = 99;
constexpr std::array<int, 5> kSpacing{30, 22, 16, 11, 8};  // minimum distance between towns, relaxed until one fits
constexpr std::array<int, 3> kMinPatch{46, 32, 20};        // minimum flat cells in the window
constexpr std::array<int, 4> kMinBig{260, 170, 100, 50};   // minimum free cells in the big window of a city site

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
    int big = 0;  // free cells in the big window
    int score = 0;
    int city_score = 0;  // ranks city sites: room first
};

// The cell with the best score that keeps `spacing` to every chosen town and has `min_patch` flat cells around it.
bool best_site(const std::vector<Candidate>& cands, const std::vector<TownSite>& chosen, int spacing, int min_patch,
               int min_big, Candidate& out, const std::vector<CitySite>& keep_out) {
    bool found = false;
    const auto rank = [&](const Candidate& c) { return min_big > 0 ? c.city_score : c.score; };
    for (const Candidate& c : cands) {
        if (c.patch < min_patch || c.big < min_big || (found && rank(c) <= rank(out))) {
            continue;
        }
        // Other towns keep clear of the main city's plateau (they would grow into it).
        if (std::ranges::any_of(
                keep_out, [&](const CitySite& k) { return k.dist2(c.x, c.y) < (k.radius + 8) * (k.radius + 8); })) {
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
Blob grow(const Grid& g, int cx, int cy, unsigned want, int radius, Rng& rng, bool iso) {
    const int ax = static_cast<int>(rng.range(8, 13));
    const int ay = static_cast<int>(rng.range(8, 13));
    // Ragged outline: the jitter grows with the town, so a city is not a perfect oval either.
    const auto jitter = static_cast<std::uint64_t>(900 + want * 12);
    using Entry = std::tuple<int, int, int>;  // cost, y, x (ties broken by position: deterministic)
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> frontier;
    std::set<std::pair<int, int>> seen;
    const auto push = [&](int x, int y) {
        if (!inside(x, y)) {
            return;
        }
        // A city is round on the screen: distances along the cell axes (u, v); the others are ovals of the array.
        const int dx = iso ? iso_u(x, y) - iso_u(cx, cy) : x - cx;
        const int dy = iso ? iso_v(x, y) - iso_v(cx, cy) : y - cy;
        if (std::abs(dx) > radius || std::abs(dy) > radius || !seen.insert({x, y}).second || g.free[idx(x, y)] == 0 ||
            g.town_of[idx(x, y)] != 0xFF) {
            return;
        }
        const int cost = (dx * ax) * (dx * ax) + (dy * ay) * (dy * ay) + static_cast<int>(rng.below(jitter));
        frontier.emplace(cost, y, x);
    };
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

TownReport apply_towns(editor::Document& doc, const Params& params, std::uint64_t seed,
                       const std::vector<CitySite>& reserved) {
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

    // Free cells in any window by a summed-area table (cities need room, not only a flat 9 x 9 patch).
    std::vector<int> sum((kGridSize + 1) * (kGridSize + 1), 0);
    const auto sum_at = [&](int x, int y) -> int& {
        return sum[static_cast<Index>(y) * (kGridSize + 1) + static_cast<Index>(x)];
    };
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            sum_at(x + 1, y + 1) = sum_at(x, y + 1) + sum_at(x + 1, y) - sum_at(x, y) + g.free[idx(x, y)];
        }
    }
    const auto window = [&](int x, int y, int r) {
        const int x0 = std::max(0, x - r);
        const int y0 = std::max(0, y - r);
        const int x1 = std::min(kGridSize, x + r + 1);
        const int y1 = std::min(kGridSize, y + r + 1);
        return sum_at(x1, y1) - sum_at(x0, y1) - sum_at(x1, y0) + sum_at(x0, y0);
    };

    // Candidate sites: the flat free cells around a cell, near water, plus a random tie-breaker.
    std::vector<Candidate> cands;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            if (g.free[idx(x, y)] == 0) {
                continue;
            }
            const int patch = window(x, y, kWindow);
            const int big = window(x, y, kBigWindow);
            const int bonus = water_bonus(g.water_dist[idx(x, y)]);
            const int score = patch * 8 + bonus + static_cast<int>(rng.below(160));
            const int city_score = big * 4 + bonus + static_cast<int>(rng.below(160));
            cands.push_back({.x = x, .y = y, .patch = patch, .big = big, .score = score, .city_score = city_score});
        }
    }

    // How many cities (large dense towns): the owner's maps hold a few big ones among many small places.
    const unsigned wanted = params.towns;
    unsigned cities = 0;
    switch (params.town_size) {
        case TownSize::small:
            cities = 0;
            break;
        case TownSize::mixed:
            cities = wanted >= 7 ? 2U : (wanted >= 2 ? 1U : 0U);
            break;
        case TownSize::large:
            cities = wanted >= 2 ? std::max(1U, wanted / 3) : 0U;
            break;
    }

    TownReport report;
    std::vector<CitySite> keep_out;  // the main city's plateau once it is placed
    std::vector<TownSite> sites;
    std::vector<Blob> blobs;
    for (unsigned n = 0; n < wanted; ++n) {
        Candidate c;
        bool found = false;
        unsigned size_class = 1;
        unsigned reserved_want = 0;
        int reserved_radius = 0;
        if (n == 0 && cities > 0 && !reserved.empty()) {
            // The main city grows on the plateau the heightfield levelled for it (#449).
            const CitySite& r = reserved.front();
            c = {.x = r.x, .y = r.y, .patch = window(r.x, r.y, kWindow), .big = window(r.x, r.y, kBigWindow)};
            found = g.free[idx(r.x, r.y)] != 0;
            if (found) {
                // About three quarters of the disc (the lattice of streets keeps a part of it open).
                unsigned room = 0;
                for (int y = 0; y < kGridSize; ++y) {
                    for (int x = 0; x < kGridSize; ++x) {
                        room += (g.free[idx(x, y)] != 0 && r.dist2(x, y) <= r.radius * r.radius) ? 1U : 0U;
                    }
                }
                reserved_want = room * (params.city_size == CitySize::large ? 95U : 85U) / 100;
                reserved_radius = r.radius + 2;
                keep_out.push_back(r);
                size_class = 2U;
            }
        }
        if (n < cities && !found) {
            // A city wants room: relax the free area before the spacing.
            for (const int spacing : kSpacing) {
                for (const int big : kMinBig) {
                    found = best_site(cands, sites, spacing, kMinPatch.back(), big, c, keep_out);
                    if (found) {
                        break;
                    }
                }
                if (found) {
                    break;
                }
            }
            size_class = found ? 2U : 1U;
        }
        for (const int spacing : kSpacing) {
            for (const int patch : kMinPatch) {
                if (found) {
                    break;
                }
                found = best_site(cands, sites, spacing, patch, 0, c, keep_out);
            }
            if (found) {
                break;
            }
        }
        if (!found) {
            OA4_LOG_WARN("mapgen", "towns: only {} of {} sites found (no flat land left)", sites.size(), wanted);
            break;
        }
        if (n >= cities) {
            // Villages and towns; the best of them is never a village (the camera goes to the first site).
            switch (params.town_size) {
                case TownSize::small:
                    size_class = rng.chance(1, 5) ? 1 : 0;
                    break;
                case TownSize::large:
                    size_class = rng.chance(1, 4) ? 0 : 1;
                    break;
                case TownSize::mixed:
                    size_class = rng.chance(2, 5) ? 0 : 1;
                    break;
            }
            if (n == 0) {
                size_class = 1;
            }
        }
        const unsigned want = reserved_want > 0 ? reserved_want
                              : size_class == 0 ? static_cast<unsigned>(rng.range(12, 30))
                              : size_class == 1 ? static_cast<unsigned>(rng.range(45, 130))
                                                : static_cast<unsigned>(rng.range(450, 1200));
        Blob blob = grow(g, c.x, c.y, want, reserved_want > 0 ? reserved_radius : kClassRadius[size_class], rng,
                         size_class == 2);
        for (const auto& [x, y] : blob.cells) {
            g.town_of[idx(x, y)] = static_cast<std::uint8_t>(n);
        }
        OA4_LOG_DEBUG("mapgen", "town {}: centre ({}, {}) class {} wanted {} cells got {} (score {}, patch {}, big {})",
                      n, c.x, c.y, size_class, want, blob.cells.size(), c.score, c.patch, c.big);
        sites.push_back({.x = c.x, .y = c.y, .size_class = size_class, .cells = 0, .towers = 0});
        blobs.push_back(std::move(blob));
    }

    // Build: towers in the centre, apartment blocks around them, small houses outside, business buildings and parks
    // in between; a few cells stay open as streets and gardens. Towers go first, so the houses never lie where a
    // tower is planned.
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
    int protected_left = kMaxProtected;
    // The plaza of a city lies at its rim facing the nearest other town: the rail line leaves from there, a core
    // surrounded by buildings and streets would shut it in (#449).
    for (std::size_t t = 0; t < sites.size(); ++t) {
        TownSite& site = sites[t];
        site.plaza_x = site.x + 3;
        site.plaza_y = site.y - 3;
        if (site.size_class != 2) {
            continue;
        }
        int tx = site.x + 40;
        int ty = site.y;
        int best = 1 << 30;
        for (std::size_t o = 0; o < sites.size(); ++o) {
            const int d = std::abs(sites[o].x - site.x) + std::abs(sites[o].y - site.y);
            if (o != t && d < best) {
                best = d;
                tx = sites[o].x;
                ty = sites[o].y;
            }
        }
        const int len = std::max(1, std::max(std::abs(tx - site.x), std::abs(ty - site.y)));
        int rim_x = site.x;
        int rim_y = site.y;
        for (int step = 0; step <= 3 * len; ++step) {
            const int px = site.x + (tx - site.x) * step / len;
            const int py = site.y + (ty - site.y) * step / len;
            if (!inside(px, py) || g.town_of[idx(px, py)] != static_cast<std::uint8_t>(t)) {
                break;
            }
            rim_x = px;
            rim_y = py;
        }
        // Pull back from the rim by about four cells along the ray.
        const int pull = std::min(4, std::max(std::abs(rim_x - site.x), std::abs(rim_y - site.y)));
        const int sx = rim_x == site.x ? 0 : (rim_x > site.x ? 1 : -1);
        const int sy = rim_y == site.y ? 0 : (rim_y > site.y ? 1 : -1);
        const int cx = rim_x - sx * pull * std::abs(tx - site.x) / len;
        const int cy = rim_y - sy * pull * std::abs(ty - site.y) / len;
        site.plaza_x = std::clamp(cx - 2, 1, kGridSize - 8);
        site.plaza_y = std::clamp(cy - 3, 1, kGridSize - 8);
    }
    for (std::size_t t = 0; t < sites.size(); ++t) {
        TownSite& site = sites[t];
        const std::vector<std::pair<int, int>>& cells = blobs[t].cells;
        const auto n = static_cast<unsigned>(cells.size());
        const unsigned tower_cells = site.size_class == 0 ? (rng.chance(1, 3) ? 1U : 0U)
                                     : site.size_class == 1
                                         ? std::max(1U, n / 14)
                                         : n * 35 / 100;  // the core of a city: towers mixed with blocks
        const unsigned block_cells = n * (site.size_class == 0 ? 20U : (site.size_class == 1 ? 40U : 25U)) / 100;
        // Parks: 2 x 2 clusters of the park tool's sprites around seeds in the middle ring of towns and cities.
        std::map<std::pair<int, int>, std::uint8_t> parks;
        if (site.size_class >= 1 && n >= 40) {
            const unsigned seeds = site.size_class == 2 ? std::min(n / 70, 10U) : 1U;
            for (unsigned k = 0; k < seeds; ++k) {
                const auto at = static_cast<unsigned>(rng.range(n / 5, n - 1));
                const auto sprite = static_cast<std::uint8_t>(kParkFirst + rng.below(4));
                for (const auto& [dx, dy] : {std::pair{0, 0}, {1, 0}, {0, 1}, {1, 1}}) {
                    parks[{cells[at].first + dx, cells[at].second + dy}] = sprite;
                }
            }
        }
        const int most_storeys = site.size_class == 2 ? 7 : (site.size_class == 1 ? 4 : 2);
        for (unsigned i = 0; i < n; ++i) {
            const auto [x, y] = cells[i];
            const std::int32_t level = g.info[idx(x, y)].level;
            const auto park = parks.find({x, y});
            const bool is_park = park != parks.end() && i >= tower_cells / 3;
            // Towers: the whole centre of a village or town; in a city a third of the core cells, among the blocks.
            const bool tower_here = i < tower_cells && (site.size_class < 2 || rng.chance(1, 3));
            // Streets: a lattice of free cells outside the centre (sparser in a city, which is mostly built up).
            // A city keeps a plaza next to the core open: room for the stations of the network and for the player.
            const bool plaza = site.size_class == 2 && x - site.plaza_x >= 0 && x - site.plaza_x <= 5 &&
                               y - site.plaza_y >= 0 && y - site.plaza_y <= 5;
            if (plaza) {
                continue;
            }
            if (site.size_class == 2) {
                // A city keeps a regular lattice of streets open; the network stage lays roads on it (#449).
                const int phase = kStreetSpacing / 2;
                const int u = iso_u(x, y) - iso_u(site.x, site.y);
                const int v = iso_v(x, y) - iso_v(site.x, site.y);
                if ((u + 1024 + phase) % kStreetSpacing == 0 || (v + 1024 + phase) % kStreetSpacing == 0) {
                    site.streets.push_back(static_cast<int>(idx(x, y)));
                    continue;
                }
            }
            const bool street = site.size_class != 2 && !is_park && i >= tower_cells + 4 &&
                                ((x - site.x) % 4 == 0 || (y - site.y) % 4 == 0) && rng.chance(2, 3);
            if (street) {
                continue;
            }
            // Storeys fall off from the centre; the roof must stay within level 15 (F-TOWER-RANGE), so high ground
            // gets apartment blocks instead.
            const int most = std::min(13 - level, most_storeys);
            if (tower_here && most >= 1) {
                const int target = static_cast<int>(
                    rng.range(std::min(1, most), std::max(1, most - static_cast<int>(i * 6 / tower_cells))));
                const int built = rng.chance(2, 3) ? target : static_cast<int>(rng.range(0, target));
                const int sprite = 0x98 + static_cast<int>(rng.below(8));
                if (!budget_ok(sprite, level)) {
                    continue;
                }
                // A few towers of the big cities are protected, like the ones the shipped maps start with.
                const bool keep = site.size_class == 2 && protected_left > 0 && i % 9 == 4;
                protected_left -= keep ? 1 : 0;
                run(editor::SetTower{.x = x,
                                     .y = y,
                                     .sprite = sprite,
                                     .built = built,
                                     .target = target,
                                     .growing = 1,
                                     .protect = keep ? 1 : 0},
                    x, y, "tower");
                ++site.towers;
                ++report.tower_cells;
                report.protected_towers += keep ? 1U : 0U;
            } else if (is_park ||
                       (site.size_class >= 1 && i < n * 7 / 10 && rng.chance(1, site.size_class == 2 ? 6U : 8U))) {
                // Park or business building: the ground (houses surface) with the sprite on top.
                const int sprite = is_park ? park->second : kBusiness[rng.below(kBusiness.size())];
                if (!budget_ok(sprite, level)) {
                    continue;
                }
                const editor::SurfacePlan plan =
                    editor::surface_commands(doc.map(), x, y, editor::Surface::open_land, 0, {});
                if (!plan.ok()) {
                    OA4_LOG_ERROR("mapgen", "towns: cell ({}, {}) refused: refusal {}", x, y,
                                  static_cast<int>(plan.refusal));
                    doc.rollback();
                    throw MapgenError(std::format("generator bug: towns refused at ({}, {})", x, y));
                }
                for (const editor::Command& command : plan.commands) {
                    run(command, x, y, "ground");
                }
                run(editor::SetCellSprite{.x = x, .y = y, .level = level, .sprite = sprite}, x, y, "building");
                ++(is_park ? report.park_cells : report.business_cells);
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
                if (near > 64) {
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
            std::min<std::size_t>(grove.size() * 55 / 100, std::clamp<unsigned>(town_cells * 4 / 5, 12, 600));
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
                 "towns: {} of {} placed, {} house, {} apartment, {} tower ({} protected), {} business, {} park, {} "
                 "grove cells, {} skipped by the budget, {} stacks in use",
                 report.towns.size(), wanted, report.house_cells, report.apartment_cells, report.tower_cells,
                 report.protected_towers, report.business_cells, report.park_cells, report.grove_cells,
                 report.skipped_budget, report.stacks_in_use);
    return report;
}

}  // namespace oa4::mapgen
