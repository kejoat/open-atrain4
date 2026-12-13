#include "oa4/mapgen/heightfield.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <queue>
#include <utility>

#include "noise.hpp"
#include "oa4/core/log.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/editor/terrain.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/random.hpp"

namespace oa4::mapgen {

namespace {

namespace terrain = editor::terrain;
using noise::fbm;
using noise::value_noise;

constexpr int kLand = editor::kGroundHeight;  // 12: corners at or above are land
constexpr int kShallow = 8;                   // water depths (quarters), all below kLand and 4 apart
constexpr int kMid = 4;
constexpr int kDeep = 0;
constexpr int kRiverHeight = kShallow;
constexpr int kEdgeBand = 8;  // cells over which land falls to sea at the edge of the used box

std::size_t at(int x, int y) noexcept {
    return static_cast<std::size_t>(y) * kGridSize + static_cast<std::size_t>(x);
}

bool inside_grid(int x, int y) noexcept {
    return x >= 0 && y >= 0 && x < kGridSize && y < kGridSize;
}

std::int64_t isqrt(std::int64_t v) noexcept {
    std::int64_t r = 0;
    while ((r + 1) * (r + 1) <= v) {
        ++r;
    }
    return r;
}

// The land corner above the sea level: units of the elevation field e (0..~1000).
struct Shape {
    int hills_levels = 5;    // highest hill in levels (4 quarters) above the ground
    int period = 40;         // lowest noise frequency in cells
    int noise_weight = 450;  // of 1024: how much the noise (against the region mask) shapes the land
};

Shape shape_for(const Params& p) {
    Shape s;
    switch (p.hills) {
        case Hills::flat:
            s.hills_levels = 0;
            break;
        case Hills::gentle:
            s.hills_levels = 2;
            break;
        case Hills::medium:
            s.hills_levels = 5;
            break;
        case Hills::steep:
            s.hills_levels = 8;
            break;
    }
    switch (p.region) {
        case Region::island:
            s.noise_weight = 480;
            s.period = 36;
            break;
        case Region::coast:
            s.noise_weight = 700;
            s.period = 44;
            break;
        case Region::inland:
            s.noise_weight = 900;
            s.period = 48;
            break;
        case Region::archipelago:
            s.noise_weight = 930;
            s.period = 20;
            break;
        case Region::river_valley:
            s.noise_weight = 760;  // troughs of the noise, not the valley floor, take the extra water (#435)
            s.period = 30;
            break;
    }
    return s;
}

constexpr std::int64_t kOffset = 16 * 512;  // keeps the warped positions positive

// The random draws of the elevation stage; the valley river (carve) needs the same axis as the valley floor.
struct Draws {
    std::uint64_t seed_n = 0;
    std::uint64_t seed_wx = 0;
    std::uint64_t seed_wy = 0;
    std::uint64_t seed_v = 0;
    int side = 0;           // coast: which side is the sea
    bool across_x = false;  // river valley: direction of the valley
};

Draws draws_of(std::uint64_t seed) {
    Rng rng(sub_seed(seed, Stage::heights));
    Draws d;
    d.seed_n = rng.next();
    d.seed_wx = rng.next();
    d.seed_wy = rng.next();
    d.seed_v = rng.next();
    d.side = static_cast<int>(rng.below(4));
    d.across_x = rng.chance(1, 2);
    return d;
}

// River valley: how far the valley axis lies from the middle of the box (in 1/1000 of the box), per cell along it.
// Bends of about 14 cells: a meandering river, not a straight canal.
std::int64_t valley_bend(const Draws& d, int along_cell) noexcept {
    return (fbm(d.seed_n, along_cell * 16 + kOffset, 16 * 64, 16, 3, 1) - 512) * 380 / 512;
}

// The elevation field of the corner points (the quantile of this field gives the sea level) and the region mask.
std::vector<std::int32_t> elevation(const Params& p, std::uint64_t seed, const Box& box, const Shape& shape) {
    const Draws dr = draws_of(seed);
    const std::uint64_t seed_wx = dr.seed_wx;
    const std::uint64_t seed_wy = dr.seed_wy;
    const std::uint64_t seed_v = dr.seed_v;
    const int side = dr.side;
    const bool across_x = dr.across_x;
    const bool edge_falloff =
        box.x1 - box.x0 < kGridSize || p.region == Region::island || p.region == Region::archipelago;

    const std::int64_t cx2 = box.x0 + box.x1;  // doubled centre
    const std::int64_t cy2 = box.y0 + box.y1;
    const std::int64_t half_w = std::max(1, box.x1 - box.x0);
    const std::int64_t half_h = std::max(1, box.y1 - box.y0);
    std::vector<std::int32_t> e(kGridCells, 0);
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const std::int64_t u = (2 * x - cx2) * 1000 / half_w;  // -1000..1000 across the box
            const std::int64_t v = (2 * y - cy2) * 1000 / half_h;
            const std::int64_t wx = (fbm(seed_wx, x * 16 + kOffset, y * 16 + kOffset, 24, 2) - 512) * 96 / 512;
            const std::int64_t wy = (fbm(seed_wy, x * 16 + kOffset, y * 16 + kOffset, 24, 2) - 512) * 96 / 512;
            const std::int64_t n =
                fbm(seed_v, x * 16 + kOffset + wx, y * 16 + kOffset + wy, shape.period, 5, 1) * 1000 / 1024;
            std::int64_t m = 0;  // region mask 0..1000
            switch (p.region) {
                case Region::island: {
                    const std::int64_t d = isqrt(u * u + v * v);
                    m = std::clamp<std::int64_t>(1000 - d * 1000 / 1050, 0, 1000);
                    break;
                }
                case Region::coast: {
                    const std::int64_t along = side == 0   ? u
                                               : side == 1 ? -u
                                               : side == 2 ? v
                                                           : -v;  // + = toward the sea
                    m = std::clamp<std::int64_t>(560 - along * 620 / 1000, 0, 1000);
                    break;
                }
                case Region::inland: {
                    const std::int64_t d = isqrt(u * u + v * v);
                    m = std::clamp<std::int64_t>(700 - d / 4, 0, 1000);
                    break;
                }
                case Region::archipelago: {
                    const std::int64_t d = isqrt(u * u + v * v);
                    m = std::clamp<std::int64_t>(600 - d * 120 / 1000, 0, 1000);
                    break;
                }
                case Region::river_valley: {
                    // A plain along a meandering axis (the river is carved there later), rising to hills on both sides.
                    const std::int64_t across = across_x ? u : v;
                    const int along_cell = across_x ? y : x;
                    const std::int64_t off = std::abs(across - valley_bend(dr, along_cell));
                    // The floor is no lower than the noise troughs next to it: extra water share becomes lakes off the
                    // river, not a wider river (#435).
                    m = std::clamp<std::int64_t>(430 + off * 600 / 1000, 0, 1000);
                    break;
                }
            }
            std::int64_t value = (n * shape.noise_weight + m * (1024 - shape.noise_weight)) / 1024;
            const int dbox = std::min({x - box.x0, box.x1 - x, y - box.y0, box.y1 - y});
            if (dbox < 0) {
                value = 0;
            } else if (edge_falloff && dbox < kEdgeBand) {
                const std::int64_t t = dbox * 1024 / kEdgeBand;
                value = value * (t * t * (3 * 1024 - 2 * t) / (1024 * 1024)) / 1024;
            }
            e[at(x, y)] = static_cast<std::int32_t>(value);
        }
    }
    // One box-blur pass takes the pixel noise out of the field and leaves the ridges.
    for (int pass = 0; pass < 1; ++pass) {
        std::vector<std::int32_t> b = e;
        for (int y = 1; y < kGridSize - 1; ++y) {
            for (int x = 1; x < kGridSize - 1; ++x) {
                std::int32_t sum = 2 * e[at(x, y)];
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        sum += e[at(x + dx, y + dy)];
                    }
                }
                b[at(x, y)] = sum / 11;
            }
        }
        e = std::move(b);
    }
    return e;
}

