// Super Projects (docs/spec/super-projects.md); see super_project.hpp.
#include "oa4/sim/transport/super_project.hpp"

#include <algorithm>
#include <limits>

#include "build_detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/city/ships.hpp"

namespace oa4::sim::transport {
namespace {

constexpr int kMaxWalk = 128;
// Terrain weights of the survey (DS:0x587A, 4.4) by terrain class 0..4.
constexpr std::array<std::int32_t, 5> kTerrainWeight{5, 1, 6, 2, 2};
constexpr std::uint8_t kEdgePortal = 0x08;
constexpr std::uint8_t kMarker = 0x1C;
constexpr std::uint8_t kPillar = 0x37;
constexpr std::uint8_t kSoilSupport = 0x0F;  // support piece on soil levels (transport.md 3.8.2b)

std::int16_t w16(std::int32_t v) noexcept {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::uint32_t>(v) & 0xFFFFU));
}

// "Above terrain at l": all four corners <= 4 l (5051:1178 == 0).
bool above_terrain(const Network& net, int x, int y, int level) {
    return net.map.max_corner(x, y) <= 4 * level;
}

// Piece at `level` with the original's aliasing at level -1 (the previous DR row's level 11), used by the guard.
std::uint8_t piece_aliased(const Network& net, int x, int y, int level) {
    if (level >= 0) {
        return net.map.track_sprite(x, y, level);
    }
    if (!MapLayers::inside(x, y)) {
        return kNoSprite;
    }
    const auto at = static_cast<long long>(net.map.track_entry(x, y)) * kDrLevels + level;
    return at < 0 ? kNoSprite : net.map.dr[static_cast<std::size_t>(at)];
}

bool edge_reached(int d, Cell n) noexcept {
    return (d == 3 && n.x < 0) || (d == 5 && n.x > kMapSize - 1) || n.y > kMapSize - 1;
}

}  // namespace

std::optional<ReducedLine> reduced_line(int flag, int u, int w) noexcept {
    if (u < 0 || u >= kReducedMapW || w < 0 || w >= kReducedMapH) {
        return std::nullopt;
    }
    constexpr int kMaxU = kReducedMapW - 1;  // 254
    constexpr int kMaxW = kReducedMapH - 1;  // 120
    const int v = flag == 0 ? kMaxU - u : u;
    ReducedLine l;
    if (w < v) {
        l.sx = v - w;
        l.sy = 0;
    } else {
        l.sx = 0;
        l.sy = w - v;
    }
    if (kMaxU - v < kMaxW - w) {
        l.ex = kMaxU;
        l.ey = w - v + kMaxU;
    } else {
        l.ex = v - w + kMaxW;
        l.ey = kMaxW;
    }
    if (flag == 0) {
        l.sx = kMaxU - l.sx;
        l.ex = kMaxU - l.ex;
    }
    return l;
}

std::optional<Cell> reduced_pick(int flag, int u, int w) noexcept {
    const auto l = reduced_line(flag, u, w);
    if (!l) {
        return std::nullopt;
    }
    return Cell{.x = l->sx / 2, .y = l->sy};
}

bool valid_pick_point(int flag, int px, int py) noexcept {
    if (py == 0) {
        return px >= 0 && px < kMapSize;
    }
    return py >= 1 && py < kReducedMapH && px == (flag == 0 ? kMapSize - 1 : 0);
}

std::optional<Cell> pick_through_cell(const Tables& tables, int flag, int x, int y) {
    const int back = (project_dir(flag) + 4) & 7;
    const int side = flag == 0 ? kMapSize - 1 : 0;
    Cell c{.x = x, .y = y};
    for (int k = 0; k <= kMaxWalk; ++k) {
        if (!MapLayers::inside(c.x, c.y) || c.y < kReducedMapFirstRow || c.y > kMapSize - 2) {
            return std::nullopt;
        }
        if (c.y == kReducedMapFirstRow || c.x == side) {
            return Cell{.x = c.x, .y = c.y - kReducedMapFirstRow};
        }
        c = neighbour(tables, c.x, c.y, back);
    }
    return std::nullopt;
}

