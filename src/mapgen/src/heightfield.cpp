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
            s.hills_levels = 3;
            break;
        case Hills::medium:
            s.hills_levels = 7;
            break;
        case Hills::steep:
            s.hills_levels = 12;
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
            s.noise_weight = 720;
            s.period = 22;
            break;
        case Region::river_valley:
            s.noise_weight = 420;
            s.period = 40;
            break;
    }
    return s;
}

// The elevation field of the corner points (the quantile of this field gives the sea level) and the region mask.
std::vector<std::int32_t> elevation(const Params& p, std::uint64_t seed, const Box& box, const Shape& shape) {
    Rng rng(sub_seed(seed, Stage::heights));
    const std::uint64_t seed_n = rng.next();
    const std::uint64_t seed_wx = rng.next();
    const std::uint64_t seed_wy = rng.next();
    const std::uint64_t seed_v = rng.next();
    const int side = static_cast<int>(rng.below(4));  // coast: which side is the sea
    const bool across_x = rng.chance(1, 2);           // river valley: direction of the valley
    const bool edge_falloff =
        box.x1 - box.x0 < kGridSize || p.region == Region::island || p.region == Region::archipelago;

    const std::int64_t cx2 = box.x0 + box.x1;  // doubled centre
    const std::int64_t cy2 = box.y0 + box.y1;
    const std::int64_t half_w = std::max(1, box.x1 - box.x0);
    const std::int64_t half_h = std::max(1, box.y1 - box.y0);
    std::vector<std::int32_t> e(kGridCells, 0);
    constexpr std::int64_t kOffset = 16 * 512;  // keeps the warped positions positive
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const std::int64_t u = (2 * x - cx2) * 1000 / half_w;  // -1000..1000 across the box
            const std::int64_t v = (2 * y - cy2) * 1000 / half_h;
            const std::int64_t wx = (fbm(seed_wx, x * 16 + kOffset, y * 16 + kOffset, 24, 2) - 512) * 96 / 512;
            const std::int64_t wy = (fbm(seed_wy, x * 16 + kOffset, y * 16 + kOffset, 24, 2) - 512) * 96 / 512;
            const std::int64_t n =
                fbm(seed_v, x * 16 + kOffset + wx, y * 16 + kOffset + wy, shape.period, 4) * 1000 / 1024;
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
                    m = std::clamp<std::int64_t>(760 - d * 300 / 1000, 0, 1000);
                    break;
                }
                case Region::river_valley: {
                    const std::int64_t across = across_x ? u : v;
                    const std::int64_t along = across_x ? v : u;
                    const std::int64_t bend =
                        (fbm(seed_n, (along + 1000) * 16 / 40 + kOffset, 16 * 64, 30, 2) - 512) * 300 / 512;
                    const std::int64_t off = std::abs(across - bend);
                    m = std::clamp<std::int64_t>(120 + off * 900 / 1000, 0, 1000);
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
    // Two box-blur passes take the small steps out of the field: gentle hills no longer show contour-like terraces.
    for (int pass = 0; pass < 2; ++pass) {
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
std::vector<std::uint8_t> quantise(const Quantiser& q, int t) {
    std::vector<std::uint8_t> h(kGridCells, kDeep);
    const int span = std::max(1, q.emax - t);
    const int flat = span / 4;  // the first quarter above the sea is the plain at ground level
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const int d = (*q.e)[at(x, y)] - t;
            int value = kDeep;
            if (d >= 0) {
                const int quarters = q.levels * 4;  // hills rise in quarter levels: gentle slopes, plains stay flat
                // smoothstep from the plain to the top: no sudden first step, no steep crest
                const std::int64_t ramp = std::clamp<std::int64_t>(
                    d < flat ? 0 : static_cast<std::int64_t>(d - flat) * 1024 / std::max(1, (span - flat) * 2 / 5), 0,
                    1024);  // hills reach full height early: a flat top, tight slopes
                const int rise =
                    quarters == 0
                        ? 0
                        : static_cast<int>(std::min<std::int64_t>(
                              quarters, ramp * ramp * (3 * 1024 - 2 * ramp) / (1024 * 1024) * quarters / 1024));
                value = kLand + rise;
            } else {
                value = -d <= 70 ? kShallow : -d <= 170 ? kMid : kDeep;
            }
            h[at(x, y)] = static_cast<std::uint8_t>(value);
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
    // Meanders: a coarse noise (bends of 6..12 cells) plus a little per-point jitter, so the cheapest path winds.
    const std::uint64_t bend_seed = rng.next();
    std::vector<std::uint8_t> jitter(kGridCells);
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const std::int64_t coarse = value_noise(bend_seed, x * 16 + 16 * 64, y * 16 + 16 * 64, 8);  // 0..1023
            jitter[at(x, y)] = static_cast<std::uint8_t>(coarse * 50 / 1024 + static_cast<std::int64_t>(rng.below(6)));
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
            for (const std::size_t p : path) {
                const int px = static_cast<int>(p % kGridSize);
                const int py = static_cast<int>(p / kGridSize);
                std::array<std::pair<int, int>, 6> nb{};
                const int n = neighbours_of(px, py, nb);
                h[p] = std::min<std::uint8_t>(h[p], kRiverHeight);
                for (int i = 0; i < n; ++i) {
                    const auto [nx, ny] = nb[static_cast<std::size_t>(i)];
                    if (box.contains(nx, ny)) {
                        h[at(nx, ny)] = std::min<std::uint8_t>(h[at(nx, ny)], kRiverHeight);
                    }
                }
            }
            ++carved;
            break;
        }
    }
    return carved;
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
                std::uint64_t seed) {
    Candidate c;
    c.h = quantise(q, t);
    c.rivers = carve_rivers(c.h, e, box, rivers, seed);
    relax(c.h);
    c.permille = count_water_permille(c.h, box);
    return c;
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
        best = build(q, e, hf.box, hf.sea_threshold, 0, seed);
    } else {
        // Sea level = the quantile of the field that gives the wanted water share (bisection: the share rises with it).
        int lo = emin - 1;
        int hi = emax;
        unsigned best_error = ~0U;
        for (int i = 0; i < 16 && lo < hi; ++i) {
            const int mid = lo + (hi - lo) / 2;
            Candidate c = build(q, e, hf.box, mid, params.rivers, seed);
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