// Corner points that share a cell with (x, y) along the cell's edges (hex-like neighbourhood).
int neighbours_of(int x, int y, std::array<std::pair<int, int>, 6>& out) noexcept {
    const int shift = y & 1;
    const std::array<std::pair<int, int>, 6> all{{{x - 1, y},
                                                  {x + 1, y},
                                                  {x - 1 + shift, y - 1},
                                                  {x + shift, y - 1},
                                                  {x - 1 + shift, y + 1},
                                                  {x + shift, y + 1}}};
    int n = 0;
    for (const auto& q : all) {
        if (inside_grid(q.first, q.second)) {
            out[static_cast<std::size_t>(n++)] = q;
        }
    }
    return n;
}

struct Quantiser {
    const std::vector<std::int32_t>* e = nullptr;
    const Box* box = nullptr;
    int emax = 0;
    int levels = 0;
};

// Sea level `t`: heights of all corner points from the elevation field (land in whole levels so that there are
// plateaus to build on, shallow water at the coast, deeper further out).
//
// Hills rise by one quarter per corner step at most and never stall on a slope: the noise ramp only caps the height
// (ridges and summits), the slope itself follows the corner distance from the foot (#435), so a hill reads as one
// smooth ramp like the shipped ones instead of a stack of contour terraces.
std::vector<std::uint8_t> quantise(const Quantiser& q, int t) {
    std::vector<std::uint8_t> h(kGridCells, kDeep);
    std::vector<int> cap(kGridCells, 0);  // rise the noise allows, in quarters
    const int span = std::max(1, q.emax - t);
    const int flat = span / 4;  // the first quarter above the sea is the plain at ground level
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const int d = (*q.e)[at(x, y)] - t;
            int value = kDeep;
            if (d >= 0) {
                const int quarters = q.levels * 4 * 5 / 4;  // a little taller than wanted: the slope limit trims it
                // Linear from the plain to the top: ridges and peaks instead of one flat plateau.
                const std::int64_t ramp = std::clamp<std::int64_t>(
                    d < flat ? 0 : static_cast<std::int64_t>(d - flat) * 1024 / (span - flat + 1), 0, 1024);
                cap[at(x, y)] = static_cast<int>(ramp * quarters / 1024);
                value = kLand;
            } else {
                value = -d <= 70 ? kShallow : -d <= 170 ? kMid : kDeep;
            }
            h[at(x, y)] = static_cast<std::uint8_t>(value);
        }
    }
    // Corner distance from the foot (water or plain), by breadth-first search over the cell neighbourhood.
    std::vector<int> dist(kGridCells, -1);
    std::queue<std::pair<int, int>> todo;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            if (cap[at(x, y)] == 0) {
                dist[at(x, y)] = 0;
                todo.emplace(x, y);
            }
        }
    }
    while (!todo.empty()) {
        const auto [x, y] = todo.front();
        todo.pop();
        std::array<std::pair<int, int>, 6> nb{};
        const int n = neighbours_of(x, y, nb);
        for (int i = 0; i < n; ++i) {
            const auto [nx, ny] = nb[static_cast<std::size_t>(i)];
            if (dist[at(nx, ny)] < 0) {
                dist[at(nx, ny)] = dist[at(x, y)] + 1;
                todo.emplace(nx, ny);
            }
        }
    }
    for (std::size_t i = 0; i < kGridCells; ++i) {
        if (cap[i] > 0) {
            h[i] = static_cast<std::uint8_t>(kLand + std::min(cap[i], dist[i]));
        }
    }
    return h;
}