bool project_blocked(const Network& net, int x, int y, int level) {
    if (!MapLayers::inside(x, y)) {
        return false;
    }
    if (net.map.cell_sprite(x, y, level) != kNoSprite) {
        return true;
    }
    if (level < kDrLevels && net.map.track_sprite(x, y, level) != kNoSprite) {
        return true;
    }
    const std::uint8_t ma = net.map.ma[MapLayers::index(x, y)];
    return ma != 0 && static_cast<int>(ma & 8U) + net.map.ground_level(x, y) > level;
}

int project_terrain_class(const Network& net, int x, int y) {
    const int c = net.tables.land_class(net.map.cell_sprite(x, y, net.map.ground_level(x, y)));
    if ((c >= 0x8A && c <= 0x97) || (c >= 0xF0 && c <= 0xF2) || c == 0xFD) {
        return 4;
    }
    switch (c) {
        case 0x00:
        case 0x80:
            return 1;
        case 0x81:
            return 0;
        case 0x82:
        case 0x84:
        case 0xFE:
            return 2;
        case 0x85:
        case 0x86:
            return 3;
        default:
            return -1;
    }
}

std::vector<Cell> project_cells(const Tables& tables, int flag, int px, int py) {
    const int d = project_dir(flag);
    std::vector<Cell> cells;
    Cell n = start_of(px, py);
    if (!MapLayers::inside(n.x, n.y)) {
        return cells;
    }
    cells.push_back(n);
    for (int k = 0; k < kMaxWalk; ++k) {
        n = neighbour(tables, n.x, n.y, d);
        if (n.y > kMapSize - 1 || n.x < 0 || n.x > kMapSize - 1) {
            break;
        }
        cells.push_back(n);
    }
    return cells;
}

bool project_line_free(const Network& net, int d, int sx, int sy, int level) {
    const int c = project_terrain_class(net, sx, sy);
    if (c != 1 && c != 2 && project_blocked(net, sx, sy, level)) {
        return false;  // the start cell is only tested on other terrain (quirk 5)
    }
    Cell n{.x = sx, .y = sy};
    for (int k = 0; k < kMaxWalk; ++k) {
        n = neighbour(net.tables, n.x, n.y, d);
        if (n.y > kMapSize - 1 || n.x < 0 || n.x > kMapSize - 1) {
            return true;
        }
        if (project_blocked(net, n.x, n.y, level) || project_terrain_class(net, n.x, n.y) == 4) {
            return false;
        }
    }
    return true;
}

int project_level(const Network& net, int flag, int sx, int sy) {
    const int d = project_dir(flag);
    if (!project_line_free(net, d, sx, sy, 4)) {
        return -1;
    }
    if (project_line_free(net, d, sx, sy, 3)) {
        return 3;
    }
    if (project_line_free(net, d, sx, sy, 5)) {
        return 4;
    }
    return -1;
}

ProjectSurvey project_survey(const Network& net, int flag, int px, int py) {
    const int d = project_dir(flag);
    ProjectSurvey s;
    Cell c{.x = px, .y = py};
    while (s.n < kMaxWalk) {
        c = neighbour(net.tables, c.x, c.y, d);
        if (c.x < 0 || c.x > kMapSize - 1 || c.y > kMapSize - 2) {  // stops before row 127 (4.4)
            break;
        }
        const int t = project_terrain_class(net, c.x, c.y);
        if (t >= 0 && t < static_cast<int>(kTerrainWeight.size())) {
            s.terrain += kTerrainWeight[static_cast<std::size_t>(t)];
        }
        s.land += land_class_price(net, c.x, c.y);
        ++s.n;
    }
    return s;
}

std::int32_t project_multiplier(int project, Currency currency) noexcept {
    return currency_rules(currency).project_multiplier[project == 0 ? 0 : 1];
}

ProjectCost project_cost(int project, const ProjectSurvey& s, bool wide, Currency currency) noexcept {
    // The sums never pass 1,920 (land) / 768 (T) on a 128-cell walk, so the low words are the sums.
    return super_project_cost(project, s.n, w16(s.land), w16(s.terrain), wide, currency);
}

std::int32_t project_total(int project, const SuperProject& r, bool wide, Currency currency) noexcept {
    std::int32_t sum = 0;
    for (const std::int16_t l : r.lines) {
        sum += project_line_value(l, wide);
    }
    return (wide ? sum : static_cast<std::int32_t>(w16(sum))) * project_multiplier(project, currency);
}

