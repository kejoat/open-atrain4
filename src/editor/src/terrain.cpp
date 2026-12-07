#include "oa4/editor/terrain.hpp"

#include <algorithm>
#include <cstddef>
#include <deque>
#include <format>
#include <limits>

#include "oa4/core/log.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/ground.hpp"

namespace oa4::editor {

namespace tr = sim::transport;

namespace {

constexpr std::array<std::string_view, 6> kOpNames{"raise", "lower", "level", "smooth", "set", "water"};
// Safety cap for the bound walks (each point's bound tightens at most 64 / 4 times).
constexpr std::size_t kMaxPops = 64U * tr::kMapCells;

using Index = std::uint16_t;

Index idx(terrain::GridPoint p) noexcept {
    return static_cast<Index>(tr::MapLayers::index(p.x, p.y));
}

terrain::GridPoint point_of(std::size_t i) noexcept {
    return {static_cast<std::int32_t>(i % tr::kMapSize), static_cast<std::int32_t>(i / tr::kMapSize)};
}

// The corner graph: two points are neighbours when they are corners of the same cell (the spread rule is then the
// same as "neighbours differ by at most 4"); cells_of lists the cells a point is a corner of.
struct Graph {
    std::vector<std::vector<Index>> neighbours = std::vector<std::vector<Index>>(tr::kMapCells);
    std::vector<std::vector<Index>> cells_of = std::vector<std::vector<Index>>(tr::kMapCells);

    Graph() {
        const auto add = [](std::vector<Index>& list, Index v) {
            if (std::ranges::find(list, v) == list.end()) {
                list.push_back(v);
            }
        };
        for (std::int32_t y = 0; y < tr::kMapSize; ++y) {
            for (std::int32_t x = 0; x < tr::kMapSize; ++x) {
                const Index cell = idx({x, y});
                const auto corners = terrain::cell_corners(x, y);
                for (const terrain::GridPoint a : corners) {
                    add(cells_of[idx(a)], cell);
                    for (const terrain::GridPoint b : corners) {
                        if (a != b) {
                            add(neighbours[idx(a)], idx(b));
                        }
                    }
                }
            }
        }
    }
};

const Graph& graph() {
    static const Graph g;
    return g;
}

int height_at(const tr::MapLayers& m, std::size_t i) noexcept {
    return m.mh[i] & 0x3F;
}

bool natural_sprite(std::uint8_t s) noexcept {
    // Ground 0..6, scatter 0x30..0x32, water 0x34/0x35 and 0x70..0x77, soil 0x36, the buildable mode-1 ids of
    // cell_free (0xB3, 0xBC, 0xBD) and the forest 0xB8 (ground, #93) and "nothing": everything else is a building, a
    // tower or an object on the cell.
    return s <= 0x06 || (s >= 0x30 && s <= 0x32) || s == 0x34 || s == 0x35 || s == 0x36 || (s >= 0x70 && s <= 0x77) ||
           s == 0xB3 || s == 0xB8 || s == 0xBC || s == 0xBD || s == tr::kNoSprite;
}

// Integer square root (floor), for the dome falloff (no floating point: the journal must replay identically).
std::int64_t isqrt(std::int64_t v) noexcept {
    std::int64_t r = 0;
    while ((r + 1) * (r + 1) <= v) {
        ++r;
    }
    return r;
}

// Smooth-hill weight 0..1024 of a brush point: 1024 at the centre, falling with a smoothstep to 0 one cell beyond the
// brush edge, so a raised hill gets even slopes of a quarter or two per cell instead of one steep wall. dist2 is the
// squared ground distance in half cells (the brush metric).
int dome_weight(std::int64_t dist2, int radius) noexcept {
    const std::int64_t t = std::min<std::int64_t>(1024, isqrt(dist2 * 4096) * 8 / (radius + 1));
    const std::int64_t smooth = t * t / 1024 * (3072 - 2 * t) / 1024;
    return static_cast<int>(1024 - smooth);
}

terrain::Plan refused(terrain::Outcome o, std::string message) {
    terrain::Plan p;
    p.outcome = o;
    p.message = std::move(message);
    return p;
}

std::string describe(const TerrainEdit& e) {
    return std::format("terrain {} at ({}, {}) radius {} strength {} height {}{}", e.tool, e.x, e.y, e.radius,
                       e.strength, e.height, e.smooth != 0 ? " smooth" : "");
}

}  // namespace

std::string_view terrain_op_name(TerrainOp op) noexcept {
    const auto i = static_cast<std::size_t>(op);
    return i < kOpNames.size() ? kOpNames[i] : "?";
}

std::optional<TerrainOp> terrain_op_from_name(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kOpNames.size(); ++i) {
        if (kOpNames[i] == name) {
            return static_cast<TerrainOp>(i);
        }
    }
    return std::nullopt;
}

