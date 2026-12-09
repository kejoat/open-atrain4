// Map editing of the track tools (docs/spec/transport.md 3.8.2-3.8.2b): start level and checks, tunnel extent,
// combining pieces with the direction sets, junction records, the piece writer and the supports.
#include <algorithm>
#include <array>
#include <optional>
#include <vector>

#include "build_detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/super_project.hpp"

namespace oa4::sim::transport {
namespace {

constexpr std::uint32_t kDragPieces = 0x4B2E;  // 8 entries per tool: rail, rail bridge, road, monorail
constexpr std::uint32_t kDirectionSets = 0x4B4E;
constexpr int kNone = -100;                // "no start kind" (k0 none), distinct from every table kind
constexpr int kMaxTrackLevel = 11;         // levels 0..11 hold track; a view level above is "above ground"
constexpr int kExtentTests = 32;           // 454e:184a: at most 32 tests per side
constexpr int kFlexibleExtentTests = 128;  // #202: no own limit, only the area 8..120 ends a walk

// Piece kinds and route class a track tool works with (454e:1262, 3.8.1); variant of 454e:0006.
struct ToolKinds {
    int main;
    int slope;
    int second;
    int third;
    int cls;
    int variant;
};

ToolKinds tool_kinds(TrackTool t) noexcept {
    switch (t) {
        case TrackTool::rail:
        case TrackTool::bridge_rail:
            return {.main = 1, .slope = 4, .second = 5, .third = 9, .cls = 0, .variant = 0};
        case TrackTool::road:
        case TrackTool::bridge_road:
            return {.main = 6, .slope = 8, .second = 7, .third = -9, .cls = 1, .variant = 1};
        case TrackTool::tunnel_rail:
            return {.main = -3, .slope = -9, .second = 5, .third = -9, .cls = 0, .variant = 0};
        case TrackTool::tunnel_road:
            return {.main = -4, .slope = -9, .second = 7, .third = -9, .cls = 1, .variant = 0};
        case TrackTool::monorail:
            return {.main = 2, .slope = -9, .second = -9, .third = -9, .cls = 2, .variant = 2};
    }
    return {.main = 1, .slope = 4, .second = 5, .third = 9, .cls = 0, .variant = 0};
}

bool is_tunnel(TrackTool t) noexcept {
    return t == TrackTool::tunnel_rail || t == TrackTool::tunnel_road;
}
bool is_bridge(TrackTool t) noexcept {
    return t == TrackTool::bridge_rail || t == TrackTool::bridge_road;
}

detail::Builder builder_of(TrackTool t) noexcept {
    switch (t) {
        case TrackTool::rail:
            return detail::Builder::rail;
        case TrackTool::road:
            return detail::Builder::road;
        case TrackTool::monorail:
            return detail::Builder::monorail;
        case TrackTool::bridge_rail:
            return detail::Builder::bridge_rail;
        case TrackTool::bridge_road:
            return detail::Builder::bridge_road;
        case TrackTool::tunnel_rail:
        case TrackTool::tunnel_road:
            return detail::Builder::tunnel;
    }
    return detail::Builder::rail;
}

// Support piece of a tool (3.8.2b); tunnels have none.
int support_piece(TrackTool t) noexcept {
    switch (t) {
        case TrackTool::rail:
            return 0x3F;
        case TrackTool::road:
            return 0x3E;
        case TrackTool::monorail:
            return 0x3C;
        case TrackTool::bridge_rail:
            return 0x3D;
        case TrackTool::bridge_road:
            return 0x37;
        default:
            return -1;
    }
}

std::uint8_t piece_at(const Network& net, int x, int y, int level) {
    return net.map.track_sprite(x, y, level);
}
int kind_at(const Network& net, int x, int y, int level) {
    return net.tables.track_kind(piece_at(net, x, y, level));
}
int mh_flags(const Network& net, int x, int y) {
    return MapLayers::inside(x, y) ? net.map.height_flags(x, y) : 0;
}

// Index of piece t in the direction-set table for tool `tool` (3.8.2a).
int set_index(TrackTool tool, std::uint8_t t) noexcept {
    switch (tool) {
        case TrackTool::road:
        case TrackTool::bridge_road:
            return t - 0x6C;
        case TrackTool::monorail:
            return t - 0x60;
        case TrackTool::bridge_rail:
            return t < 0x7C ? t - 0x40 : t - 0x7C;
        default:
            return t - 0x40;
    }
}

using DirList = std::array<int, 5>;

// The piece's direction set with the branches that lead nowhere dropped (454e:1f18).
DirList connected(const Network& net, TrackTool tool, std::uint8_t t, int x, int y, int level) {
    const ToolKinds k = tool_kinds(tool);
    const int i = set_index(tool, t);
    DirList list{-1, -1, -1, -1, -1};
    for (int j = 0; j < 3; ++j) {
        list[static_cast<std::size_t>(j)] =
            i < 0 ? -1 : net.tables.i8(kDirectionSets + static_cast<std::uint32_t>(3 * i + j));
    }
    for (int j = 0; j < 3; ++j) {
        const int e = list[static_cast<std::size_t>(j)];
        if (e < 0) {
            continue;
        }
        const Cell n = neighbour(net.tables, x, y, e);
        const std::uint8_t p = piece_at(net, n.x, n.y, level);
        const int pk = net.tables.track_kind(p);
        bool keep = (pk == k.main || pk == k.slope || pk == k.third) && route_next(net.tables, k.cls, p, e) != -1;
        if (!keep && level > 0) {
            const std::uint8_t below = piece_at(net, n.x, n.y, level - 1);
            keep = net.tables.track_kind(below) == k.slope && route_next(net.tables, k.cls, below, e) != -1 &&
                   mh_flags(net, n.x, n.y) == 3;
        }
        if (!keep) {
            list[static_cast<std::size_t>(j)] = -1;
        }
    }
    return list;
}

void sort3(DirList& l) {
    std::sort(l.begin(), l.begin() + 3);
}

// Looks the first three entries up in the direction-set table: rail-type tools entries 0..31, road-type 32..38.
int lookup_set(const Network& net, TrackTool tool, const DirList& l) {
    const bool road = tool_kinds(tool).cls == 1;
    const int first = road ? 32 : 0;
    const int last = road ? 38 : 31;
    for (int i = first; i <= last; ++i) {
        bool match = true;
        for (int j = 0; j < 3 && match; ++j) {
            match =
                net.tables.i8(kDirectionSets + static_cast<std::uint32_t>(3 * i + j)) == l[static_cast<std::size_t>(j)];
        }
        if (match) {
            return i;
        }
    }
    return -1;
}

int piece_of_set(TrackTool tool, int i) noexcept {
    if (tool_kinds(tool).cls == 1) {
        return 0x8C + (i - 32);
    }
    return tool == TrackTool::monorail ? 0x60 + i : 0x40 + i;
}

void add_direction(DirList& l, int dir) {
    if (dir < 0 || std::find(l.begin(), l.begin() + 3, dir) != l.begin() + 3) {
        return;
    }
    const auto free_slot = std::find(l.begin(), l.end(), -1);
    if (free_slot != l.end()) {
        *free_slot = dir;
    }
}

// combine(t, a, b) (454e:1c34).
std::uint8_t combine(const Network& net, TrackTool tool, std::uint8_t t, int x, int y, int level, int a, int b) {
    DirList l = connected(net, tool, t, x, y, level);
    add_direction(l, a);
    add_direction(l, b);
    const auto n = std::count_if(l.begin(), l.end(), [](int v) { return v != -1; });
    const int cls = tool_kinds(tool).cls;
    if (tool == TrackTool::monorail && n > 2) {
        return t;
    }
    if (cls == 1 && n > 2) {
        return 0x8E;
    }
    if (n > 3) {
        return t;
    }
    sort3(l);
    if (l[0] == -1) {
        if (l[1] == -1) {
            l[1] = (a + 4) & 7;
        } else if ((tool == TrackTool::rail || tool == TrackTool::bridge_rail) &&
                   (((l[1] - l[2]) & 7) == 1 || ((l[2] - l[1]) & 7) == 1)) {
            l[0] = (a + 4) & 7;
        }
        sort3(l);
    }
    const int i = lookup_set(net, tool, l);
    return i < 0 ? t : static_cast<std::uint8_t>(piece_of_set(tool, i));
}

void remove_direction(DirList& l, int dir) {
    const auto it = std::find(l.begin(), l.end(), dir);
    if (it != l.end()) {
        *it = -1;
    }
}

// uncombine(t, a, b) (454e:1e2e).
std::uint8_t uncombine(const Network& net, TrackTool tool, std::uint8_t t, int x, int y, int level, int a, int b) {
    DirList l = connected(net, tool, t, x, y, level);
    remove_direction(l, a);
    if (b >= 0) {
        remove_direction(l, b);
    }
    sort3(l);
    const int i = lookup_set(net, tool, l);
    return i < 0 ? kNoSprite : static_cast<std::uint8_t>(piece_of_set(tool, i));
}

bool is_switch(int t) noexcept {
    return t >= 0x50 && t <= 0x5F;
}

// cell_free of the drag price: the land of one cell (0 if not buildable).
int cell_land(const Network& net, int x, int y, int level, int view_level) {
    return cell_free(net, x, y, level, 1, 1, 0, view_level);
}

struct StartLevel {
    int level = -1;
    int kind = kNone;
};

bool screen_row_inside(int x, int ys, int l) {
    return MapLayers::inside(x, ys + 2 * l);
}

// Search flags of 1f6e:0996.
constexpr unsigned kSearchBelow = 1;  // a slope piece of the tool at l - 1 with MH bits 6-7 = 3 (a slope top)
constexpr unsigned kSearchHere = 2;   // a piece of the tool's kinds at l; any other non-zero kind ends with -1
constexpr unsigned kSearchAbove = 4;  // a piece of the tool's kinds at l + 1 (the same map cell)

// 1f6e:0996: from level min(view, 11) down to 0 on the map cells (x, ys + 2l), rows past 127 skipped, the first level
// that matches by `flags`; -1 if none. `last` = the last piece read (0xFF if none): the start kind of the drag and
// the piece the slope tool tests with route_next.
int track_search(const Network& net, const ToolKinds& k, int x, int ys, int view_level, unsigned flags,
                 std::uint8_t& last) {
    const auto matches = [&](std::uint8_t t, int y, bool station) {
        const int kt = net.tables.track_kind(t);
        return kt == k.main || kt == k.second || kt == k.third ||
               (station && (kt == kKindStation || kt == kKindStation2)) || (kt == k.slope && mh_flags(net, x, y) == 0);
    };
    last = kNoSprite;
    for (int l = std::min(view_level, 11); l >= 0; --l) {
        const int y = ys + 2 * l;
        if (!screen_row_inside(x, ys, l)) {
            continue;
        }
        if ((flags & kSearchHere) != 0) {
            last = piece_at(net, x, y, l);
            if (matches(last, y, true)) {
                return l;
            }
            if (net.tables.track_kind(last) != 0) {
                return -1;
            }
        }
        if ((flags & kSearchBelow) != 0 && l > 0) {
            last = piece_at(net, x, y, l - 1);
            if (net.tables.track_kind(last) == k.slope && mh_flags(net, x, y) == 3) {
                return l;
            }
        }
        if ((flags & kSearchAbove) != 0) {
            last = piece_at(net, x, y, l + 1);
            if (matches(last, y, true)) {
                return l;
            }
        }
    }
    return -1;
}

// Start cell level and kind (3.8.2 "Start cell and level").
StartLevel start_level(const Network& net, const DragRequest& req) {
    const ToolKinds k = tool_kinds(req.tool);
    const int v = std::min(req.view_level, 11);
    int l0 = -1;
    // Flexible tunnels above ground (#202): no tunnel view, so the level is found like the rail tool's.
    if (is_tunnel(req.tool) && !(flexible_tunnels_on(net.rules) && req.view_level > kMaxTrackLevel)) {
        l0 = req.tunnel_level;
    } else {
        for (int l = v; l >= 0; --l) {
            const int y = req.ys + 2 * l;
            if (!screen_row_inside(req.x, req.ys, l)) {
                continue;
            }
            if (piece_at(net, req.x, y, l) != kNoSprite || net.map.cell_sprite(req.x, y, l) != kNoSprite ||
                l < net.map.ground_level(req.x, y)) {
                l0 = l;
                break;
            }
        }
        if (l0 >= 0) {
            const int y = req.ys + 2 * l0;
            const int occ = occupancy(net, req.x, y, l0);
            const bool kept = occ == 0x80 || occ == 0x82 || occ == 0x83 || occ == 0x84 || occ == 0x85 || occ == 0xFE;
            if (!kept || net.map.cell_sprite(req.x, y, l0) == kNoSprite) {
                l0 = -1;
            }
        }
    }
    std::uint8_t last = kNoSprite;
    const int l1 = track_search(net, k, req.x, req.ys, req.view_level, kSearchHere | kSearchBelow, last);
    if (l1 >= 0 && l1 >= l0) {
        return {.level = l1, .kind = net.tables.track_kind(last)};
    }
    // #400 (Modern): no track of the tool's kinds under the press - the chosen height instead of the ground. The start
    // kind is the piece there (a piece of another tool is refused by the start checks as in the original). A row
    // outside the map or a level inside the hill gives level -1 (refused with 0x14 0x39, the level check's message).
    if (const int h = chosen_build_height(net.rules, req); h >= 0) {
        if (!screen_row_inside(req.x, req.ys, h) || h < net.map.ground_level(req.x, req.ys + 2 * h)) {
            OA4_LOG_DEBUG("transport", "build height {} at ({}, {}): outside the map or inside the terrain", h, req.x,
                          req.ys + 2 * h);
            return {.level = -1, .kind = kNone};
        }
        return {.level = h, .kind = net.tables.track_kind(piece_at(net, req.x, req.ys + 2 * h, h))};
    }
    if (l1 >= l0) {
        return {.level = l1, .kind = net.tables.track_kind(last)};
    }
    return {.level = l0, .kind = kNone};
}

Message start_checks(const Network& net, const DragRequest& req, const StartLevel& start) {
    const ToolKinds k = tool_kinds(req.tool);
    const int k0 = start.kind;
    const int level = start.level;
    const int x = req.x;
    const int y = req.ys + 2 * level;
    const bool tunnel = is_tunnel(req.tool);
    if (req.remove) {
        bool refused = false;
        if (req.tool == TrackTool::rail || req.tool == TrackTool::road) {
            const bool crossing = k0 == kKindCrossingOpen || k0 == kKindCrossingClosed;
            refused = !crossing && (k0 == 5 || k0 == 7 || (k0 != k.main && k0 != k.second && k0 != k.third));
        } else if (tunnel) {
            refused = k0 != 5 && k0 != 7;
        } else {
            refused = k0 != k.main && k0 != k.second && k0 != k.third;
        }
        if (refused) {
            return {.a = 0x14, .b = 0x28};
        }
    }
    if (level < 0 || level > 11) {
        return {.a = 0x14, .b = 0x39};
    }
    if (tunnel) {
        // Flexible tunnels (#202) may start outside the terrain: the drag line's entry decides (tunnel_line).
        if (net.map.max_corner(x, y) < 4 * level && !flexible_tunnels_on(net.rules)) {
            return {.a = 0x14, .b = 0x39};
        }
    } else if (k.variant == 0 || k.variant == 1) {
        const bool bad =
            k.variant == 0 ? (k0 == 6 || k0 == 8 || k0 == 7 || k0 == 2) : (k0 == 1 || k0 == 4 || k0 == 5 || k0 == 2);
        if (bad) {
            return {.a = 0x14, .b = 0x4F};
        }
    } else {
        if (k0 != 2 && k0 != kKindStation2) {
            return {.a = 0x14, .b = 0x4F};
        }
        const PlatformCell hit = platform_lookup(net, x, y, level);
        if (hit.station >= 0) {
            // #199: with tweak.monorail_any_platform (Modern) every track row of the station is a valid start.
            const bool track_row = hit.kind == 2 && (hit.index == 4 || monorail_any_platform_on(net.rules));
            if (!track_row) {
                return {.a = 0x17, .b = 0x61};
            }
        } else if (k0 != 2) {
            return {.a = 0x14, .b = 0x4E};
        }
    }
    if (is_bridge(req.tool) || req.tool == TrackTool::monorail) {
        if (clearance(net, x, y, level) <= 0 || level < 4) {
            return req.remove ? Message{.a = 0x14, .b = 0x28} : Message{.a = 0x14, .b = 0x4E};
        }
    }
    return {};
}

bool outside_build_area(Cell c) noexcept {
    return c.x < 8 || c.x > 120 || c.y < 8 || c.y > 120;
}

// One side of the tunnel extent (454e:184a): from `start` along `dir` to the first cell outside the terrain (all
// corners <= 4L), testing `start` itself first; at most `tests` tests (the original: 32), a step leaving 8..120 ends
// the walk unfound. `end` is where the walk stopped (the found cell, else the cell after the last step), `count` the
// steps taken.
struct ExtentWalk {
    Cell end{};
    int count = 0;
    bool found = false;
};
ExtentWalk extent_walk(const Network& net, Cell start, int level, int dir, int tests) {
    Cell c = start;
    for (int k = 0; k < tests; ++k) {
        if (net.map.max_corner(c.x, c.y) <= 4 * level) {
            return {.end = c, .count = k, .found = true};
        }
        c = neighbour(net.tables, c.x, c.y, dir);
        if (outside_build_area(c)) {
            return {.end = c, .count = k + 1, .found = false};
        }
    }
    return {.end = c, .count = tests, .found = false};
}

// Flexible tunnels (#202): where the drag line from `start` over `steps` cells along `dir` enters the terrain at
// `level` - `start` itself when a corner of it lies above 4L (the only case the original knows), else the first cell
// after it that does. nullopt when the line stays outside or leaves the area 8..120 first.
std::optional<Cell> tunnel_entry(const Network& net, Cell start, int level, int dir, int steps) {
    Cell c = start;
    for (int n = 0;; ++n) {
        if (net.map.max_corner(c.x, c.y) > 4 * level) {
            return c;
        }
        if (n >= steps) {
            return std::nullopt;
        }
        c = neighbour(net.tables, c.x, c.y, dir);
        if (outside_build_area(c)) {
            return std::nullopt;
        }
    }
}

// Tunnel extent (454e:184a): the first cell outside the terrain on each side of the clicked cell (flexible tunnels:
// of the drag line's entry, with walks up to the area's edge); the drag runs from the end in d over both counts.
// Valid when both sides found one and the ends differ.
struct TunnelLine {
    bool entered = false;  // the walks ran (always without flexible tunnels)
    ExtentWalk ahead{};    // in d
    ExtentWalk back{};     // in d + 4
    [[nodiscard]] bool valid() const noexcept { return entered && ahead.found && back.found && ahead.end != back.end; }
};
TunnelLine tunnel_line(const Network& net, Cell start, int level, int d, int steps) {
    const bool flexible = flexible_tunnels_on(net.rules);
    Cell entry = start;
    if (flexible) {
        const std::optional<Cell> e = tunnel_entry(net, start, level, d, steps);
        if (!e) {
            OA4_LOG_DEBUG("transport",
                          "flexible tunnel: the drag from ({}, {}) d {} over {} cells never enters the "
                          "terrain at level {}",
                          start.x, start.y, d, steps, level);
            return {};
        }
        entry = *e;
    }
    const int tests = flexible ? kFlexibleExtentTests : kExtentTests;
    return {.entered = true,
            .ahead = extent_walk(net, entry, level, d, tests),
            .back = extent_walk(net, entry, level, (d + 4) & 7, tests)};
}

}  // namespace

namespace detail {

bool pillar_free(const Network& net, Builder b, int x, int y, int level) {
    if (piece_at(net, x, y, level) != kNoSprite) {
        return false;
    }
    const std::uint8_t s = net.map.cell_sprite(x, y, level);
    if (b == Builder::bridge_rail || b == Builder::bridge_road) {
        return s == 0x34 || s == kNoSprite;
    }
    if (b == Builder::project && s == 0x34) {
        return true;
    }
    return buildable_class(s) != 0;
}

int supports(Network& net, Builder b, int piece, int x, int y, int level, bool remove, std::uint16_t drag_cells) {
    if (level <= 0) {
        return 0;
    }
    const int g = net.map.ground_level(x, y);
    if ((b == Builder::rail || b == Builder::road) && g < 3 && level > 2) {
        return -1;
    }
    if (!remove) {
        for (int l = std::max(g, 0); l < level; ++l) {
            if (!pillar_free(net, b, x, y, l)) {
                return 0;
            }
        }
    }
    const bool bridge = b == Builder::bridge_rail || b == Builder::bridge_road;
    const bool ground_tool =
        b == Builder::rail || b == Builder::road || b == Builder::monorail || b == Builder::station;
    int stop = 0;
    for (int m = level - 1; m >= 0; --m) {
        if (kind_at(net, x, y, m) > 0) {
            return 0;
        }
        const int occ = occupancy(net, x, y, m);
        if (occ == 0) {
            continue;
        }
        if (bridge) {
            if (occ == 0x82 || occ == 0xFE) {
                stop = m;
                break;
            }
            continue;
        }
        if (b == Builder::tunnel) {
            if (occ == 0x82 || occ == 0xFE) {
                stop = m;
                break;
            }
            return -1;
        }
        if (!ground_tool) {
            continue;
        }
        if (occ == 0xFD) {
            return 0;
        }
        if (occ == 0x81) {
            if (b != Builder::monorail) {
                return -1;
            }
            stop = m;  // the monorail is not refused over water, but the walk stops there
            break;
        }
        if (occ == 0x80) {
            continue;
        }
        stop = m;
        break;
    }
    if (remove) {
        for (int m = stop; m < level; ++m) {
            const int k = kind_at(net, x, y, m);
            if (k == -2 || k == -3) {
                (void)net.map.set_track_sprite(x, y, m, kNoSprite);
            }
        }
        return 0;
    }
    for (int m = stop; m < level; ++m) {
        const int occ = occupancy(net, x, y, m);
        if (occ == 0x82) {
            (void)net.map.set_track_sprite(x, y, m, 0x0F);  // soil levels get 0x0F also under pillar-less cells
        } else if (occ != 0xFE && piece >= 0 && !(bridge && drag_cells % 3 == 2)) {
            // Bridge pillars stand under two of every three bridge cells (quirk 22).
            (void)net.map.set_track_sprite(x, y, m, static_cast<std::uint8_t>(piece));
        }
    }
    return 0;
}

bool track_catalogue_nearly_full(const Network& net, int cells) {
    int used = 0;
    for (std::size_t e = 1; e < kTrackEntries; ++e) {
        if (net.map.dc[kCellTypes + e] != 0) {
            ++used;
        }
    }
    return used + cells > static_cast<int>(kTrackEntries) - 1;
}

int buildable_class(std::uint8_t s) noexcept {
    if (s <= 6) {
        return 1;
    }
    switch (s) {
        case 0xB3:
            return 2;
        case 0xBC:
            return 3;
        case 0xBD:
            return 4;
        case 0xFF:
            return 5;
        case 0x36:
            return 6;
        default:
            return 0;
    }
}

}  // namespace detail

int occupancy(const Network& net, int x, int y, int level) {
    const std::uint8_t s = net.map.cell_sprite(x, y, level);
    const int cls = net.tables.land_class(s);
    if (cls != 0) {
        return cls;
    }
    if (MapLayers::inside(x, y) && level < net.map.ground_level(x, y)) {
        return 0xFE;
    }
    return 0;
}

int clearance(const Network& net, int x, int y, int level) {
    // 1f6e:0b48 reads the occupancy of the cell itself at every level; only the row bound y + 2l < 128 comes from the
    // screen-column walk it was written for.
    for (int l = level; l >= 0; --l) {
        if (y + 2 * l >= kMapSize || !MapLayers::inside(x, y)) {
            continue;
        }
        if (occupancy(net, x, y, l) != 0) {
            return level - l;
        }
    }
    return level + 1;
}

PlatformCell platform_lookup(const Network& net, int x, int y, int level) {
    for (std::size_t s = 0; s < net.stations.count(); ++s) {
        if (net.stations.level(s) != level) {
            continue;
        }
        const int c = net.stations.byte(s, kStopKind) & 0x0F;
        const std::uint8_t pa = net.stations.byte(s, kStationTrack);
        const std::uint8_t pb = net.stations.byte(s, kStationTrack + 1);
        const int rows = 2 + ((pa & 0x30U) != 0 ? 3 : 0) + ((pb & 0x30U) != 0 ? 3 : 0);
        const int across = (c + 2) & 7;
        Cell row = {.x = net.stations.x(s), .y = net.stations.y(s)};
        for (int k = 0; k < 2; ++k) {
            row = neighbour(net.tables, row.x, row.y, (across + 4) & 7);
        }
        for (int r = 0; r < rows; ++r) {
            Cell cell = row;
            for (int j = 0; j < 5; ++j) {
                if (cell.x == x && cell.y == y) {
                    if (r == 0) {
                        return {.station = static_cast<int>(s), .kind = 0, .index = 0};
                    }
                    if (r % 3 == 0) {
                        return {.station = static_cast<int>(s), .kind = 1, .index = r / 3};
                    }
                    return {.station = static_cast<int>(s), .kind = 2, .index = (r / 3) * 2 + (r % 3 == 2 ? 1 : 0)};
                }
                cell = neighbour(net.tables, cell.x, cell.y, across);
            }
            row = neighbour(net.tables, row.x, row.y, c);
        }
    }
    return {};
}

bool monorail_any_platform_on(const RuleOptions& rules) noexcept {
    return rules.modern_construction && rules.tweak.monorail_any_platform;
}

int chosen_build_height(const RuleOptions& rules, const DragRequest& req) noexcept {
    const bool tool = req.tool == TrackTool::rail || req.tool == TrackTool::road || is_bridge(req.tool);
    if (!rules.modern_construction || !tool || req.remove || req.height < kFirstBuildHeight ||
        req.height > kLastBuildHeight || req.height > req.view_level) {
        return -1;
    }
    return req.height;
}

namespace {

// #199: direction d runs along the rows of station s (its tracks, a = c + 2), in either sense.
bool along_station_rows(const Network& net, int s, int d) {
    const int c = net.stations.byte(static_cast<std::size_t>(s), kStopKind) & 0x0F;
    return d >= 0 && (d & 3) == ((c + 2) & 3);
}

}  // namespace

RecordInsert junction_insert(Network& net, bool road, int x, int y, int level) {
    std::vector<std::uint8_t>& table = road ? net.pb : net.ap;
    const std::size_t records = road ? kPbRecords : kApRecords;
    const std::size_t stride = road ? kPbBytes : kApBytes;
    for (std::size_t i = 0; i < records; ++i) {
        const std::size_t o = i * stride;
        if (table[o] == 0) {
            table[o] = static_cast<std::uint8_t>(x);
            table[o + 1] = static_cast<std::uint8_t>(y);
            table[o + 2] = static_cast<std::uint8_t>(level);
            std::fill_n(table.begin() + static_cast<std::ptrdiff_t>(o + 3), stride - 3, std::uint8_t{0});
            if (road) {
                net.extra_buses.junction_created(i);  // the fields of buses 21..30 (#377)
            }
            OA4_LOG_TRACE("transport", "{} record {} inserted for ({}, {}) L{}", road ? "PB" : "AP", i, x, y, level);
            return RecordInsert::inserted;
        }
        if (table[o] == x && table[o + 1] == y && table[o + 2] == level) {
            return RecordInsert::exists;
        }
    }
    // PB: the original also looks at a 151st position after the table; the remake does not write outside it.
    OA4_LOG_DEBUG("transport", "{} table full: no record for ({}, {}) L{}", road ? "PB" : "AP", x, y, level);
    return RecordInsert::full;
}

bool junction_delete(Network& net, bool road, int x, int y, int level) {
    std::vector<std::uint8_t>& table = road ? net.pb : net.ap;
    const std::size_t records = road ? kPbRecords : kApRecords;
    const std::size_t stride = road ? kPbBytes : kApBytes;
    for (std::size_t i = 0; i < records; ++i) {
        const std::size_t o = i * stride;
        if (table[o] == 0) {
            return false;
        }
        if (table[o] == x && table[o + 1] == y && table[o + 2] == level) {
            std::size_t last = i;
            while (last + 1 < records && table[(last + 1) * stride] != 0) {
                ++last;
            }
            std::copy(table.begin() + static_cast<std::ptrdiff_t>(o + stride),
                      table.begin() + static_cast<std::ptrdiff_t>((last + 1) * stride),
                      table.begin() + static_cast<std::ptrdiff_t>(o));
            std::fill_n(table.begin() + static_cast<std::ptrdiff_t>(last * stride), stride, std::uint8_t{0});
            if (road) {
                net.extra_buses.junction_deleted(i, last);  // the fields of buses 21..30 (#377) move along
            }
            OA4_LOG_TRACE("transport", "{} record {} deleted for ({}, {}) L{}", road ? "PB" : "AP", i, x, y, level);
            return true;
        }
    }
    return false;
}

namespace {

// write_piece(x, y, L, P) (454e:1570): 0 written, -1 refused (nothing written). Step 1 is the Super Project line
// guard 454e:175a (super-projects.md 7). The original ignores set_piece's result: a full track catalogue leaves the
// cell as it was, yet the cell counts as built and the drag books it (quirk, #159; Classic and Modern alike).
int write_piece(Network& net, const GameState& state, TrackTool tool, int x, int y, int level, std::uint8_t piece,
                int view_level) {
    if (project_line_guard(net, state, x, y, level)) {
        return -1;
    }
    const bool remove = piece == kNoSprite;
    if (!remove && (tool == TrackTool::rail || tool == TrackTool::road || tool == TrackTool::monorail) &&
        cell_free(net, x, y, level, 1, 1, 0, view_level) == 0) {
        return -1;
    }
    if (is_bridge(tool) || tool == TrackTool::monorail) {
        if (net.map.max_corner(x, y) > 4 * level) {
            return -1;
        }
        if (is_bridge(tool) && net.map.ground_level(x, y) >= 3) {
            return -1;  // bridge cells only over ground below level 3 (skipped silently)
        }
    }
    if (detail::supports(net, builder_of(tool), support_piece(tool), x, y, level, remove, net.drag_cells) < 0 &&
        !is_tunnel(tool)) {
        return -1;
    }
    const std::uint8_t old = piece_at(net, x, y, level);
    if (level <= 2) {
        if (piece >= 0x70 && piece <= 0x77) {
            (void)net.map.set_cell_sprite(x, y, level + 1, kNoSprite);
        } else if (remove && old >= 0x70 && old <= 0x77) {
            (void)net.map.set_cell_sprite(x, y, level + 1, level == 2 ? 0 : 0x36);
        }
    }
    const std::uint8_t db = net.map.cell_sprite(x, y, level);
    if ((db != kNoSprite && db != 0xB3) || (remove && db == 0xB3)) {
        (void)net.map.set_cell_sprite(x, y, level, 1);
    }
    if (!net.map.set_track_sprite(x, y, level, piece)) {
        OA4_LOG_DEBUG("transport", "write_piece ({}, {}) L{} = {:#04x}: track catalogue full, counted as built", x, y,
                      level, piece);
    }
    return 0;
}

}  // namespace

bool flexible_tunnels_on(const RuleOptions& rules) noexcept {
    return rules.modern_construction && rules.tweak.flexible_tunnels;
}

std::optional<TunnelPreview> tunnel_preview(const Network& net, const DragRequest& req) {
    if (!is_tunnel(req.tool) || req.dir < 0) {
        return std::nullopt;
    }
    const StartLevel start = start_level(net, req);
    if (!start_checks(net, req, start).none()) {
        return std::nullopt;  // the original refuses at the press: no drag, no line
    }
    const int level = start.level;
    const Cell from{.x = req.x, .y = req.ys + 2 * level};
    const TunnelLine line = tunnel_line(net, from, level, req.dir, req.steps);
    if (!line.entered) {
        // Flexible tunnels (#202): the drag never reaches the terrain; its own line, refused.
        Cell end = from;
        for (int n = 0; n < req.steps; ++n) {
            end = neighbour(net.tables, end.x, end.y, req.dir);
        }
        return TunnelPreview{.level = level, .ahead = end, .back = from, .valid = false};
    }
    return TunnelPreview{.level = level, .ahead = line.ahead.end, .back = line.back.end, .valid = line.valid()};
}

// Remake extra auto-connect on removal (transport.md 3.8.3b): after a remove drag, a piece next to a visited cell
// whose route no longer leads back into that cell loses that side, when what is left is a piece of the set table (a T
// becomes a curve or a straight; a straight would become a lone side, so it stays: that is how a line ends). The road
// junction 0x8E and cells with a vehicle are left alone; a switch that becomes a plain piece loses its junction record.
// Books nothing. Returns the pieces rewritten.
int clean_open_ends(Network& net, const GameState& state, TrackTool tool, Cell from, int dir, int steps, int level,
                    int view_level) {
    const ToolKinds k = tool_kinds(tool);
    int cleaned = 0;
    Cell c = from;
    for (int n = 0; n <= steps; ++n) {
        for (int e = 0; e < 8; ++e) {
            const Cell m = neighbour(net.tables, c.x, c.y, e);
            if (!MapLayers::inside(m.x, m.y) || vehicle_at(net, m.x, m.y, level) >= 0) {
                continue;
            }
            const std::uint8_t t = piece_at(net, m.x, m.y, level);
            if (net.tables.track_kind(t) != k.main || t == 0x8E) {
                continue;
            }
            const int side = (e + 4) & 7;  // the neighbour's side toward the visited cell
            const int i = set_index(tool, t);
            if (i < 0) {
                continue;
            }
            DirList raw{-1, -1, -1, -1, -1};
            for (int j = 0; j < 3; ++j) {
                raw[static_cast<std::size_t>(j)] =
                    net.tables.i8(kDirectionSets + static_cast<std::uint32_t>(3 * i + j));
            }
            const DirList live = connected(net, tool, t, m.x, m.y, level);
            if (std::find(raw.begin(), raw.begin() + 3, side) == raw.begin() + 3 ||
                std::find(live.begin(), live.begin() + 3, side) != live.begin() + 3) {
                continue;  // no side toward the cell, or the cell still connects back
            }
            remove_direction(raw, side);
            sort3(raw);
            const int set = lookup_set(net, tool, raw);
            if (set < 0) {
                continue;
            }
            const auto piece = static_cast<std::uint8_t>(piece_of_set(tool, set));
            const int below = level > 0 ? kind_at(net, m.x, m.y, level - 1) : 0;
            if (piece == t || below == kKindRailSlope || below == kKindRoadSlope) {
                continue;
            }
            if (is_switch(t)) {
                (void)junction_delete(net, false, m.x, m.y, level);  // a switch that is none any more
            }
            if (write_piece(net, state, tool, m.x, m.y, level, piece, view_level) == 0) {
                ++cleaned;
                OA4_LOG_DEBUG("transport", "auto-connect: piece {:#x} at ({}, {}) L{} loses the open side {} -> {:#x}",
                              t, m.x, m.y, level, side, piece);
            }
        }
        if (n < steps) {
            c = neighbour(net.tables, c.x, c.y, dir);
        }
    }
    return cleaned;
}

namespace {

enum class DragPlan : std::uint8_t {
    start_refused,  // a start check refused (out.refusal)
    refused,        // the tunnel extent failed (out.refusal), after the start checks
    nothing,        // building with the end on the start cell: out.price is that one cell's (the preview's 0-step line)
    walk,           // go on with the cells
};

// Price over the s + 1 cells of a line (454e:22f8 -> 25ec): cost + land, filtered by the price rules.
DragPrice line_price(const Network& net, const GameState& state, const DragRequest& req, int level, Cell from, int dir,
                     int steps) {
    std::int32_t land = 0;
    Cell c = from;
    for (int n = 0; n <= steps; ++n) {
        land += cell_land(net, c.x, c.y, level, req.view_level);
        if (n < steps) {
            c = neighbour(net.tables, c.x, c.y, dir);
        }
    }
    DragPrice price = drag_price(req.tool, req.remove, steps, land, level, dir >= 0 && dir % 2 == 0,
                                 net.rules.fix.drag_price_overflow, net.rules.params);
    price.cost =
        filtered_price(net, state, original_tool(req.tool), steps + 1, level, req.remove, price.shown()) - price.land;
    return price;
}

// What 454e:0006 does before the cell walk - start level and checks, tunnel extent, the price 22f8 -> 25ec - reading
// the map only. Fills out.level, refusal, start, dir, steps and price.
DragPlan plan_drag(const Network& net, const GameState& state, const DragRequest& req, DragResult& out) {
    const StartLevel start = start_level(net, req);
    out.level = start.level;
    out.refusal = start_checks(net, req, start);
    if (!out.refusal.none()) {
        OA4_LOG_DEBUG("transport", "drag refused at the start: ({:#x}, {:#x}) level {} kind {}", out.refusal.a,
                      out.refusal.b, start.level, start.kind);
        return DragPlan::start_refused;
    }
    const int level = start.level;
    Cell from{.x = req.x, .y = req.ys + 2 * level};
    int dir = req.dir;
    int steps = dir < 0 ? 0 : req.steps;
    // Start = cursor in build mode: nothing is built (the tunnel tool refuses below); the preview still prices the
    // one cell (454e:184a -> 22f8 with start = end, verified in DOSBox: GLEIS and BRUECKE, #194).
    const bool nothing = dir < 0 && !req.remove && !is_tunnel(req.tool);
    if (is_tunnel(req.tool)) {
        const TunnelLine line = dir < 0 ? TunnelLine{} : tunnel_line(net, from, level, dir, steps);
        if (!line.valid()) {
            out.refusal = {.a = 0x14, .b = 0x28};
            if (line.entered) {
                // The preview (454e:184a) prices the line between the walks' ends all the same, found or not
                // (verified: Goeteborg level 3, 57 steps, 192,375,000 DM, #322); the drag itself is refused.
                out.price = line_price(net, state, req, level, line.ahead.end, (dir + 4) & 7,
                                       line.ahead.count + line.back.count);
            }
            return DragPlan::refused;
        }
        from = line.ahead.end;
        dir = (dir + 4) & 7;
        steps = line.ahead.count + line.back.count;
    }
    out.start_x = from.x;
    out.start_y = from.y;
    out.dir = dir;
    out.steps = steps;
    out.price = line_price(net, state, req, level, from, dir, steps);
    return nothing ? DragPlan::nothing : DragPlan::walk;
}

}  // namespace

DragResult track_drag(Network& net, GameState& state, const DragRequest& req, bool free, bool apply) {
    OA4_LOG_SCOPE("track_drag", "tool={} remove={} cursor=({}, {}) view={} dir={} steps={} free={} apply={}",
                  static_cast<int>(req.tool), req.remove, req.x, req.ys, req.view_level, req.dir, req.steps, free,
                  apply);
    DragResult out;
    if (apply) {
        net.tool_variant = 0;  // opening a track tool with the straight variant (454e:21c2)
    }
    const ToolKinds k = tool_kinds(req.tool);
    const DragPlan plan = plan_drag(net, state, req, out);
    if (plan == DragPlan::start_refused) {
        return out;
    }
    if (apply) {
        net.drag_cells = 0;  // 454e:02fe, once the start checks passed
    }
    if (plan != DragPlan::walk) {
        return out;
    }
    const int level = out.level;
    // The clearance is taken once, at the clicked cell (454e:02ad), and reused for every cell's crossing test.
    const int clear = clearance(net, req.x, req.ys + 2 * level, level);
    const int dir = out.dir;
    const int steps = out.steps;
    if (!free && !can_afford(state, out.price.shown())) {
        out.refused_cash = true;
        OA4_LOG_DEBUG("transport", "drag refused: cash {} < price {}", state.cash, out.price.shown());
        return out;
    }
    if (!apply) {
        return out;
    }
    Cell c{.x = out.start_x, .y = out.start_y};
    for (int n = 0; n <= steps; ++n) {
        ++out.visited;
        if (!req.remove) {
            ++net.drag_cells;
        }
        // Directions to combine: start a = d; end a = d + 4; inner cells a = d, b = d + 4 (3.8.2 "Per cell").
        int ca = dir;
        int cb = -1;
        if (n > 0 && n == steps) {
            ca = (dir + 4) & 7;
        } else if (n > 0) {
            cb = (dir + 4) & 7;
        }
        if (vehicle_at(net, c.x, c.y, level) < 0) {
            const std::uint8_t t = piece_at(net, c.x, c.y, level);
            const int kt = net.tables.track_kind(t);
            int p = -1;
            bool any_platform = false;  // #199: a station track 0..3 becomes S-Bahn track
            if (!req.remove) {
                // Monorail: a DB sprite at L or a station track cell suppresses only the new piece of step 2; the
                // combining of step 3 still runs.
                bool no_new = false;
                if (req.tool == TrackTool::monorail) {
                    if (net.map.cell_sprite(c.x, c.y, level) != kNoSprite) {
                        no_new = true;
                    } else if (kt == kKindStation || kt == kKindStation2) {
                        no_new = true;
                        const PlatformCell hit = platform_lookup(net, c.x, c.y, level);
                        if (hit.station >= 0 && hit.kind == 2 && hit.index == 4) {
                            p = t == 0x80 ? 0x61 : 0x63;
                        } else if (hit.station >= 0 && hit.kind == 2 && monorail_any_platform_on(net.rules) &&
                                   along_station_rows(net, hit.station, dir)) {
                            // #199: tracks 0..3 only for a drag along the rows, so a drag across the station leaves
                            // its rail tracks alone (the fifth track converts in any direction, as the original).
                            // By axis: these rows have entrance pieces 0x81 / 0x83, which row 7 never has.
                            p = (t == 0x80 || t == 0x81) ? 0x61 : 0x63;
                            any_platform = true;
                        }
                    }
                }
                if (kt == 0) {
                    if (!no_new) {
                        const int d7 = dir & 7;
                        if (is_tunnel(req.tool)) {
                            p = 0x45 + 0x34 * (req.tool == TrackTool::tunnel_road ? 1 : 0) + (d7 & 2);
                        } else {
                            std::uint32_t base = kDragPieces;
                            if (req.tool == TrackTool::bridge_rail) {
                                base += 8;
                            } else if (k.cls == 1) {
                                base += 16;
                            } else if (req.tool == TrackTool::monorail) {
                                base += 24;
                            }
                            const std::uint8_t tp = net.tables.u8(base + static_cast<std::uint32_t>(d7));
                            p = tp == kNoSprite ? -1 : tp;
                        }
                    }
                } else if (kt == k.main || kt == k.third) {
                    if (!is_tunnel(req.tool)) {
                        p = combine(net, req.tool, t, c.x, c.y, level, ca, cb);
                    }
                } else if (clear == 0) {
                    const int d7 = dir & 7;
                    const bool axis37 = d7 == 3 || d7 == 7;
                    const bool axis15 = d7 == 1 || d7 == 5;
                    if (k.main == kKindRail) {  // rail tool and rail bridge
                        if (t == 0x8C && axis37) {
                            p = 0x87;
                        } else if (t == 0x8D && axis15) {
                            p = 0x85;
                        }
                    } else if (k.main == kKindRoad) {  // road tool and road bridge
                        if (t == 0x41 && axis37) {
                            p = 0x85;
                        } else if (t == 0x43 && axis15) {
                            p = 0x87;
                        }
                    }
                }
            } else {
                const bool other_tunnel = (k.second == 5 && kt == 7) || (k.second == 7 && kt == 5);
                if ((!is_tunnel(req.tool) && kt == k.main) || kt == k.second || kt == k.third || other_tunnel) {
                    p = uncombine(net, req.tool, t, c.x, c.y, level, ca, cb);
                }
                if (kt == kKindCrossingOpen || kt == kKindCrossingClosed) {
                    const int d7 = dir < 0 ? -1 : dir & 7;
                    const bool axis37 = d7 == 3 || d7 == 7;
                    const bool axis15 = d7 == 1 || d7 == 5;
                    if (k.main == kKindRail) {  // rail tool and rail bridge
                        if ((t == 0x87 || t == 0x8B) && axis37) {
                            p = 0x8C;
                        } else if ((t == 0x85 || t == 0x89) && axis15) {
                            p = 0x8D;
                        }
                    } else if (k.main == kKindRoad) {  // road tool and road bridge
                        if ((t == 0x85 || t == 0x89) && axis37) {
                            p = 0x41;
                        } else if ((t == 0x87 || t == 0x8B) && axis15) {
                            p = 0x43;
                        }
                    }
                }
                if (kt == 5 || kt == 7) {
                    p = kNoSprite;  // tunnel pieces always go
                }
            }
            if (p >= 0) {
                bool change = true;
                if (is_switch(p) || p == 0x8E) {
                    const bool road = p == 0x8E;
                    const RecordInsert r = junction_insert(net, road, c.x, c.y, level);
                    if (r == RecordInsert::full) {
                        out.messages.push_back({.a = 0x17, .b = static_cast<std::uint8_t>(0x33 + k.cls)});
                        change = false;
                    } else if (r == RecordInsert::exists) {
                        change = false;
                    }
                }
                if (change) {
                    if (is_switch(t)) {
                        (void)junction_delete(net, false, c.x, c.y, level);
                    } else if (t == 0x8E) {
                        (void)junction_delete(net, true, c.x, c.y, level);
                    }
                    const int below = level > 0 ? kind_at(net, c.x, c.y, level - 1) : 0;
                    if (below != kKindRailSlope && below != kKindRoadSlope &&
                        write_piece(net, state, req.tool, c.x, c.y, level, static_cast<std::uint8_t>(p),
                                    req.view_level) == 0) {
                        ++out.built;
                        if (any_platform) {
                            net.monorail_station_track_used = true;
                        }
                    }
                }
            }
        }
        if (n < steps) {
            c = neighbour(net.tables, c.x, c.y, dir);
        }
    }
    if (req.remove && req.connect && (req.tool == TrackTool::rail || req.tool == TrackTool::road)) {
        out.cleaned = clean_open_ends(net, state, req.tool, Cell{.x = out.start_x, .y = out.start_y}, dir, steps, level,
                                      req.view_level);
    }
    if (out.built != 0 && !free) {
        out.booked = drag_booking(out.price.shown(), out.built, out.visited);
        book_drag(state, req.tool, out.price.shown(), out.built, out.visited);
    }
    OA4_LOG_DEBUG("transport",
                  "drag tool {} {} from ({}, {}) L{} dir {} steps {}: built {} of {} cells, price {} + {}, "
                  "booked {}",
                  static_cast<int>(req.tool), req.remove ? "remove" : "build", out.start_x, out.start_y, level, dir,
                  steps, out.built, out.visited, out.price.cost, out.price.land, out.booked);
    return out;
}

namespace {

// Per variant (454e:0b5b): rising direction, steps from the cursor to the cell past the top end, piece offset.
constexpr std::array<int, 4> kSlopeDir{1, 3, 5, 7};
constexpr std::array<int, 4> kSlopeAhead{1, 4, 4, 1};
constexpr std::array<int, 4> kSlopePiece{0, 3, 1, 2};

// The two ends a slope joins (3.8.3 build step 1): A past the top end (its piece one level up), B before the low end.
// Cells are screen cells: the map cell at slope level L is (x, y + 2L).
struct SlopeEnds {
    int d = 1;
    Cell a{};
    Cell b{};
    std::uint8_t piece_a = kNoSprite;  // the piece each search read last (route-tested by the original)
    std::uint8_t piece_b = kNoSprite;
    int la_found = -1;  // search results before the route test
    int lb_found = -1;
    int la = -1;  // after it: the original's levels, L = max(la, lb)
    int lb = -1;
};

SlopeEnds slope_ends(const Network& net, const ToolKinds& k, const SlopeRequest& req) {
    SlopeEnds e;
    const auto v = static_cast<std::size_t>(req.variant - 1);
    e.d = kSlopeDir[v];
    e.a = {.x = req.x, .y = req.ys};
    for (int i = 0; i < kSlopeAhead[v]; ++i) {
        e.a = neighbour(net.tables, e.a.x, e.a.y, e.d);
    }
    e.b = e.a;
    for (int i = 0; i < 5; ++i) {
        e.b = neighbour(net.tables, e.b.x, e.b.y, (e.d + 4) & 7);
    }
    e.la_found = track_search(net, k, e.a.x, e.a.y, req.view_level, kSearchAbove, e.piece_a);
    e.lb_found = track_search(net, k, e.b.x, e.b.y, req.view_level, kSearchHere | kSearchBelow, e.piece_b);
    e.lb = e.lb_found >= 0 && route_next(net.tables, k.cls, e.piece_b, (e.d + 4) & 7) != -1 ? e.lb_found : -1;
    e.la = e.la_found >= 0 && route_next(net.tables, k.cls, e.piece_a, e.d) != -1 ? e.la_found : -1;
    return e;
}

// The original's click (454e:0b3c).
SlopeResult slope_click(Network& net, GameState& state, const SlopeRequest& req, bool free, bool apply) {
    SlopeResult out;
    const TrackTool tool = req.road ? TrackTool::road : TrackTool::rail;
    const ToolKinds k = tool_kinds(tool);
    const auto v = static_cast<std::size_t>(req.variant - 1);
    const int d = kSlopeDir[v];
    if (apply) {
        net.tool_variant = static_cast<std::int16_t>(req.variant);  // the variant buttons (454e:21c2)
    }
    const auto step = [&net](Cell c, int dir) { return neighbour(net.tables, c.x, c.y, dir); };
    int level = -1;
    Cell before_first{};  // the cell before the first of the four (the loop steps first)
    int write_dir = d;
    int sub_step = 0x40;
    int piece = 0x70 + 4 * k.cls + kSlopePiece[v];
    if (!req.remove) {
        // The top end (A, past the fourth cell) must connect at L + 1, the low end (B, before the first) at L.
        const SlopeEnds ends = slope_ends(net, k, req);
        const Cell b = ends.b;
        level = std::max(ends.la, ends.lb);
        // #401 (Modern): no track at either end at all - the ramp starts on the chosen level, a free-standing ramp.
        // An end that exists but does not connect keeps the original's refusal.
        const bool chosen = level < 0 && ends.la_found < 0 && ends.lb_found < 0 && req.height >= kFirstBuildHeight &&
                            req.height <= kLastBuildHeight && req.height <= req.view_level &&
                            net.rules.modern_construction;
        if (chosen) {
            level = req.height;
        }
        out.level = level;
        if (level < 0) {
            out.refusal = {.a = 0x14, .b = static_cast<std::uint8_t>(0x48 + k.cls)};
        } else if (level >= 11) {
            out.refusal = {.a = 0x14, .b = 0x64};
        } else {
            before_first = {.x = b.x, .y = b.y + 2 * level};
            Cell c = before_first;
            for (int i = 0; i < 4 && out.refusal.none(); ++i) {
                c = step(c, d);
                if (apply && detail::track_catalogue_nearly_full(net, 4)) {
                    out.refusal = {.a = 0x23, .b = 0xD1};  // 2142:13b4(4, 1)
                } else if (mh_flags(net, c.x, c.y) != 0) {
                    out.refusal = {.a = 0x14, .b = 0x4A};
                } else if (kind_at(net, c.x, c.y, level + 1) != 0) {
                    out.refusal = {.a = 0x14, .b = 0x4B};
                } else if (cell_free(net, c.x, c.y, level, 1, 1, 1, req.view_level) == 0 ||
                           cell_free(net, c.x, c.y, level + 1, 1, 1, 1, req.view_level) == 0) {
                    out.refusal = {.a = 0x14, .b = 0x7C};
                } else if (occupancy(net, c.x, c.y, 3) == 0x81) {
                    out.refusal = {.a = 0x14, .b = 0x60};
                } else if (chosen && (!MapLayers::inside(c.x, c.y) || net.map.ground_level(c.x, c.y) > level)) {
                    out.refusal = {.a = 0x14, .b = 0x7C};  // inside the terrain: no free air for the ramp
                }
            }
            if (chosen && out.refusal.none()) {
                // A ramp cell the piece writer would refuse (supports blocked, low ground) must not leave half a ramp:
                // try on copies first; the preview (apply = false) asks the same, so a ghost never shows a refused ramp.
                Network work = net;
                GameState ws = state;
                int ok = 0;
                Cell t = before_first;
                for (int i = 0; i < 4; ++i) {
                    t = step(t, d);
                    std::uint8_t& wmh = work.map.mh[MapLayers::index(t.x, t.y)];
                    wmh = static_cast<std::uint8_t>((wmh & 0x3FU) | static_cast<unsigned>(i << 6));
                    ok += write_piece(work, ws, tool, t.x, t.y, level,
                                      static_cast<std::uint8_t>(0x70 + 4 * k.cls + kSlopePiece[v]),
                                      req.view_level) == 0
                              ? 1
                              : 0;
                }
                if (ok != 4) {
                    out.refusal = {.a = 0x14, .b = 0x7C};
                }
            }
        }
    } else {
        level = detail::top_track_level(net, req.x, req.ys, req.view_level);
        if (net.rules.modern_construction && level >= 0 &&
            net.tables.track_kind(piece_at(net, req.x, req.ys + 2 * level, level)) != 4 * (k.cls + 1)) {
            // #420 (Modern): other track in the same screen column (a pillar, a higher line) hides a ramp built on a
            // build level; the click takes the highest ramp piece of the tool's kind in the column instead.
            for (int l = std::min(req.view_level, kDrLevels - 1); l >= 0; --l) {
                const int y = req.ys + 2 * l;
                if (MapLayers::inside(req.x, y) &&
                    net.tables.track_kind(piece_at(net, req.x, y, l)) == 4 * (k.cls + 1)) {
                    level = l;
                    break;
                }
            }
        }
        out.level = level;
        const Cell clicked{.x = req.x, .y = req.ys + 2 * level};
        const std::uint8_t t = level >= 0 ? piece_at(net, clicked.x, clicked.y, level) : kNoSprite;
        if (level < 0) {
            out.refusal = {.a = 0x14, .b = 0x39};
        } else if (net.tables.track_kind(t) != 4 * (k.cls + 1)) {
            out.refusal = {.a = 0x14, .b = static_cast<std::uint8_t>(0x4C + k.cls)};
        } else {
            // Vehicles on the four cells from the clicked one in the variant's direction (not the slope's).
            Cell c = clicked;
            for (int i = 0; i < 4 && out.refusal.none(); ++i) {
                if (vehicle_at(net, c.x, c.y, level) >= 0) {
                    out.refusal = {.a = 0x14, .b = 0x63};
                }
                c = step(c, d);
            }
            // The slope's own direction from its piece, then back to the cell before its bottom (MH sub-step 0).
            static constexpr std::array<int, 4> kPieceDir{1, 5, 7, 3};
            write_dir = kPieceDir[t % 4U];
            c = clicked;
            for (int i = 0; i < 4; ++i) {
                const bool bottom = mh_flags(net, c.x, c.y) == 0;
                c = step(c, (write_dir + 4) & 7);
                if (bottom) {
                    break;
                }
            }
            before_first = c;
            sub_step = 0;
            piece = kNoSprite;
        }
    }
    if (!out.refusal.none()) {
        OA4_LOG_DEBUG("transport", "slope refused: ({:#x}, {:#x}) level {}", out.refusal.a, out.refusal.b, level);
        return out;
    }
    out.price = {.cost = filtered_price(net, state, req.road ? 5 : 0, 1, level, req.remove,
                                        slope_price(level, req.remove, net.rules.params)),
                 .land = 0};
    const std::int32_t needed =
        net.rules.fix.slope_price ? out.price.shown() : slope_afford_amount(out.price.shown(), net.rules.params);
    if (!free && !can_afford(state, needed)) {
        out.refused_cash = true;
        return out;
    }
    if (!apply) {
        return out;
    }
    Cell c = before_first;
    int sub = 0;
    for (int i = 0; i < 4; ++i) {
        c = step(c, write_dir);
        if (!MapLayers::inside(c.x, c.y)) {
            OA4_LOG_WARN("transport", "slope cell ({}, {}) outside the map; skipped", c.x, c.y);
            continue;
        }
        std::uint8_t& mh = net.map.mh[MapLayers::index(c.x, c.y)];
        const std::uint8_t old = mh;
        mh = static_cast<std::uint8_t>((old & 0x3FU) | static_cast<unsigned>(sub & 0xFF));
        if (write_piece(net, state, tool, c.x, c.y, level, static_cast<std::uint8_t>(piece), req.view_level) != 0) {
            mh = old;
        } else {
            ++out.written;
        }
        sub = (sub + sub_step) & 0xFF;
    }
    if (!free) {
        out.booked = out.price.shown();  // the full price, whatever was written (afford tested a quarter)
        economy::book_expense(state, track_category(tool), out.booked);
    }
    OA4_LOG_DEBUG("transport", "slope {} variant {} at L{}: {} cells written, price {}, booked {}",
                  req.remove ? "remove" : "build", req.variant, level, out.written, out.price.cost, out.booked);
    return out;
}

// --- auto-connect (remake extra P3, transport.md 3.8.3a) ---------------------------------------------------------

// An end whose piece is of the tool's main kind (combinable) but has no side toward the slope.
struct OpenableEnd {
    bool top = false;  // A (piece at L + 1) instead of B (piece at L)
    int level = -1;    // the slope level L this end gives
};

// Sides through which a vehicle that enters piece p in direction `travel` can leave: route_next and, at a junction,
// the other choice (3.5: rail r + 1 below sprite 0x58 else r - 1; road r + 2 and r - 2). Empty = no connection.
std::vector<int> exit_sides(const Network& net, int cls, std::uint8_t p, int travel) {
    const int r = route_next(net.tables, cls, p, travel);
    if (r == -1) {
        return {};
    }
    std::vector<int> out{r & 7};
    if (r / 16 == 2) {
        if (cls == 1) {
            out.push_back((r + 2) & 7);
            out.push_back((r - 2) & 7);
        } else {
            out.push_back((p < 0x58 ? r + 1 : r - 1) & 7);
        }
    }
    return out;
}

// Opens one end on (net, state) as a player would: a one-step drag of the tool from the end cell toward the slope
// (combining the end piece with that side), then a remove click on the cell it laid. False when anything differs from
// "the end now routes toward the slope, the laid cell is empty again, the slope reaches the end's line"; the caller
// then drops its copies. `booked` adds what the two drags booked.
bool open_end(Network& net, GameState& state, TrackTool tool, const SlopeEnds& e, const OpenableEnd& end, bool free,
              std::int32_t& booked, bool& cash) {
    const ToolKinds k = tool_kinds(tool);
    const int lp = end.top ? end.level + 1 : end.level;  // level of the end piece
    const Cell sc = end.top ? e.a : e.b;
    const int side = end.top ? (e.d + 4) & 7 : e.d;      // the end's side toward the slope
    const int travel = (side + 4) & 7;                   // a vehicle coming off the slope
    const int ys = sc.y + 2 * end.level - 2 * lp;        // screen row whose level lp is the end's map cell
    const Cell m{.x = sc.x, .y = sc.y + 2 * end.level};  // the end's map cell
    if (!MapLayers::inside(m.x, m.y)) {
        return false;
    }
    const std::uint8_t before = piece_at(net, m.x, m.y, lp);
    const DirList linked = connected(net, tool, before, m.x, m.y, lp);
    const Cell next = neighbour(net.tables, m.x, m.y, side);
    // The window shows level lp while the player drags (the start search then finds the end piece itself).
    const DragRequest drag{
        .tool = tool, .remove = false, .x = m.x, .ys = ys, .view_level = lp, .dir = side, .steps = 1};
    const DragResult laid = track_drag(net, state, drag, free, true);
    if (!laid.ok() || laid.built == 0 || laid.level != lp ||
        net.tables.track_kind(piece_at(net, next.x, next.y, lp)) != k.main) {
        cash = cash || laid.refused_cash;
        return false;
    }
    const DragRequest click{.tool = tool, .remove = true, .x = next.x, .ys = next.y - 2 * lp, .view_level = lp};
    const DragResult cleared = track_drag(net, state, click, free, true);
    if (!cleared.ok() || cleared.level != lp || piece_at(net, next.x, next.y, lp) != kNoSprite) {
        cash = cash || cleared.refused_cash;
        return false;
    }
    booked += laid.booked + cleared.booked;
    // The new piece must take a vehicle from the slope on to a side the old piece was linked by (a lone piece has
    // none: it is simply turned).
    const std::vector<int> exits = exit_sides(net, k.cls, piece_at(net, m.x, m.y, lp), travel);
    if (exits.empty()) {
        return false;
    }
    const bool lone = std::all_of(linked.begin(), linked.end(), [](int s) { return s < 0; });
    return lone || std::any_of(exits.begin(), exits.end(),
                               [&linked](int s) { return std::find(linked.begin(), linked.end(), s) != linked.end(); });
}

}  // namespace

SlopeResult slope_tool(Network& net, GameState& state, const SlopeRequest& req, bool free, bool apply) {
    OA4_LOG_SCOPE("slope_tool", "road={} variant={} remove={} cursor=({}, {}) view={} connect={} free={} apply={}",
                  req.road, req.variant, req.remove, req.x, req.ys, req.view_level, req.connect, free, apply);
    if (req.variant < 1 || req.variant > 4) {
        OA4_LOG_ERROR("transport", "slope_tool: variant {} outside 1..4", req.variant);
        SlopeResult out;
        out.refusal = {.a = 0x14, .b = 0x39};
        return out;
    }
    if (!req.connect || req.remove) {
        return slope_click(net, state, req, free, apply);
    }
    const TrackTool tool = req.road ? TrackTool::road : TrackTool::rail;
    const ToolKinds k = tool_kinds(tool);
    const SlopeEnds e = slope_ends(net, k, req);
    // Openable ends: the search found a piece of the main kind (a plain rail / road piece, not a slope top, station,
    // tunnel mouth, bridge or crossing) but the route test dropped it.
    std::vector<OpenableEnd> ends;
    if (e.lb_found >= 0 && e.lb < 0 && net.tables.track_kind(e.piece_b) == k.main) {
        ends.push_back({.top = false, .level = e.lb_found});
    }
    if (e.la_found >= 0 && e.la < 0 && net.tables.track_kind(e.piece_a) == k.main) {
        ends.push_back({.top = true, .level = e.la_found});
    }
    const int vanilla = std::max(e.la, e.lb);
    bool cash = false;
    Message refused{};
    // Tries a set of ends on copies; the result when the slope is built at `level`.
    const auto attempt = [&](const std::vector<OpenableEnd>& set, int level) -> std::optional<SlopeResult> {
        Network work = net;
        GameState ws = state;
        std::int32_t booked = 0;
        int mask = 0;
        for (const OpenableEnd& end : set) {
            if (!open_end(work, ws, tool, e, end, free, booked, cash)) {
                OA4_LOG_DEBUG("transport", "auto-connect: the {} end at L{} cannot be opened", end.top ? "top" : "low",
                              end.level);
                return std::nullopt;
            }
            mask |= end.top ? 2 : 1;
        }
        SlopeRequest plain = req;
        plain.connect = false;
        SlopeResult r = slope_click(work, ws, plain, free, true);
        cash = cash || r.refused_cash;
        if (!r.ok() || r.level != level) {
            OA4_LOG_DEBUG("transport", "auto-connect: slope refused after opening ({:#x}, {:#x}) L{}", r.refusal.a,
                          r.refusal.b, r.level);
            if (!r.refusal.none() && r.level == level) {
                refused = r.refusal;  // e.g. a cell of the slope is not free: more telling than "no connection"
            }
            return std::nullopt;
        }
        r.connected = mask;
        r.connect_cost = booked;
        r.booked += booked;
        if (apply) {
            net = std::move(work);
            state = std::move(ws);
        }
        return r;
    };
    std::vector<std::vector<OpenableEnd>> tries;
    int level = vanilla;
    if (vanilla >= 0) {
        // The click works in the original: same level; only the other end, if it lies at that level, is opened too.
        for (const OpenableEnd& end : ends) {
            if (end.level == vanilla) {
                tries.push_back({end});
            }
        }
    } else {
        // Refused (0x48 + class): an end that can be opened counts as connecting; the higher one wins as in the
        // original, both when they lie at the same level.
        std::vector<OpenableEnd> openable;
        for (const OpenableEnd& end : ends) {
            Network work = net;
            GameState ws = state;
            std::int32_t ignored = 0;
            if (open_end(work, ws, tool, e, end, free, ignored, cash)) {
                openable.push_back(end);
                level = std::max(level, end.level);
            }
        }
        std::vector<OpenableEnd> at_level;
        for (const OpenableEnd& end : openable) {
            if (end.level == level) {
                at_level.push_back(end);
            }
        }
        if (!at_level.empty()) {
            tries.push_back(at_level);
        }
        if (at_level.size() > 1) {
            for (const OpenableEnd& end : at_level) {
                tries.push_back({end});
            }
        }
    }
    for (const auto& set : tries) {
        if (std::optional<SlopeResult> r = attempt(set, level)) {
            OA4_LOG_INFO("transport", "auto-connect: slope at L{} with ends {:#x} opened, connect cost {}", r->level,
                         r->connected, r->connect_cost);
            return *r;
        }
    }
    if (vanilla < 0 && (!refused.none() || cash)) {
        // Nothing changed; the refusal of the slope at the level the opened end gave, else the money.
        SlopeResult out;
        out.level = level;
        out.refusal = refused;
        out.refused_cash = refused.none();
        return out;
    }
    return slope_click(net, state, req, free, apply);
}

}  // namespace oa4::sim::transport