bool project_set_direction(GameState& state, int project, int flag) {
    SuperProject& r = state.super_projects.at(static_cast<std::size_t>(project));
    if (r.state != 0) {
        return false;
    }
    r.flag = static_cast<std::int16_t>(flag);
    return true;
}

PickResult project_pick(const Network& net, GameState& state, int project, int px, int py, const Network* level_net) {
    SuperProject& r = state.super_projects.at(static_cast<std::size_t>(project));
    PickResult out;
    if (r.state != 0) {
        return out;
    }
    out.handled = true;
    const Cell s = start_of(px, py);
    if (project == kProjectSchwebebahn) {  // quirk 3: stored before the level test
        r.px = static_cast<std::int16_t>(px);
        r.py = static_cast<std::int16_t>(py);
    }
    const int level = project_level(level_net != nullptr ? *level_net : net, r.flag, s.x, s.y);
    if (level < 0) {
        r.level = -1;
        out.message = kProjectUnsuitable;
        OA4_LOG_DEBUG("sim", "super project {} pick P ({}, {}) flag {}: unsuitable", project, px, py, r.flag);
        return out;
    }
    r.px = static_cast<std::int16_t>(px);
    r.py = static_cast<std::int16_t>(py);
    r.hx = static_cast<std::int16_t>(s.x);
    r.hy = static_cast<std::int16_t>(s.y);
    r.level = static_cast<std::int16_t>(level);
    const bool wide = net.rules.fix.super_project_cost;
    const Currency cur = currency_rules(net.rules.params.currency).id;
    const ProjectSurvey sv = project_survey(net, r.flag, px, py);
    r.lines = project_cost(project, sv, wide, cur).lines;
    out.accepted = true;
    OA4_LOG_DEBUG("sim", "super project {} pick P ({}, {}) flag {}: L {} survey n {} land {} T {} total {} (wide {})",
                  project, px, py, r.flag, level, sv.n, sv.land, sv.terrain, project_total(project, r, wide, cur),
                  wide);
    return out;
}

AcceptPlan project_accept_plan(const GameState& state, int project, bool wide, Currency cur) {
    const SuperProject& r = state.super_projects.at(static_cast<std::size_t>(project));
    const SuperProject& o = state.super_projects.at(static_cast<std::size_t>(1 - project));
    AcceptPlan plan;
    if (r.state != 0) {
        return plan;
    }
    plan.total = project_total(project, r, wide, cur);
    // Quirk 4: the other project's stored words count in every state.
    plan.step = o.flag == r.flag && o.px == r.px && o.py == r.py ? AcceptStep::duplicate : AcceptStep::afford;
    return plan;
}

std::optional<std::int32_t> project_charge(std::int32_t total, bool wide, bool bought, std::int64_t buy_out) noexcept {
    if (!wide && !bought) {
        return total;  // the original, quirk 2 included
    }
    if (total < 0 || buy_out < 0) {
        return std::nullopt;  // a wrapped vanilla total under a buy-out, or a broken price: never a credit
    }
    return static_cast<std::int32_t>(
        std::min<std::int64_t>(static_cast<std::int64_t>(total) + buy_out, std::numeric_limits<std::int32_t>::max()));
}