// Rivers: from higher land down to the water, a cheapest path over the corner points (uphill costs more, a little
// random jitter for bends), carved as a 3-point wide channel. Returns the number carved.
unsigned carve_rivers(std::vector<std::uint8_t>& h, const std::vector<std::int32_t>& e, const Box& box, unsigned count,
                      std::uint64_t seed) {
    if (count == 0) {
        return 0;
    }
    Rng rng(sub_seed(seed, Stage::water));
    // Meanders: a coarse noise (bends of 5..9 cells) plus a little per-point jitter, so the cheapest path winds.
    const std::uint64_t bend_seed = rng.next();
    std::vector<std::uint8_t> jitter(kGridCells);
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const std::int64_t coarse = fbm(bend_seed, x * 16 + 16 * 64, y * 16 + 16 * 64, 9, 2, 1);  // 0..1023
            jitter[at(x, y)] =
                static_cast<std::uint8_t>(coarse * 150 / 1024 + static_cast<std::int64_t>(rng.below(12)));
        }
    }
    constexpr int kMinLength = 14;
    unsigned carved = 0;
    for (unsigned r = 0; r < count; ++r) {
        for (int attempt = 0; attempt < 12; ++attempt) {
            std::vector<std::size_t> sources;
            for (int y = box.y0 + 6; y < box.y1 - 6; ++y) {
                for (int x = box.x0 + 6; x < box.x1 - 6; ++x) {
                    if (h[at(x, y)] >= kLand && h[at(x, y)] <= kLand + 16) {
                        sources.push_back(at(x, y));
                    }
                }
            }
            if (sources.empty()) {
                return carved;
            }
            const std::size_t src = sources[rng.below(sources.size())];
            // Dijkstra to the nearest water corner.
            constexpr std::int64_t kInf = 1LL << 60;
            std::vector<std::int64_t> dist(kGridCells, kInf);
            std::vector<std::int32_t> prev(kGridCells, -1);
            using Item = std::pair<std::int64_t, std::size_t>;
            std::priority_queue<Item, std::vector<Item>, std::greater<>> queue;
            dist[src] = 0;
            queue.emplace(0, src);
            std::size_t goal = kGridCells;
            while (!queue.empty()) {
                const auto [cost, cur] = queue.top();
                queue.pop();
                if (cost > dist[cur]) {
                    continue;
                }
                if (h[cur] < kLand) {
                    goal = cur;
                    break;
                }
                std::array<std::pair<int, int>, 6> nb{};
                const int cx = static_cast<int>(cur % kGridSize);
                const int cy = static_cast<int>(cur / kGridSize);
                const int n = neighbours_of(cx, cy, nb);
                for (int i = 0; i < n; ++i) {
                    const auto [nx, ny] = nb[static_cast<std::size_t>(i)];
                    const std::size_t idx = at(nx, ny);
                    const std::int64_t step = 10 + jitter[idx] + 4 * std::max(0, e[idx] - e[cur]);
                    if (cost + step < dist[idx]) {
                        dist[idx] = cost + step;
                        prev[idx] = static_cast<std::int32_t>(cur);
                        queue.emplace(dist[idx], idx);
                    }
                }
            }
            if (goal == kGridCells) {
                continue;
            }
            std::vector<std::size_t> path;
            for (std::int32_t p = static_cast<std::int32_t>(goal); p >= 0; p = prev[static_cast<std::size_t>(p)]) {
                path.push_back(static_cast<std::size_t>(p));
            }
            if (path.size() < kMinLength) {
                continue;
            }
            // Meanders: the cheapest path is nearly straight, so every point is moved sideways by a smooth noise
            // (zero at both ends, so the mouth and the source stay put) and the points are joined again.
            const int len = static_cast<int>(path.size());
            const auto point = [&](int i) {
                return std::pair{static_cast<int>(path[static_cast<std::size_t>(i)] % kGridSize),
                                 static_cast<int>(path[static_cast<std::size_t>(i)] / kGridSize)};
            };
            std::pair<int, int> last{-1, -1};
            const auto dig = [&](int px, int py) {
                std::array<std::pair<int, int>, 6> nb{};
                const int n = neighbours_of(px, py, nb);
                h[at(px, py)] = std::min<std::uint8_t>(h[at(px, py)], kRiverHeight);
                for (int i = 0; i < n; ++i) {
                    const auto [nx, ny] = nb[static_cast<std::size_t>(i)];
                    if (box.contains(nx, ny)) {
                        h[at(nx, ny)] = std::min<std::uint8_t>(h[at(nx, ny)], kRiverHeight);
                    }
                }
            };
            for (int i = 0; i < len; ++i) {
                const auto [px, py] = point(i);
                const auto [ax, ay] = point(std::max(0, i - 4));
                const auto [bx, by] = point(std::min(len - 1, i + 4));
                const std::int64_t dx = bx - ax;
                const std::int64_t dy = by - ay;
                const std::int64_t norm = std::max<std::int64_t>(1, isqrt(dx * dx + dy * dy));
                const std::int64_t taper = std::min<std::int64_t>({i, len - 1 - i, 10}) * 1024 / 10;
                const std::int64_t amplitude = 16 * 16;  // cells * 16
                const std::int64_t swing =
                    (fbm(bend_seed, i * 16 + 16 * 512, 16 * 7, 12, 2, 1) - 512) * amplitude / 512 * taper / 1024;
                int qx = static_cast<int>(px + (-dy * swing) / (norm * 16));
                int qy = static_cast<int>(py + (dx * swing) / (norm * 16));
                qx = std::clamp(qx, box.x0 + 2, box.x1 - 3);
                qy = std::clamp(qy, box.y0 + 2, box.y1 - 3);
                if (i == 0 || i == len - 1) {
                    qx = px;
                    qy = py;
                }
                if (last.first >= 0) {  // join to the previous point in unit steps
                    int cx = last.first;
                    int cy = last.second;
                    while (cx != qx || cy != qy) {
                        cx += (qx > cx) - (qx < cx);
                        cy += (qy > cy) - (qy < cy);
                        dig(cx, cy);
                    }
                } else {
                    dig(qx, qy);
                }
                last = {qx, qy};
            }
            ++carved;
            break;
        }
    }
    return carved;
}