namespace terrain {

std::array<GridPoint, 4> cell_corners(std::int32_t x, std::int32_t y) noexcept {
    const auto c = [](std::int32_t v) { return std::clamp(v, 0, tr::kMapSize - 1); };
    const std::int32_t xo = x + (y & 1);
    return {GridPoint{c(xo), c(y - 1)}, GridPoint{c(x), c(y)}, GridPoint{c(x + 1), c(y)}, GridPoint{c(xo), c(y + 1)}};
}

std::int32_t cell_spread(const tr::MapLayers& map, std::int32_t x, std::int32_t y) {
    int lo = kMaxTerrainHeight;
    int hi = 0;
    for (const GridPoint p : cell_corners(x, y)) {
        const int h = map.height_raw(p.x, p.y) & 0x3F;
        lo = std::min(lo, h);
        hi = std::max(hi, h);
    }
    return hi - lo;
}

std::vector<GridPoint> spread_violations(const tr::MapLayers& map) {
    std::vector<GridPoint> out;
    for (std::int32_t y = 0; y < tr::kMapSize; ++y) {
        for (std::int32_t x = 0; x < tr::kMapSize; ++x) {
            if (cell_spread(map, x, y) > kMaxCornerSpread) {
                out.push_back({x, y});
            }
        }
    }
    return out;
}

bool cell_occupied(const tr::MapLayers& map, std::int32_t x, std::int32_t y) {
    if (map.ma[tr::MapLayers::index(x, y)] != 0) {
        return true;
    }
    for (int level = 0; level < tr::kDrLevels; ++level) {
        if (map.track_sprite(x, y, level) != tr::kNoSprite) {
            return true;
        }
    }
    for (int level = 0; level < tr::kDbLevels; ++level) {
        if (!natural_sprite(map.cell_sprite(x, y, level))) {
            return true;
        }
    }
    return false;
}

std::vector<GridPoint> brush(std::int32_t x, std::int32_t y, std::int32_t radius) {
    radius = std::clamp(radius, 0, kMaxTerrainRadius);
    std::vector<GridPoint> out;
    // Ground coordinates doubled: u = 2x + (y & 1) (half cells), v = y (a row is half a cell high).
    const std::int32_t u0 = 2 * x + (y & 1);
    const std::int32_t r2 = 4 * radius * radius;
    for (std::int32_t py = y - 2 * radius; py <= y + 2 * radius; ++py) {
        for (std::int32_t px = x - radius - 1; px <= x + radius + 1; ++px) {
            if (!tr::MapLayers::inside(px, py)) {
                continue;
            }
            const std::int32_t du = 2 * px + (py & 1) - u0;
            const std::int32_t dv = py - y;
            if (du * du + dv * dv <= r2) {
                out.push_back({px, py});
            }
        }
    }
    return out;
}

Plan plan(const tr::MapLayers& map, const TerrainEdit& e) {
    const std::optional<TerrainOp> op = terrain_op_from_name(e.tool);
    if (!op) {
        return refused(Outcome::invalid_argument,
                       std::format("terrain: unknown tool '{}' (raise, lower, level, smooth, set, water)", e.tool));
    }
    const int max_height = *op == TerrainOp::water ? kGroundHeight - 1 : kMaxTerrainHeight;
    if (!tr::MapLayers::inside(e.x, e.y) || e.radius < 0 || e.radius > kMaxTerrainRadius || e.strength < 1 ||
        e.strength > kMaxTerrainStrength || e.height < 0 || e.height > max_height || e.smooth < 0 || e.smooth > 1) {
        return refused(Outcome::invalid_argument,
                       std::format("{}: centre outside the map, radius outside 0..{}, strength outside 1..{} or "
                                   "height outside 0..{} or smooth not 0/1",
                                   describe(e), kMaxTerrainRadius, kMaxTerrainStrength, max_height));
    }
    const Graph& g = graph();
    std::vector<std::int16_t> f(tr::kMapCells);
    for (std::size_t i = 0; i < tr::kMapCells; ++i) {
        f[i] = static_cast<std::int16_t>(height_at(map, i));
    }
    const std::vector<std::int16_t> before = f;

    // Desired heights of the pinned points. Each rule keeps the pinned set "4-Lipschitz" on a valid map (a shift, a
    // constant, a min with a constant, a clamped mid-range), so the propagation below always finds a solution.
    std::vector<std::uint8_t> pinned(tr::kMapCells, 0);
    std::deque<Index> queue;
    const auto pin = [&](Index i, int h) {
        f[i] = static_cast<std::int16_t>(std::clamp(h, 0, static_cast<int>(kMaxTerrainHeight)));
        if (pinned[i] == 0) {
            pinned[i] = 1;
            queue.push_back(i);
        }
    };
    Plan out;
    const std::vector<GridPoint> area = brush(e.x, e.y, e.radius);
    if (*op == TerrainOp::water) {
        for (const GridPoint c : area) {
            if (map.cell_sprite(c.x, c.y, kWaterLevel) != kWaterSprite) {
                out.water_cells.push_back(c);
            }
            for (const GridPoint p : cell_corners(c.x, c.y)) {
                pin(idx(p), std::min<int>(before[idx(p)], e.height));
            }
        }
    } else if (e.smooth != 0 && (*op == TerrainOp::raise || *op == TerrainOp::lower)) {
        // Smooth hill: the pinned heights follow a dome instead of one common shift. Where two pinned neighbours
        // would still differ by more than the spread allows (high strength, tiny brush), the one that moved more
        // gives way, so the pinned set stays 4-Lipschitz and the propagation below finds its solution.
        const std::int32_t u0 = 2 * e.x + (e.y & 1);
        const int sign = *op == TerrainOp::raise ? 1 : -1;
        std::vector<Index> pins;
        for (const GridPoint p : area) {
            const std::int32_t du = 2 * p.x + (p.y & 1) - u0;
            const std::int32_t dv = p.y - e.y;
            const int w =
                dome_weight(static_cast<std::int64_t>(du) * du + static_cast<std::int64_t>(dv) * dv, e.radius);
            const Index i = idx(p);
            f[i] = static_cast<std::int16_t>(
                std::clamp(before[i] + sign * ((e.strength * w + 512) / 1024), 0, static_cast<int>(kMaxTerrainHeight)));
            pins.push_back(i);
        }
        std::vector<std::uint8_t> in_dome(tr::kMapCells, 0);
        for (const Index i : pins) {
            in_dome[i] = 1;
        }
        for (int pass = 0; pass < 256; ++pass) {
            bool changed = false;
            for (const Index a : pins) {
                for (const Index n : g.neighbours[a]) {
                    if (in_dome[n] == 0 || f[a] - f[n] <= kMaxCornerSpread) {
                        continue;
                    }
                    if (f[a] > before[a]) {
                        f[a] = static_cast<std::int16_t>(f[n] + kMaxCornerSpread);
                    } else {
                        f[n] = static_cast<std::int16_t>(f[a] - kMaxCornerSpread);
                    }
                    changed = true;
                }
            }
            if (!changed) {
                break;
            }
        }
        for (const Index i : pins) {
            pin(i, f[i]);
        }
    } else {
        for (const GridPoint p : area) {
            const Index i = idx(p);
            const int o = before[i];
            switch (*op) {
                case TerrainOp::raise:
                    pin(i, o + e.strength);
                    break;
                case TerrainOp::lower:
                    pin(i, o - e.strength);
                    break;
                case TerrainOp::level:
                case TerrainOp::set:
                    pin(i, e.height);
                    break;
                case TerrainOp::smooth: {
                    int lo = o;
                    int hi = o;
                    for (const Index n : g.neighbours[i]) {
                        lo = std::min<int>(lo, before[n]);
                        hi = std::max<int>(hi, before[n]);
                    }
                    pin(i, std::clamp((lo + hi + 1) / 2, o - e.strength, o + e.strength));
                    break;
                }
                case TerrainOp::water:
                    break;
            }
        }
    }

    // Propagation, exact and order-independent: every other point is clamped into [lower, upper], where upper =
    // min over pinned p of (d_p + 4 * distance) and lower = max of (d_p - 4 * distance) - the smallest change that
    // keeps every pair of corners of a cell within 4 (the base grows with the peak). The bounds only tighten, so the
    // label-correcting walks end; they stop where a bound no longer cuts the old height (on a valid map nothing
    // further out can be cut either).
    const auto spread_bound = [&](std::vector<std::int16_t>& bound, int step) {
        std::deque<Index> work = queue;
        std::size_t pops = 0;
        while (!work.empty() && ++pops <= kMaxPops) {
            const Index p = work.front();
            work.pop_front();
            const int cand = bound[p] + step;
            for (const Index q : g.neighbours[p]) {
                const bool tighter =
                    step > 0 ? cand < bound[q] && cand < before[q] : cand > bound[q] && cand > before[q];
                if (pinned[q] == 0 && tighter) {
                    bound[q] = static_cast<std::int16_t>(cand);
                    work.push_back(q);
                }
            }
        }
    };
    std::vector<std::int16_t> upper(tr::kMapCells, std::numeric_limits<std::int16_t>::max());
    std::vector<std::int16_t> lower(tr::kMapCells, std::numeric_limits<std::int16_t>::min());
    for (const Index i : queue) {
        upper[i] = f[i];
        lower[i] = f[i];
    }
    spread_bound(upper, kMaxCornerSpread);
    spread_bound(lower, -kMaxCornerSpread);
    for (std::size_t i = 0; i < tr::kMapCells; ++i) {
        if (pinned[i] == 0) {
            f[i] = std::max(lower[i], std::min(upper[i], before[i]));
        }
    }

    // The cells whose corners move: none may be occupied, none may break the spread more than before.
    std::vector<std::uint8_t> touched(tr::kMapCells, 0);
    for (std::size_t i = 0; i < tr::kMapCells; ++i) {
        if (f[i] == before[i]) {
            continue;
        }
        out.changes.push_back({.point = point_of(i),
                               .before = static_cast<std::uint8_t>(before[i]),
                               .after = static_cast<std::uint8_t>(f[i])});
        for (const Index c : g.cells_of[i]) {
            touched[c] = 1;
        }
    }
    for (const GridPoint c : out.water_cells) {
        touched[idx(c)] = 1;
    }
    for (std::size_t i = 0; i < tr::kMapCells; ++i) {
        if (touched[i] == 0) {
            continue;
        }
        const GridPoint c = point_of(i);
        if (cell_occupied(map, c.x, c.y)) {
            out.blocked.push_back(c);
            continue;
        }
        int lo = kMaxTerrainHeight;
        int hi = 0;
        int old_lo = kMaxTerrainHeight;
        int old_hi = 0;
        for (const GridPoint p : cell_corners(c.x, c.y)) {
            lo = std::min<int>(lo, f[idx(p)]);
            hi = std::max<int>(hi, f[idx(p)]);
            old_lo = std::min<int>(old_lo, before[idx(p)]);
            old_hi = std::max<int>(old_hi, before[idx(p)]);
        }
        if (hi - lo > kMaxCornerSpread && hi - lo > old_hi - old_lo) {
            out.outcome = Outcome::conflict;
            out.message = std::format(
                "{}: cell ({}, {}) would get corners {} quarters apart (max {}; the map breaks "
                "the corner rule near the brush already)",
                describe(e), c.x, c.y, hi - lo, kMaxCornerSpread);
        }
    }
    if (!out.blocked.empty()) {
        out.outcome = Outcome::occupied;
        out.message = std::format("{}: cell ({}, {}) has a track or building ({} cells blocked); clear it first",
                                  describe(e), out.blocked.front().x, out.blocked.front().y, out.blocked.size());
    }
    OA4_LOG_TRACE("editor.terrain", "{}: {} points move, {} water cells, {} blocked", describe(e), out.changes.size(),
                  out.water_cells.size(), out.blocked.size());
    return out;
}

// The ground follows the terrain (#71 item 13, #93): a cell that became a slope loses its field, forest, own land or
// open land, town houses (the game draws slopes from the heights, soil on top); a slope that became flat gets open
// land; a flat surface that moved to another level moves with it. Cells with anything on them (buildings, tracks,
// water, tunnels at the ground level) keep their stack: the terrain tool refuses them anyway. Best effort: a full
// catalogue leaves the old stack, which the validator reports.
void adapt_ground(tr::MapLayers& map, GridPoint at, const CellInfo& before) {
    constexpr std::size_t kNormal = 3;
    const bool was_ground =
        before.top == before.level && (before.kind == CellKind::slope || surface_of_sprite(before.sprite).has_value());
    if (!was_ground || before.track) {
        return;
    }
    const CellInfo now = describe_cell(map, at.x, at.y);
    if (now.level < static_cast<std::int32_t>(kNormal)) {
        return;
    }
    const std::uint8_t target = !now.flat                        ? kSoil
                                : before.kind == CellKind::slope ? surface_sprite(Surface::open_land)
                                                                 : before.sprite;
    Stack stack = cell_stack(map, at.x, at.y);
    const Stack old = stack;
    const auto level = static_cast<std::size_t>(now.level);
    const auto replaceable = [](std::uint8_t s) {
        return s == tr::kNoSprite || s == kSoil || surface_of_sprite(s).has_value();
    };
    for (std::size_t l = kNormal; l < stack.size(); ++l) {
        if (l > level && replaceable(stack[l])) {
            stack[l] = tr::kNoSprite;
        }
    }
    if (!replaceable(old[level])) {
        return;
    }
    stack[level] = target;
    for (std::size_t l = kNormal; l < level; ++l) {
        if (replaceable(stack[l])) {
            stack[l] = kSoil;
        }
    }
    for (std::size_t l = 0; l < stack.size(); ++l) {
        if (stack[l] != old[l] && !map.set_cell_sprite(at.x, at.y, static_cast<int>(l), stack[l])) {
            OA4_LOG_WARN("editor.terrain", "ground at ({}, {}) not adapted: the cell catalogue is full", at.x, at.y);
            return;
        }
    }
}

Plan apply(tr::MapLayers& map, const TerrainEdit& e) {
    Plan p = plan(map, e);
    if (!p.ok()) {
        return p;
    }
    if (!p.water_cells.empty()) {
        // The setter may run out of catalogue rows half way: keep a copy to undo the cells already painted.
        const tr::MapLayers saved = map;
        for (const GridPoint c : p.water_cells) {
            if (!map.set_cell_sprite(c.x, c.y, kWaterLevel, static_cast<std::uint8_t>(kWaterSprite))) {
                map = saved;
                const unsigned used = map.used_cell_types();
                return refused(Outcome::catalogue_full,
                               std::format("{}: the cell catalogue is full ({} of 511 types in use) at cell ({}, {})",
                                           describe(e), used, c.x, c.y));
            }
        }
    }
    // Cells whose corners move: what lies on them is judged again after the move (adapt_ground).
    std::vector<GridPoint> cells;
    for (const HeightChange& c : p.changes) {
        for (std::int32_t dy = -1; dy <= 1; ++dy) {
            for (std::int32_t dx = -1; dx <= 1; ++dx) {
                const GridPoint cell{c.point.x + dx, c.point.y + dy};
                if (!tr::MapLayers::inside(cell.x, cell.y) || std::ranges::find(cells, cell) != cells.end()) {
                    continue;
                }
                const auto corners = cell_corners(cell.x, cell.y);
                if (std::ranges::find(corners, c.point) != corners.end()) {
                    cells.push_back(cell);
                }
            }
        }
    }
    std::vector<CellInfo> before;
    before.reserve(cells.size());
    for (const GridPoint c : cells) {
        before.push_back(describe_cell(map, c.x, c.y));
    }
    for (const HeightChange& c : p.changes) {
        std::uint8_t& h = map.mh[tr::MapLayers::index(c.point.x, c.point.y)];
        h = static_cast<std::uint8_t>((h & 0xC0U) | c.after);
    }
    for (std::size_t i = 0; i < cells.size(); ++i) {
        adapt_ground(map, cells[i], before[i]);
    }
    return p;
}

}  // namespace terrain
}  // namespace oa4::editor