namespace {

// Step 3's test of one cell (5.2): not blocked at L, no track at L + 1, MA = 0, terrain class != 4.
bool step_cell_free(const Network& net, int x, int y, int level) {
    return !project_blocked(net, x, y, level) && net.map.track_sprite(x, y, level + 1) == kNoSprite &&
           net.map.ma[MapLayers::index(x, y)] == 0 && project_terrain_class(net, x, y) != 4;
}

// The build step 5051:0ede; `through` (finished-line preview only) skips the test of step 3, so the step also builds
// on and next to the cells where the game's step waits. `lanes` (Modern, #142): cells that get no supports.
int build_step(Network& net, int project, int flag, int& hx, int& hy, int level, bool through,
               const std::vector<bool>* lanes = nullptr) {
    const int d = project_dir(flag);
    const bool d3 = d == 3;
    // 1. The cell behind H gets track (or a tunnel piece inside terrain) at L + 1, on every call.
    const Cell b = neighbour(net.tables, hx, hy, (d + 4) & 7);
    const std::uint8_t behind = above_terrain(net, b.x, b.y, level + 1) ? (d3 ? 0x43 : 0x41) : (d3 ? 0x47 : 0x45);
    if (MapLayers::inside(b.x, b.y)) {  // off the map (side starts): nothing, like the original
        (void)net.map.set_track_sprite(b.x, b.y, level + 1, behind);
    }
    // 2. Edge.
    const Cell n = neighbour(net.tables, hx, hy, d);
    if (edge_reached(d, n)) {
        return 1;
    }
    // 3. Head and next cell free.
    if (!through && (!step_cell_free(net, hx, hy, level) || !step_cell_free(net, n.x, n.y, level))) {
        return -1;
    }
    const int tc = project_terrain_class(net, n.x, n.y);
    // 4. The old head gets the guideway and the construction marker when it is above the terrain.
    if (above_terrain(net, hx, hy, level + 1)) {
        const bool pillar = net.map.track_sprite(hx, hy, level - 1) == kPillar;
        const std::uint8_t guide = static_cast<std::uint8_t>((d3 ? 0x65 : 0x64) + (pillar ? 0 : 2));
        (void)net.map.set_track_sprite(hx, hy, level, guide);
        (void)net.map.set_track_sprite(hx, hy, level + 1, kMarker);
    }
    // 5. Supports under the new head on open ground, every second row.
    if (tc < 2 && n.y % 2 == 0) {
        if (lanes != nullptr && (*lanes)[MapLayers::index(n.x, n.y)]) {
            OA4_LOG_DEBUG("sim", "super project {}: no pillar at ({}, {}), a ship lane (Modern)", project, n.x, n.y);
        } else {
            (void)detail::supports(net, detail::Builder::project, kPillar, n.x, n.y, level, false, 0);
        }
    }
    OA4_LOG_TRACE("sim", "super project {} step: H ({}, {}) -> ({}, {}) L {}", project, hx, hy, n.x, n.y, level);
    hx = n.x;
    hy = n.y;
    return 0;
}

}  // namespace

int project_build_step(Network& net, int project, int flag, int& hx, int& hy, int level) {
    return build_step(net, project, flag, hx, hy, level, false);
}

bool project_pillar(const Network& net, int x, int y) {
    if (!MapLayers::inside(x, y) || net.map.track_sprite(x, y, 3) != kPillar) {
        return false;
    }
    for (int l = 4; l < kDrLevels; ++l) {
        const std::uint8_t t = net.map.track_sprite(x, y, l);
        if (t != kPillar) {
            return t == 0x64 || t == 0x65;
        }
    }
    return false;
}

bool remove_project_pillar(Network& net, int x, int y) {
    if (!project_pillar(net, x, y)) {
        return false;
    }
    int g = 4;
    while (net.map.track_sprite(x, y, g) == kPillar) {
        ++g;
    }
    // The pieces the supports wrote (5.2 step 5): 0x37 down from the guideway, 0x0F on soil levels below.
    for (int l = g - 1; l >= 0; --l) {
        const std::uint8_t t = net.map.track_sprite(x, y, l);
        if (t != kPillar && t != kSoilSupport) {
            break;
        }
        (void)net.map.set_track_sprite(x, y, l, kNoSprite);
    }
    const std::uint8_t guide = net.map.track_sprite(x, y, g);
    (void)net.map.set_track_sprite(x, y, g, static_cast<std::uint8_t>(guide + 2));
    OA4_LOG_DEBUG("sim", "super project pillar at ({}, {}) removed; guideway {:#04x} on level {}", x, y, guide + 2, g);
    return true;
}

void project_complete(Network& net, int project, const SuperProject& r) {
    const Cell s = start_of(r.px, r.py);
    const int top = r.level + 1;
    (void)net.map.set_track_sprite(s.x, s.y, top, kEdgePortal);
    (void)net.map.set_track_sprite(r.hx, r.hy, top, kEdgePortal);
    const std::size_t p = project == 0 ? 0 : 1;
    Vehicle v;
    v.flags = kFlagOnMap;
    v.model = kProjectModel[p];
    for (Car& c : v.cars) {
        c = {.x = static_cast<std::uint8_t>(r.hx),
             .y = static_cast<std::uint8_t>(r.hy),
             .level = static_cast<std::uint8_t>(top)};
    }
    v.dirs.fill(static_cast<std::uint8_t>(project_dir(r.flag)));
    v.cars_n = kCarsMax;
    net.vehicles[kProjectSlot[p]] = v;
    OA4_LOG_INFO("sim", "super project {} finished: S ({}, {}) -> H ({}, {}) L {}; train model {} in slot {}", project,
                 s.x, s.y, r.hx, r.hy, r.level, v.model, kProjectSlot[p]);
}