// Lakes of a river valley stay narrow (#460; only up to 30 percent water, above that the valley floods anyway). The
// valley floor is only slightly lower than the noise around it, so the sea-level quantile floods its troughs. Every
// cell that this cap turns back into land is made up for by the sea-level search raising the level, which floods more
// of the floor: with a loose cap the water settles into chains of basins just under the cap, wide as a lake. Water
// further than `kMaxDepth` corners from the shore (3: channels of at most 7 cells across, the main river is 3) becomes
// land (marsh and meadow); the share is then made up by more channels, braids and small ponds, not by wider water.
void narrow_lakes(std::vector<std::uint8_t>& h, const Box& box) {
    constexpr int kMaxDepth = 3;
    std::vector<int> dist(kGridCells, -1);
    std::queue<std::pair<int, int>> todo;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            if (h[at(x, y)] >= kLand || !box.contains(x, y)) {
                dist[at(x, y)] = 0;
                todo.emplace(x, y);
            }
        }
    }
    while (!todo.empty()) {
        const auto [x, y] = todo.front();
        todo.pop();
        std::array<std::pair<int, int>, 6> nb{};
        const int n = neighbours_of(x, y, nb);
        for (int i = 0; i < n; ++i) {
            const auto [nx, ny] = nb[static_cast<std::size_t>(i)];
            if (dist[at(nx, ny)] < 0) {
                dist[at(nx, ny)] = dist[at(x, y)] + 1;
                todo.emplace(nx, ny);
            }
        }
    }
    for (std::size_t i = 0; i < kGridCells; ++i) {
        if (h[i] < kLand && dist[i] > kMaxDepth) {
            h[i] = kLand;
        }
    }
}

// River valley: the river runs along the valley axis from one edge of the box to the other (3 points wide).
unsigned carve_valley_river(std::vector<std::uint8_t>& h, const Draws& d, const Box& box) {
    const int a0 = d.across_x ? box.y0 : box.x0;
    const int a1 = d.across_x ? box.y1 : box.x1;
    const int c0 = d.across_x ? box.x0 : box.y0;
    const int c1 = d.across_x ? box.x1 : box.y1;
    const std::int64_t span = std::max(1, c1 - c0);
    const auto centre = [&](int a) {
        const std::int64_t across_u = valley_bend(d, a);  // -1000..1000 over the box
        return static_cast<int>(std::clamp<std::int64_t>(c0 + (across_u + 1000) * span / 2000, c0 + 2, c1 - 3));
    };
    const auto dig = [&](int c, int a) {
        const int x = d.across_x ? c : a;
        const int y = d.across_x ? a : c;
        std::array<std::pair<int, int>, 6> nb{};
        const int n = neighbours_of(x, y, nb);
        h[at(x, y)] = std::min<std::uint8_t>(h[at(x, y)], kRiverHeight);
        for (int i = 0; i < n; ++i) {
            const auto [nx, ny] = nb[static_cast<std::size_t>(i)];
            h[at(nx, ny)] = std::min<std::uint8_t>(h[at(nx, ny)], kRiverHeight);
        }
    };
    int prev = centre(a0);
    for (int a = a0; a < a1; ++a) {
        const int c = centre(a);
        const int step = c > prev ? 1 : -1;
        for (int k = prev; k != c; k += step) {  // no gaps between the rows
            dig(k, a);
        }
        dig(c, a);
        prev = c;
    }
    return 1;
}

// Brings every cell within the 4-quarter spread without changing what is land and what is water: a land corner is
// lowered (never below the ground), a water corner is raised (never to the ground). Terminates because every corner
// moves in one direction only.
void relax(std::vector<std::uint8_t>& h) {
    for (int pass = 0; pass < 512; ++pass) {
        bool changed = false;
        for (int y = 0; y < kGridSize; ++y) {
            for (int x = 0; x < kGridSize; ++x) {
                const auto corners = terrain::cell_corners(x, y);
                int lo = 255;
                std::size_t lo_i = 0;
                for (const auto& c : corners) {
                    if (h[at(c.x, c.y)] < lo) {
                        lo = h[at(c.x, c.y)];
                        lo_i = at(c.x, c.y);
                    }
                }
                for (const auto& c : corners) {
                    const std::size_t i = at(c.x, c.y);
                    if (h[i] - lo <= editor::kMaxCornerSpread) {
                        continue;
                    }
                    const int high = h[i];
                    if (high >= kLand) {
                        const int lowered = std::max(lo + editor::kMaxCornerSpread, kLand);
                        h[i] = static_cast<std::uint8_t>(lowered);
                        if (lowered - lo > editor::kMaxCornerSpread) {  // stopped at the ground: raise the water below
                            h[lo_i] = static_cast<std::uint8_t>(lowered - editor::kMaxCornerSpread);
                        }
                    } else {  // water above water: raise the lowest (it stays below the ground)
                        h[lo_i] = static_cast<std::uint8_t>(high - editor::kMaxCornerSpread);
                    }
                    changed = true;
                }
            }
        }
        if (!changed) {
            return;
        }
    }
    OA4_LOG_WARN("mapgen", "heightfield: relaxation did not settle after 512 passes");
}