int project_tick(Network& net, GameState& state) {
    if (state.weekday == 5 || state.weekday == 6) {
        return -1;
    }
    int p = -1;
    if (state.hour == 15 && state.sub_tick == 21) {
        p = kProjectSchwebebahn;  // step 14
    } else if (state.hour == 16 && state.sub_tick == 55) {
        p = kProjectHgv;  // step 15
    } else {
        return -1;
    }
    SuperProject& r = state.super_projects[static_cast<std::size_t>(p)];
    if (r.state != 1) {
        return -1;
    }
    int hx = r.hx;
    int hy = r.hy;
    std::vector<bool> lanes;
    if (net.rules.modern_construction) {
        lanes = city::ship_lanes(net, state.ships);
    }
    const int res = build_step(net, p, r.flag, hx, hy, r.level, false, lanes.empty() ? nullptr : &lanes);
    r.hx = static_cast<std::int16_t>(hx);
    r.hy = static_cast<std::int16_t>(hy);
    if (res != 1) {
        return -1;
    }
    r.state = 2;
    project_complete(net, p, r);
    return p;
}

ReplayResult project_replay(Network& net, SuperProject& r, int project, int cells) {
    const Cell s = start_of(r.px, r.py);
    r.hx = static_cast<std::int16_t>(s.x);
    r.hy = static_cast<std::int16_t>(s.y);
    ReplayResult out;
    int hx = s.x;
    int hy = s.y;
    for (int guard = 0; guard <= 2 * kMaxWalk && (cells < 0 || out.built < cells); ++guard) {
        const int res = project_build_step(net, project, r.flag, hx, hy, r.level);
        if (res == 1) {
            out.edge = true;
            break;
        }
        if (res < 0) {
            out.blocked = true;
            break;
        }
        ++out.built;
    }
    r.hx = static_cast<std::int16_t>(hx);
    r.hy = static_cast<std::int16_t>(hy);
    return out;
}

ReplayResult project_finished_line(Network& net, int project, int flag, int px, int py, int level, const Ships* ships) {
    const int d = project_dir(flag);
    const Cell s = start_of(px, py);
    // The cells where the game's step would wait now: their track pieces, put back after the replay.
    struct Kept {
        Cell at;
        std::array<std::uint8_t, kDrLevels> pieces{};
    };
    std::vector<Kept> kept;
    Cell c = s;
    for (int n = 0; n <= kMaxWalk && MapLayers::inside(c.x, c.y); ++n, c = neighbour(net.tables, c.x, c.y, d)) {
        if (!step_cell_free(net, c.x, c.y, level)) {
            Kept k{.at = c};
            for (int l = 0; l < kDrLevels; ++l) {
                k.pieces[static_cast<std::size_t>(l)] = net.map.track_sprite(c.x, c.y, l);
            }
            kept.push_back(k);
        }
    }
    SuperProject r;
    r.state = 1;
    r.flag = static_cast<std::int16_t>(flag);
    r.px = static_cast<std::int16_t>(px);
    r.py = static_cast<std::int16_t>(py);
    r.level = static_cast<std::int16_t>(level);
    std::vector<bool> lanes;
    if (ships != nullptr && net.rules.modern_construction) {
        lanes = city::ship_lanes(net, *ships);
    }
    int hx = s.x;
    int hy = s.y;
    ReplayResult out;
    out.blocked = !kept.empty();
    for (int guard = 0; guard <= 2 * kMaxWalk; ++guard) {
        const int res = build_step(net, project, flag, hx, hy, level, true, lanes.empty() ? nullptr : &lanes);
        if (res == 1) {
            out.edge = true;
            break;
        }
        ++out.built;
    }
    r.hx = static_cast<std::int16_t>(hx);
    r.hy = static_cast<std::int16_t>(hy);
    if (out.edge) {
        project_complete(net, project, r);
    }
    for (const Kept& k : kept) {
        for (int l = 0; l < kDrLevels; ++l) {
            const std::uint8_t was = k.pieces[static_cast<std::size_t>(l)];
            if (net.map.track_sprite(k.at.x, k.at.y, l) != was) {
                (void)net.map.set_track_sprite(k.at.x, k.at.y, l, was);
            }
        }
    }
    OA4_LOG_TRACE("sim", "super project {} finished line: S ({}, {}) -> H ({}, {}) L {}, {} cells, {} kept as they are",
                  project, s.x, s.y, hx, hy, level, out.built, kept.size());
    return out;
}