unsigned count_water_permille(const std::vector<std::uint8_t>& h, const Box& box) {
    unsigned water = 0;
    unsigned total = 0;
    for (int y = box.y0; y < box.y1; ++y) {
        for (int x = box.x0; x < box.x1; ++x) {
            ++total;
            bool any_low = false;
            for (const auto& c : terrain::cell_corners(x, y)) {
                any_low = any_low || h[at(c.x, c.y)] < kLand;
            }
            water += any_low ? 1 : 0;
        }
    }
    return total == 0 ? 0 : water * 1000 / total;
}

struct Candidate {
    std::vector<std::uint8_t> h{};
    unsigned rivers = 0;
    unsigned permille = 0;
};

Candidate build(const Quantiser& q, const std::vector<std::int32_t>& e, const Box& box, int t, unsigned rivers,
                std::uint64_t seed, bool valley, bool narrow) {
    Candidate c;
    c.h = quantise(q, t);
    if (valley && rivers > 0) {
        if (narrow) {
            narrow_lakes(c.h, box);
        }
        c.rivers = carve_valley_river(c.h, draws_of(seed), box);
        rivers = rivers - 1;
    }
    c.rivers += carve_rivers(c.h, e, box, rivers, seed);
    relax(c.h);
    c.permille = count_water_permille(c.h, box);
    return c;
}

// The main city's plateau (#449): the disc of the box with the most land corners (a little water around it is a
// bonus) is levelled to the ground height, with a slope of one quarter per cell around it. Only land is lowered, so
// the water share and the rivers stay as they were. Returns false when the box is too small for a city.
bool reserve_city(std::vector<std::uint8_t>& h, const Box& box, std::uint64_t seed, CitySize city_size, CitySite& out) {
    const int size = std::min(box.x1 - box.x0, box.y1 - box.y0);
    // Share of the box per size (#449); along the cell axes the disc spans 1.4 radius rows and 0.7 radius columns, so
    // the radius is capped to keep the disc inside the box (about a third of the box at most).
    const int cap = (size / 2 - 2) * 100 / 142;
    const auto radius_for = [&](CitySize s) {
        const int percent = s == CitySize::small ? 14 : (s == CitySize::large ? 40 : 28);
        return std::min(size * percent / 100, cap);
    };
    const int medium_radius = radius_for(CitySize::medium);
    if (radius_for(city_size) < 10 || medium_radius < 10) {
        return false;
    }
    // Summed-area tables of land and water corners.
    constexpr int kW = kGridSize + 1;
    std::vector<int> land(static_cast<std::size_t>(kW) * kW, 0);
    std::vector<int> wet(static_cast<std::size_t>(kW) * kW, 0);
    const auto sat = [](std::vector<int>& t, int x, int y) -> int& {
        return t[static_cast<std::size_t>(y) * kW + static_cast<std::size_t>(x)];
    };
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const bool is_land = h[at(x, y)] >= kLand;
            sat(land, x + 1, y + 1) = sat(land, x, y + 1) + sat(land, x + 1, y) - sat(land, x, y) + (is_land ? 1 : 0);
            sat(wet, x + 1, y + 1) = sat(wet, x, y + 1) + sat(wet, x + 1, y) - sat(wet, x, y) + (is_land ? 0 : 1);
        }
    }
    const auto sum = [&](std::vector<int>& t, int cx, int cy, int rx, int ry) {
        const int x0 = std::max(0, cx - rx);
        const int y0 = std::max(0, cy - ry);
        const int x1 = std::min(kGridSize, cx + rx + 1);
        const int y1 = std::min(kGridSize, cy + ry + 1);
        return sat(t, x1, y1) - sat(t, x0, y1) - sat(t, x1, y0) + sat(t, x0, y0);
    };
    const auto dry = [&](int x, int y) {
        for (const auto& c : terrain::cell_corners(x, y)) {
            if (h[at(c.x, c.y)] < kLand) {
                return false;
            }
        }
        return true;
    };
    // Land the city can use: the dry cells of the disc connected to its centre (the city grows contiguously from
    // there, so land cut off by water does not count).
    const auto disc_set = [&](const CitySite& c, int& n) {
        const int r2 = c.radius * c.radius;
        std::vector<char> seen(static_cast<std::size_t>(kGridSize) * kGridSize, 0);
        n = 0;
        if (!dry(c.x, c.y)) {
            return seen;
        }
        std::vector<std::pair<int, int>> todo{{c.x, c.y}};
        seen[static_cast<std::size_t>(c.y) * kGridSize + static_cast<std::size_t>(c.x)] = 1;
        while (!todo.empty()) {
            const auto [x, y] = todo.back();
            todo.pop_back();
            ++n;
            for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                const int nx = x + dx;
                const int ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= kGridSize || ny >= kGridSize || c.dist2(nx, ny) > r2 || !dry(nx, ny)) {
                    continue;
                }
                char& s = seen[static_cast<std::size_t>(ny) * kGridSize + static_cast<std::size_t>(nx)];
                if (s == 0) {
                    s = 1;
                    todo.emplace_back(nx, ny);
                }
            }
        }
        return seen;
    };
    const auto disc_land = [&](const CitySite& c) {
        int n = 0;
        (void)disc_set(c, n);
        return n;
    };
    // Best site for a disc of this radius: the window of about the disc's size with the most land corners (a little
    // water around it is a bonus). Returns false when the window does not fit the box.
    const auto pick = [&](int radius, CitySite& site) {
        const int half_rows = std::min(radius * 3 / 2 + 2, size / 2 - 4);
        const int half_cols = radius * 4 / 5 + 1;
        const int lo_x = box.x0 + half_cols + 2;
        const int hi_x = box.x1 - half_cols - 3;
        const int lo_y = box.y0 + half_rows + 2;
        const int hi_y = box.y1 - half_rows - 3;
        if (hi_x < lo_x || hi_y < lo_y) {
            return false;
        }
        Rng rng(sub_seed(seed, Stage::heights, 1));
        long long best = -1;
        for (int y = lo_y; y <= hi_y; ++y) {
            for (int x = lo_x; x <= hi_x; ++x) {
                const int on_land = sum(land, x, y, half_cols, half_rows);
                const int near_water = std::min(sum(wet, x, y, half_cols + 8, half_rows + 8), 900);
                const long long score = static_cast<long long>(on_land) * 8 + near_water +
                                        static_cast<long long>(rng.below(static_cast<std::uint64_t>(radius) * 12));
                if (!dry(x, y)) {  // the city grows from its centre: water there wastes the plateau (#464)
                    continue;
                }
                if (score > best) {
                    best = score;
                    site = {.x = x, .y = y, .radius = radius};
                }
            }
        }
        return true;
    };
    CitySite medium;
    if (!pick(medium_radius, medium)) {
        return false;
    }
    out = medium;
    const int medium_land = disc_land(medium);
    // The size must stay monotone (#464): water can cut a bigger disc so that it holds less usable land than the medium
    // one. Large shrinks only as far as needed to hold clearly more land (down to the medium disc itself), small never
    // gets more land than medium (else it takes the medium site).
    if (city_size == CitySize::large) {
        for (int r = std::max(radius_for(CitySize::large), medium_radius); r > medium_radius; r -= 2) {
            CitySite c;
            if (pick(r, c) && disc_land(c) * 100 >= medium_land * 125) {
                out = c;
                break;
            }
        }
    } else if (city_size == CitySize::small) {
        const int r = radius_for(CitySize::small);
        CitySite c;
        out = pick(r, c) && disc_land(c) * 100 <= medium_land * 60
                  ? c
                  : CitySite{.x = medium.x, .y = medium.y, .radius = r};
    }
    const int radius = out.radius;
    const int r2 = radius * radius;
    // Only the part of the disc the city can reach is levelled (#469): land across water or behind a ridge of the
    // disc keeps its terrain instead of becoming a bare empty plateau. The skirt follows the levelled part.
    int reached = 0;
    const std::vector<char> level_cell = disc_set(out, reached);
    const auto near_level = [&](int x, int y) {
        for (int dy = -6; dy <= 6; ++dy) {
            for (int dx = -6; dx <= 6; ++dx) {
                const int nx = x + dx;
                const int ny = y + dy;
                if (nx >= 0 && ny >= 0 && nx < kGridSize && ny < kGridSize &&
                    level_cell[static_cast<std::size_t>(ny) * kGridSize + static_cast<std::size_t>(nx)] != 0) {
                    return std::max(std::abs(dx), std::abs(dy));
                }
            }
        }
        return 0;
    };
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            std::uint8_t& v = h[at(x, y)];
            const int d2 = out.dist2(x, y);
            if (v < kLand || d2 > (radius + 6) * (radius + 6)) {
                continue;
            }
            if (level_cell[static_cast<std::size_t>(y) * kGridSize + static_cast<std::size_t>(x)] != 0) {
                v = kLand;
            } else if (d2 > r2) {
                const int d = near_level(x, y);
                if (d > 0) {
                    v = static_cast<std::uint8_t>(std::min<int>(v, kLand + d));
                }
            }
        }
    }
    relax(h);
    OA4_LOG_INFO("mapgen", "heightfield: city plateau at ({}, {}) radius {}", out.x, out.y, radius);
    return true;
}

}  // namespace

Box extent_box(unsigned extent_percent) noexcept {
    const int size = std::clamp(static_cast<int>(extent_percent) * kGridSize / 100, 16, kGridSize);
    const int x0 = (kGridSize - size) / 2;
    return {.x0 = x0, .y0 = x0, .x1 = x0 + size, .y1 = x0 + size};
}

bool Heightfield::water_cell(int x, int y) const noexcept {
    for (const auto& c : terrain::cell_corners(x, y)) {
        if (height(c.x, c.y) < kLand) {
            return true;
        }
    }
    return false;
}

bool Heightfield::open_water_cell(int x, int y) const noexcept {
    for (const auto& c : terrain::cell_corners(x, y)) {
        if (height(c.x, c.y) >= kLand) {
            return false;
        }
    }
    return true;
}

unsigned Heightfield::water_permille() const noexcept {
    return count_water_permille(heights, box);
}

std::size_t spread_violations(const Heightfield& hf) {
    std::size_t bad = 0;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            int lo = 255;
            int hi = 0;
            for (const auto& c : terrain::cell_corners(x, y)) {
                lo = std::min(lo, hf.height(c.x, c.y));
                hi = std::max(hi, hf.height(c.x, c.y));
            }
            bad += hi - lo > editor::kMaxCornerSpread ? 1 : 0;
        }
    }
    return bad;
}