bool project_line_guard(const Network& net, const GameState& state, int x, int y, int level) {
    const SuperProject& a = state.super_projects[0];
    const SuperProject& b = state.super_projects[1];
    if (a.level + 1 != level && b.level + 1 != level) {
        return false;
    }
    if (net.tables.track_kind(piece_aliased(net, x, y, level - 1)) == 3) {
        return true;  // the guideway below: always protected
    }
    const std::uint8_t t = net.map.track_sprite(x, y, level);
    int d = 0;
    if (t == 0x45) {
        d = 1;
    } else if (t == 0x47) {
        d = 7;
    } else {
        return false;
    }
    // A tunnel piece: walk back to the edge and compare with P (never equal: quirk 8).
    Cell c{.x = x, .y = y};
    for (int k = 0; k < kMaxWalk; ++k) {
        c = neighbour(net.tables, c.x, c.y, d);
        if (c.x < 1 || c.y < 1 || c.x > kMapSize - 2) {
            break;
        }
    }
    return (c.x == a.px && c.y == a.py) || (c.x == b.px && c.y == b.py);
}

PickPreview project_preview(const Network& net, int project, int flag, int px, int py) {
    PickPreview out;
    out.start = start_of(px, py);
    out.level = project_level(net, flag, out.start.x, out.start.y);
    const int d = project_dir(flag);
    const auto cells_at = [&](int level) {
        std::vector<PreviewCell> cells;
        Cell c = out.start;
        for (int k = 0; k <= kMaxWalk && MapLayers::inside(c.x, c.y); ++k) {
            PreviewCell pc{.x = c.x, .y = c.y};
            const bool bl = project_blocked(net, c.x, c.y, level) || project_terrain_class(net, c.x, c.y) == 4;
            pc.blocked_l1 = project_blocked(net, c.x, c.y, level + 1);
            const bool ma = net.map.ma[MapLayers::index(c.x, c.y)] != 0;
            if (k == 0) {
                const int tc = project_terrain_class(net, c.x, c.y);
                const bool skipped = tc == 1 || tc == 2;  // the level test skips such a start cell (quirk 5)
                pc.blocked_l = bl && !skipped;
                pc.stall = (bl && skipped) || ma;
            } else {
                pc.blocked_l = bl;
                pc.stall = !bl && !pc.blocked_l1 && ma;
            }
            cells.push_back(pc);
            c = neighbour(net.tables, c.x, c.y, d);
        }
        return cells;
    };
    const auto first_failing = [](const std::vector<PreviewCell>& cells) {
        const auto it = std::find_if(cells.begin(), cells.end(),
                                     [](const PreviewCell& pc) { return pc.blocked_l || pc.blocked_l1; });
        return it - cells.begin();
    };
    if (out.level > 0) {
        out.cell_level = out.level;
        out.cells = cells_at(out.level);
    } else {
        // Refused: the two levels the rule tries; the ghost shows the one that runs farther (3 on a tie).
        std::vector<PreviewCell> at3 = cells_at(3);
        std::vector<PreviewCell> at4 = cells_at(4);
        const bool four = first_failing(at4) > first_failing(at3);
        out.cell_level = four ? 4 : 3;
        out.cells = std::move(four ? at4 : at3);
    }
    out.survey = project_survey(net, flag, px, py);
    out.cost = project_cost(project, out.survey, net.rules.fix.super_project_cost,
                            currency_rules(net.rules.params.currency).id);
    return out;
}

}  // namespace oa4::sim::transport