Heightfield make_heightfield(const Params& params, std::uint64_t seed) {
    OA4_LOG_SCOPE("mapgen::make_heightfield", "seed={} region={} water={} hills={} rivers={}", seed,
                  to_string(params.region), params.water_share, to_string(params.hills), params.rivers);
    Heightfield hf;
    hf.box = extent_box(params.extent);
    const Shape shape = shape_for(params);
    const std::vector<std::int32_t> e = elevation(params, seed, hf.box, shape);
    int emin = 1 << 30;
    int emax = 0;
    for (int y = hf.box.y0; y < hf.box.y1; ++y) {
        for (int x = hf.box.x0; x < hf.box.x1; ++x) {
            emin = std::min(emin, e[at(x, y)]);
            emax = std::max(emax, e[at(x, y)]);
        }
    }
    const Quantiser q{.e = &e, .box = &hf.box, .emax = emax, .levels = shape.hills_levels};
    const unsigned want = params.water_share * 10;

    Candidate best;
    if (params.water_share == 0) {
        hf.sea_threshold = emin - 1;  // everything is land, no river has a mouth
        best = build(q, e, hf.box, hf.sea_threshold, 0, seed, false, false);
    } else {
        // Sea level = the quantile of the field that gives the wanted water share (bisection: the share rises with it).
        int lo = emin - 1;
        int hi = emax;
        unsigned best_error = ~0U;
        for (int i = 0; i < 16 && lo < hi; ++i) {
            const int mid = lo + (hi - lo) / 2;
            Candidate c = build(q, e, hf.box, mid, params.rivers, seed, params.region == Region::river_valley,
                                params.water_share <= 30);
            const unsigned share = c.permille;
            const unsigned error = share > want ? share - want : want - share;
            if (error < best_error) {
                best_error = error;
                best = std::move(c);
                hf.sea_threshold = mid;
            }
            if (error == 0) {
                break;
            }
            if (share < want) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
    }
    hf.heights = std::move(best.h);
    hf.rivers = best.rivers;
    if (params.towns >= 2 &&
        params.town_size != TownSize::small) {  // independent of opt_towns: same terrain with towns off
        CitySite site;
        if (reserve_city(hf.heights, hf.box, seed, params.city_size, site)) {
            hf.cities.push_back(site);
        }
    }
    OA4_LOG_INFO("mapgen",
                 "heightfield: sea threshold {}, water {} permille (wanted {}), {} river(s), {} spread violations",
                 hf.sea_threshold, hf.water_permille(), want, hf.rivers, spread_violations(hf));
    return hf;
}

namespace {

// The cell stacks the shipped maps have (levels 0..2 are the underground, level 3 the ground): the terrain tool keeps
// soil on slopes, but the original leaves the ground level empty there and draws the slope from the heights; shore
// cells (some corners on land) carry the water sprite like open water; water depth decides the soil below it.
std::array<std::uint8_t, 16> wanted_stack(const Heightfield& hf, int x, int y) {
    constexpr std::uint8_t kEmpty = 0xFF;
    std::array<std::uint8_t, 16> s{};
    s.fill(kEmpty);
    int lo = 255;
    int hi = 0;
    for (const auto& c : terrain::cell_corners(x, y)) {
        lo = std::min(lo, hf.height(c.x, c.y));
        hi = std::max(hi, hf.height(c.x, c.y));
    }
    if (lo < kLand) {
        for (int l = 0; l < lo / 4; ++l) {
            s[static_cast<std::size_t>(l)] = editor::kSoil;
        }
        s[3] = static_cast<std::uint8_t>(editor::kWaterSprite);
        return s;
    }
    for (int l = 0; l < 3; ++l) {
        s[static_cast<std::size_t>(l)] = editor::kSoil;
    }
    if (hi == lo) {
        const int level = lo / 4;
        for (int l = 3; l < level; ++l) {
            s[static_cast<std::size_t>(l)] = editor::kSoil;
        }
        s[static_cast<std::size_t>(level)] =
            static_cast<std::uint8_t>(editor::surface_sprite(editor::Surface::open_land));
    }
    return s;
}

template <class RunSprite>
void finish_stacks(editor::Document& doc, const Heightfield& hf, RunSprite&& run_sprite) {
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const auto want = wanted_stack(hf, x, y);
            for (int l = 0; l < 16; ++l) {
                if (doc.map().cell_sprite(x, y, l) != want[static_cast<std::size_t>(l)]) {
                    run_sprite(x, y, l, want[static_cast<std::size_t>(l)]);
                }
            }
        }
    }
}

}  // namespace

namespace {

bool ground_sprite(int sprite) {  // soil or one of the ground surfaces
    return sprite == editor::kSoil || (sprite != 0xFF && editor::surface_of_sprite(static_cast<std::uint8_t>(sprite)));
}

// The sprite a cell should hold at `level` (-2 = leave alone); the heights decide, see black_cell.
int wanted_sprite(const sim::transport::MapLayers& map, int x, int y, int level, int lo, bool flat) {
    const int have = map.cell_sprite(x, y, level);
    if (level < 3) {
        return -2;
    }
    if (!flat) {
        return ground_sprite(have) ? 0xFF : -2;
    }
    const int ground = lo / 4;
    if (level < ground) {
        return have == 0xFF ? editor::kSoil : -2;
    }
    if (level == ground) {
        return have == 0xFF ? editor::surface_sprite(editor::Surface::open_land) : -2;
    }
    return ground_sprite(have) ? 0xFF : -2;
}

void cell_extremes(const sim::transport::MapLayers& map, int x, int y, int& lo, int& hi) {
    lo = 255;
    hi = 0;
    for (const auto& c : terrain::cell_corners(x, y)) {
        const int h = map.height_raw(c.x, c.y) & 0x3F;
        lo = std::min(lo, h);
        hi = std::max(hi, h);
    }
}

}  // namespace

bool black_cell(const sim::transport::MapLayers& map, int x, int y) {
    int lo = 0;
    int hi = 0;
    cell_extremes(map, x, y, lo, hi);
    if (lo < kLand) {
        return false;
    }
    for (int level = 3; level < 16; ++level) {
        if (wanted_sprite(map, x, y, level, lo, lo == hi) != -2) {
            return true;
        }
    }
    return false;
}

int repair_black_cells(editor::Document& doc) {
    int fixed = 0;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            int lo = 0;
            int hi = 0;
            cell_extremes(doc.map(), x, y, lo, hi);
            if (lo < kLand) {
                continue;
            }
            bool changed = false;
            for (int level = 3; level < 16; ++level) {
                const int want = wanted_sprite(doc.map(), x, y, level, lo, lo == hi);
                if (want != -2) {
                    const editor::Result r =
                        doc.execute(editor::SetCellSprite{.x = x, .y = y, .level = level, .sprite = want});
                    if (!r.ok()) {
                        OA4_LOG_WARN("mapgen", "cannot repair the stack of ({}, {}) level {}: {}", x, y, level,
                                     r.message);
                    }
                    changed = true;
                }
            }
            fixed += changed ? 1 : 0;
        }
    }
    OA4_LOG_DEBUG("mapgen", "repaired the stacks of {} cells", fixed);
    return fixed;
}

void apply_heightfield(editor::Document& doc, const Heightfield& hf) {
    OA4_LOG_SCOPE("mapgen::apply_heightfield", "box={}..{}", hf.box.x0, hf.box.x1);
    const auto run = [&doc](const editor::TerrainEdit& edit) {
        const editor::Result r = doc.execute(edit);
        if (!r.ok()) {
            OA4_LOG_ERROR("mapgen", "terrain command refused: {}", r.message);
            doc.rollback();
            throw MapgenError(std::format("generator bug: terrain command refused: {}", r.message));
        }
    };
    const auto run_sprite = [&doc](int x, int y, int level, int sprite) {
        const editor::Result r = doc.execute(editor::SetCellSprite{.x = x, .y = y, .level = level, .sprite = sprite});
        if (!r.ok()) {
            OA4_LOG_ERROR("mapgen", "cell command refused: {}", r.message);
            doc.rollback();
            throw MapgenError(std::format("generator bug: cell ({}, {}) level {}: {}", x, y, level, r.message));
        }
    };
    const auto mismatches = [&]() {
        std::vector<std::size_t> bad;
        for (std::size_t i = 0; i < kGridCells; ++i) {
            if ((doc.map().mh[i] & 0x3F) != hf.heights[i]) {
                bad.push_back(i);
            }
        }
        return bad;
    };
    doc.begin_bulk("generate terrain");

    // Corner heights: discs of equal height first (few commands), then single points. The blank map is level ground.
    std::vector<std::uint8_t> done(kGridCells, 0);
    for (int radius = editor::kMaxTerrainRadius; radius >= 0; --radius) {
        for (int y = 0; y < kGridSize; ++y) {
            for (int x = 0; x < kGridSize; ++x) {
                const std::size_t i = at(x, y);
                const int h = hf.heights[i];
                if (done[i] != 0 || h == kLand) {
                    continue;
                }
                const auto area = terrain::brush(x, y, radius);
                const bool uniform = std::ranges::all_of(
                    area, [&](const terrain::GridPoint& p) { return hf.heights[at(p.x, p.y)] == h; });
                if (!uniform) {
                    continue;
                }
                run({.tool = "set", .x = x, .y = y, .radius = radius, .strength = 4, .height = h, .smooth = 0});
                for (const auto& p : area) {
                    done[at(p.x, p.y)] = 1;
                }
            }
        }
    }
    // A command can move points that were set before it (the spread propagation of an unset neighbour): set again.
    for (int pass = 0; pass < 8; ++pass) {
        const std::vector<std::size_t> bad = mismatches();
        if (bad.empty()) {
            break;
        }
        OA4_LOG_DEBUG("mapgen", "heightfield: pass {}: {} corner(s) differ, setting them again", pass, bad.size());
        for (const std::size_t i : bad) {
            run({.tool = "set",
                 .x = static_cast<int>(i % kGridSize),
                 .y = static_cast<int>(i / kGridSize),
                 .radius = 0,
                 .strength = 4,
                 .height = hf.heights[i],
                 .smooth = 0});
        }
    }
    if (const auto bad = mismatches(); !bad.empty()) {
        const std::size_t i = bad.front();
        const std::string message =
            std::format("generator bug: corner ({}, {}) is {} but the field says {} ({} corners differ)", i % kGridSize,
                        i / kGridSize, doc.map().mh[i] & 0x3F, hf.heights[i], bad.size());
        doc.rollback();
        OA4_LOG_ERROR("mapgen", "{}", message);
        throw MapgenError(message);
    }

    // Water cells: the same disc cover, so that a lake is a handful of commands.
    std::vector<std::uint8_t> water(kGridCells, 0);
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            water[at(x, y)] = hf.open_water_cell(x, y) ? 1 : 0;
        }
    }
    std::vector<std::uint8_t> wet(kGridCells, 0);
    for (int radius = editor::kMaxTerrainRadius; radius >= 0; --radius) {
        for (int y = 0; y < kGridSize; ++y) {
            for (int x = 0; x < kGridSize; ++x) {
                if (water[at(x, y)] == 0 || wet[at(x, y)] != 0) {
                    continue;
                }
                const auto area = terrain::brush(x, y, radius);
                const bool all_water =
                    std::ranges::all_of(area, [&](const terrain::GridPoint& p) { return water[at(p.x, p.y)] != 0; });
                if (!all_water) {
                    continue;
                }
                run({.tool = "water",
                     .x = x,
                     .y = y,
                     .radius = radius,
                     .strength = 4,
                     .height = editor::kGroundHeight - 1,
                     .smooth = 0});
                for (const auto& p : area) {
                    wet[at(p.x, p.y)] = 1;
                }
            }
        }
    }
    finish_stacks(doc, hf, run_sprite);
    doc.commit();
}

}  // namespace oa4::mapgen
