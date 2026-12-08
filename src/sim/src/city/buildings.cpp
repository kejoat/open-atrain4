// The building tools and the land tool (docs/spec/transport.md 3.8.5).
#include "oa4/sim/city/buildings.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <limits>
#include <optional>
#include <tuple>
#include <utility>

#include "detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/piece_layer.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/city/planes.hpp"
#include "oa4/sim/city/ships.hpp"
#include "oa4/sim/city/trading.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/super_project.hpp"

namespace oa4::sim::city {
namespace {

using transport::Cell;
using transport::kNoSprite;
using transport::MapLayers;
using transport::Message;

// DGROUP tables of the building tools (3.8.5, city tables).
constexpr std::uint32_t kDsStoreys = 0x0EB2;     // word per id 0x96..0xA6 (tool 16 constants, tool 18 start values)
constexpr std::uint32_t kDsSmallWater = 0x359C;  // class 4: the 2 x 2 pieces of 0xAD
constexpr std::uint32_t kDsLargeWater = 0x3C5A;  // class 5: four 4 x 4 templates
constexpr std::uint32_t kDsPortWater = 0x3CDA;   // class 6: four 3 x 3 templates
constexpr std::uint32_t kDsMaterials = 0x3D22;   // materials word per price index
constexpr std::uint32_t kDsShore = 0x3E2C;       // 14 sprites that are not land for the shore side
constexpr std::uint32_t kDsSkiDirs = 0x3E48;     // 2 x 4 walk directions of the ski slope
constexpr std::uint32_t kDsSkiSprites = 0x3E58;  // 2 x 4 sprites of the ski slope
constexpr std::uint32_t kDsTowerDirs = 0x3E68;   // directions to the extra tower cells
constexpr int kShoreSprites = 14;
constexpr std::uint8_t kWater = 0x34;
constexpr std::uint8_t kOwnLand = 0x01;
constexpr std::uint8_t kSoil = 0x36;
constexpr std::uint8_t kHouses = 0xBC;  // town growth's bigger building and small houses (city-and-market.md 1.3)
constexpr std::uint8_t kSmallHouses = 0xBD;
constexpr std::uint8_t kField = 0xB3;  // town growth's field / fallow land (city-and-market.md 1.3)
// Flags of the building tools' single-cell test (transport.md 3.8.5b): no track piece (1), storeys rule (0x100).
constexpr unsigned kHoverCellTest = 0x101;

// A price of the Super Project buy-out (issue #79): 0..INT32_MAX, never wrapped and never a credit.
[[nodiscard]] std::int32_t capped_price(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(v, 0, std::numeric_limits<std::int32_t>::max()));
}
constexpr int kMaterialRadius = 32;
constexpr unsigned kMaxSubsidiaries = 512;
constexpr int kMaxPorts = 5;

// Status codes of 3.8.5b/d.
constexpr int kNoWater = -1;
constexpr int kFreeFailed = -3;
constexpr int kNotBuildable = -4;
constexpr int kNoLevel = -6;
constexpr int kWrongBuilding = -7;
constexpr int kNotFound = kRemoveNotOwned;
constexpr int kNoSlope = -10;
constexpr int kTableFull = -11;
constexpr int kSkiWrong = -12;
constexpr int kSkiBlocked = -13;
constexpr int kAirportExists = -14;
constexpr int kPortsFull = -15;
constexpr int kNoAirport = -16;
constexpr int kNoPort = -17;
constexpr int kTooHigh = -20;
constexpr int kOccupied = -80;

constexpr Message kMsgMaterials{.a = 0x14, .b = 0x25};
constexpr Message kMsgCatalogue{.a = 0x23, .b = 0xD1};
constexpr Message kMsgNoGround{.a = 0x23, .b = 0x39};

std::int16_t i16(const CityTables& t, std::uint32_t ds) {
    return static_cast<std::int16_t>(t.u16(ds));
}

// Neighbour step (1e54:0466); direction -1 stays on the cell (the "extra" tower cell of ordinary towers).
Cell step(const City& city, Cell c, int d) {
    if (d < 0) {
        return c;
    }
    return transport::neighbour(city.net->tables, c.x, c.y, d);
}

std::uint8_t sprite(const City& city, Cell c, int level) {
    return sprite_at(city.net->map, c.x, c.y, level);
}

std::uint8_t track(const City& city, Cell c, int level) {
    return track_at(city.net->map, c.x, c.y, level);
}

// Occupancy (1f6e:070e) through the aliased readers: the land class of the sprite, else 0xFE below the ground level
// (corners clamped, 31c9:0008), else 0. Unlike transport::occupancy it also answers for cells just off the map.
int occupancy_at(const City& city, Cell c, int level) {
    const int cls = city.net->tables.land_class(sprite_at(city.net->map, c.x, c.y, level));
    if (cls != 0) {
        return cls;
    }
    return level < detail::ground_level(city.net->map, c.x, c.y) ? 0xFE : 0;
}

// 2142:077e: cell_free refused below level 3.
int area_free(const City& city, Cell c, int level, int w, int h, unsigned flags, int view) {
    if (level < 3) {
        return 0;
    }
    return transport::cell_free(*city.net, c.x, c.y, level, w, h, flags, view);
}

// Footprint of id (152e:2aa6): rows (low nibble), cells per row (high nibble), first piece index.
struct Footprint {
    int rows = 0;
    int cells = 0;
    int first = 0;
};

std::pair<int, int> footprint_byte(const City& city, int k) {
    const std::uint8_t b = city.tables.u8(static_cast<std::uint32_t>(static_cast<int>(kDsFootprints) + k));
    const auto side = [](int v) { return v == 15 ? 16 : v; };
    return {side(b & 0x0F), side(b >> 4)};
}

Footprint footprint(const City& city, int id) {
    const int k = id - 0xA8;
    Footprint f;
    for (int i = 0; i < k; ++i) {
        const auto [r, c] = footprint_byte(city, i);
        f.first += r * c;
    }
    std::tie(f.rows, f.cells) = footprint_byte(city, k);
    return f;
}

std::uint8_t piece(const City& city, int index) {
    return static_cast<std::uint8_t>(city.tables.u16(kDsPieces + 2 * static_cast<std::uint32_t>(index)));
}

// The cells of a rows x cells area from (x, y): rows step in direction 5, cells in direction 3 (row-major order).
template <class F>
void walk_area(const City& city, Cell start, int rows, int cells, F&& f) {
    Cell row = start;
    int i = 0;
    for (int r = 0; r < rows; ++r) {
        if (r != 0) {
            row = step(city, row, 5);
        }
        Cell c = row;
        for (int k = 0; k < cells; ++k) {
            if (k != 0) {
                c = step(city, c, 3);
            }
            f(c, i++);
        }
    }
}

// Cell c moved `a` steps along direction 3 (negative: 7) and `b` steps along direction 5 (negative: 1), the two axes
// of walk_area.
Cell offset(const City& city, Cell c, int a, int b) {
    for (int i = 0; i < std::abs(a); ++i) {
        c = step(city, c, a > 0 ? 3 : 7);
    }
    for (int i = 0; i < std::abs(b); ++i) {
        c = step(city, c, b > 0 ? 5 : 1);
    }
    return c;
}

// The ground pick (1f6e:075a): the highest level l <= min(view, 11) whose map cell (x, ys + 2l), rows <= 127, has a
// track piece, a DB sprite or lies inside the terrain.
int ground_pick(const City& city, int x, int ys, int view) {
    const MapLayers& map = city.net->map;
    for (int l = std::min(view, 11); l >= 0; --l) {
        const int y = ys + 2 * l;
        if (y > 127) {
            continue;
        }
        if (track_at(map, x, y, l) != kNoSprite || sprite_at(map, x, y, l) != kNoSprite ||
            detail::ground_level(map, x, y) > l) {
            return l;
        }
    }
    return -1;
}

// 1f6e:07e8: the ground pick kept for the occupancies of the drag start (transport.md 3.8.2).
int ground_pick_land(const City& city, int x, int ys, int view) {
    const int l = ground_pick(city, x, ys, view);
    if (l < 0) {
        return -1;
    }
    const int occ = occupancy_at(city, {.x = x, .y = ys + 2 * l}, l);
    const bool kept = occ == 0x80 || occ == 0x82 || occ == 0x83 || occ == 0x84 || occ == 0x85 || occ == 0xFE;
    return kept ? l : -1;
}

// 1f6e:0852: the ground pick kept only on water.
int ground_pick_water(const City& city, int x, int ys, int view) {
    const int l = ground_pick(city, x, ys, view);
    if (l < 0) {
        return -1;
    }
    return occupancy_at(city, {.x = x, .y = ys + 2 * l}, l) == 0x81 ? l : -1;
}

// 1f6e:05ec: the top occupied level; "inside the terrain" compares with the ground of the screen cell (quirk).
int top_level(const City& city, int x, int ys, int view) {
    const MapLayers& map = city.net->map;
    const int screen_ground = detail::ground_level(map, x, ys);
    for (int l = std::min(view, 15); l >= 0; --l) {
        const int y = ys + 2 * l;
        if (y >= 128) {
            continue;
        }
        if (track_at(map, x, y, l) != kNoSprite || sprite_at(map, x, y, l) != kNoSprite || screen_ground > l) {
            return l;
        }
    }
    return -1;
}

// 2004: n cells from c in direction d hold none of the shore sprites.
bool land_line(const City& city, Cell c, int level, int d, int n) {
    std::array<std::uint8_t, 16> seen{};
    for (int i = 0; i < n; ++i) {
        seen[static_cast<std::size_t>(i)] = sprite(city, c, level);
        c = step(city, c, d);
    }
    for (int i = 0; i < n; ++i) {
        for (int k = 0; k < kShoreSprites; ++k) {
            if (seen[static_cast<std::size_t>(i)] == i16(city.tables, kDsShore + 2 * static_cast<std::uint32_t>(k))) {
                return false;
            }
        }
    }
    return true;
}

// 1ca2: the water test and the shore side; -1 = refused.
int water_side(const City& city, Cell c, int level, int w, int h) {
    bool dry = false;
    Cell row = c;
    for (int r = 0; r < w && !dry; ++r) {
        Cell p = row;
        for (int k = 0; k < h; ++k) {
            if (sprite(city, p, level) != kWater) {
                dry = true;
                break;
            }
            p = step(city, p, 3);
        }
        row = step(city, row, 5);
    }
    if (dry) {
        return -1;
    }
    const auto walk = [&](Cell p, int d, int n) {
        for (int i = 0; i < n; ++i) {
            p = step(city, p, d);
        }
        return p;
    };
    if (land_line(city, step(city, c, 1), level, 3, w)) {
        return 0;
    }
    if (land_line(city, step(city, c, 7), level, 5, h)) {
        return 1;
    }
    if (land_line(city, walk(c, 3, h), level, 5, h)) {
        return 2;
    }
    if (land_line(city, walk(c, 5, w), level, 3, w)) {
        return 3;
    }
    return -1;
}

// Template base and size of a water project class.
struct WaterTemplates {
    std::uint32_t base = 0;
    int n = 0;
    int count = 0;
};

WaterTemplates water_templates(BuildingClass cls) {
    switch (cls) {
        case BuildingClass::water_small:
            return {.base = kDsSmallWater, .n = 2, .count = 1};
        case BuildingClass::water_large:
            return {.base = kDsLargeWater, .n = 4, .count = 4};
        default:
            return {.base = kDsPortWater, .n = 3, .count = 4};
    }
}

std::uint16_t template_word(const City& city, const WaterTemplates& t, int which, int i) {
    return city.tables.u16(t.base + 2 * static_cast<std::uint32_t>(which * t.n * t.n + i));
}

// 214e: 1 + the first template that matches the sprites at the level (0xFF matches anything); 0 = none.
int water_match(const City& city, BuildingClass cls, Cell c, int level) {
    const WaterTemplates t = water_templates(cls);
    for (int which = 0; which < t.count; ++which) {
        bool match = true;
        walk_area(city, c, t.n, t.n, [&](Cell p, int i) {
            const std::uint16_t want = template_word(city, t, which, i);
            if (want != 0xFF && want != sprite(city, p, level)) {
                match = false;
            }
        });
        if (match) {
            return which + 1;
        }
    }
    return 0;
}

// 20ae: every footprint cell holds the id (class 0) or its piece (class 7; 0xFF matches anything).
bool footprint_match(const City& city, int id, bool pieces, Cell c, int level) {
    const Footprint f = footprint(city, id);
    bool match = true;
    walk_area(city, c, f.rows, f.cells, [&](Cell p, int i) {
        const int want = pieces ? piece(city, f.first + i) : id;
        if (want != 0xFF && want != sprite(city, p, level)) {
            match = false;
        }
    });
    return match;
}

// 255c: three rows of three cells level across (corner 0), falling one level per step in direction d.
bool ski_slope(const City& city, Cell c, int d) {
    const MapLayers& map = city.net->map;
    const int e = d == 3 ? 5 : 3;
    Cell row = c;
    for (int r = 0; r <= 2; ++r) {
        std::array<int, 3> top{};
        Cell p = row;
        for (int k = 0; k <= 2; ++k) {
            top[static_cast<std::size_t>(k)] = detail::corners(map, p.x, p.y)[0];
            p = step(city, p, e);
        }
        if (top[1] != top[0] || top[2] != top[0]) {
            return false;
        }
        row = step(city, row, d);
    }
    Cell p = c;
    for (int r = 0; r < 2; ++r) {
        const auto k = detail::corners(map, p.x, p.y);
        if (k[static_cast<std::size_t>(d / 2)] + 4 != k[0]) {
            return false;
        }
        p = step(city, p, d);
    }
    return true;
}

// 2742: the corner test and the four slope cells; returns 0, -12 (remove) or -13 (build); `write` puts the sprites.
int ski_cells(City& city, Cell c, int level, int id, bool remove, bool write) {
    const MapLayers& map = city.net->map;
    const int d = id == 0 ? 5 : 3;
    const Cell far = step(city, step(city, c, d), d);
    const auto k = detail::corners(map, far.x, far.y);
    bool ok = k[0] <= 4 * level && k[id == 0 ? 1 : 2] <= 4 * level;
    const auto dir = [&](int i) {
        return static_cast<int>(i16(city.tables, kDsSkiDirs + 2 * static_cast<std::uint32_t>(4 * id + i)));
    };
    const auto want = [&](int i) {
        return static_cast<std::uint8_t>(city.tables.u16(kDsSkiSprites + 2 * static_cast<std::uint32_t>(4 * id + i)));
    };
    Cell p = c;
    for (int i = 0; i < 4; ++i) {
        const std::uint8_t s = sprite(city, p, (3 - i) / 2 + level);
        if (remove) {
            ok = ok && s == want(i);
        } else if (s != 0 && s != kNoSprite && s != kWater) {
            ok = false;
        }
        p = step(city, p, dir(i));
    }
    if (!ok) {
        return remove ? kSkiWrong : kSkiBlocked;
    }
    if (write) {
        p = c;
        for (int i = 0; i < 4; ++i) {
            set_sprite(city.net->map, p.x, p.y, (3 - i) / 2 + level, remove ? kNoSprite : want(i));
            p = step(city, p, dir(i));
        }
    }
    return 0;
}

// The extra cells of a tower (3212): ids 0xA2..0xA6 one or two cells by DS:0x3E68, every other id the cell itself.
std::vector<Cell> tower_cells(const City& city, int id, Cell c) {
    int j = 7;
    int n = 1;
    if (id >= 0xA2 && id <= 0xA6) {
        j = id - 0xA2;
        n = j > 2 ? 2 : 1;
        if (j == 4) {
            j = 5;
        }
    }
    std::vector<Cell> out;
    for (int i = 0; i < n; ++i) {
        c = step(city, c, i16(city.tables, kDsTowerDirs + 2 * static_cast<std::uint32_t>(j + i)));
        out.push_back(c);
    }
    return out;
}

int tower_limit(const City& city, int id) {
    return city.tables.u8(kDsTowers + 9 * static_cast<std::uint32_t>(id - 0x96));
}

void set_ma(City& city, Cell c, std::uint8_t v) {
    if (!MapLayers::inside(c.x, c.y)) {
        OA4_LOG_WARN("city", "building tool: MA write at ({}, {}) outside the map skipped", c.x, c.y);
        return;
    }
    city.net->map.ma[MapLayers::index(c.x, c.y)] = v;
}

// The cell writer (2282:19f4) as the building tools use it: the setter only where the sprite differs; tool 15
// variants 4 and 5 also set MR bits 14-15.
void write_cell(City& city, const BuildingRequest& req, Cell c, int level, std::uint8_t value) {
    if (sprite(city, c, level) != value) {
        set_sprite(city.net->map, c.x, c.y, level, value);
    }
    if (req.tool == 15 && (req.variant == 4 || req.variant == 5) && MapLayers::inside(c.x, c.y)) {
        const int bits = req.remove ? 0 : 3 * (req.variant - 4);
        auto& w = city.net->map.mr[MapLayers::index(c.x, c.y)];
        w = static_cast<std::uint16_t>((w & 0x3FFFU) | (static_cast<unsigned>(bits) << 14U));
    }
}

// 236c: the footprint cells get the id (pieces = false), the pieces, or sprite 1 (removing); then the news.
void write_footprint(City& city, const BuildingRequest& req, int id, bool pieces, Cell c, int level,
                     BuildingResult& out) {
    const Footprint f = footprint(city, id);
    walk_area(city, c, f.rows, f.cells, [&](Cell p, int i) {
        const std::uint8_t v =
            req.remove ? kOwnLand : (pieces ? piece(city, f.first + i) : static_cast<std::uint8_t>(id));
        write_cell(city, req, p, level, v);
    });
    if (req.remove) {
        return;
    }
    const auto& count = city.state.subs.count;
    if (id == 0xBF) {
        out.news.push_back(0x3D);
    }
    if (id == 0xB2 && count[14] == 1) {
        out.news.push_back(0x66);
    }
    if (id >= 0xB4 && id <= 0xB7) {
        out.news.push_back(0x62);
    }
    if (id == 0xAC && count[2] == 1) {
        out.news.push_back(0x27);
    }
    if (id == 0xAD && count[3] == 1) {
        out.news.push_back(0x83);
    }
    if ((id == 0xAA || id == 0xAB) && count[1] == 1) {
        out.news.push_back(0x53);
    }
}

// 1ea6: the template `side` of a large water project or port (cells with 0xFF skipped), then the news.
void write_water(City& city, const BuildingRequest& req, BuildingClass cls, int side, Cell c, int level,
                 BuildingResult& out) {
    const WaterTemplates t = water_templates(cls);
    walk_area(city, c, t.n, t.n, [&](Cell p, int i) {
        const std::uint16_t v = template_word(city, t, side, i);
        if (v != 0xFF) {
            write_cell(city, req, p, level, static_cast<std::uint8_t>(v));
        }
    });
    if (cls == BuildingClass::water_large && city.state.subs.count[11] == 1) {
        out.news.push_back(0x45);
    }
    if (cls == BuildingClass::port && city.state.stats.ports == 1) {
        out.news.push_back(0x84);
    }
}

// 2296: every template cell that is not 0xFF becomes water again.
void restore_water(City& city, BuildingClass cls, int which, Cell c, int level) {
    const WaterTemplates t = water_templates(cls);
    walk_area(city, c, t.n, t.n, [&](Cell p, int i) {
        if (template_word(city, t, which, i) != 0xFF) {
            set_sprite(city.net->map, p.x, p.y, level, kWater);
        }
    });
}

// 138a: new subsidiary of the id's category (counter 2, last year 100); -1 when the table is full.
int add_subsidiary(City& city, int id, Cell c) {
    const int cat = building_category(id);
    if (cat < 0) {
        return 0;
    }
    const int i = city.state.subs.alloc(static_cast<unsigned>(cat), static_cast<std::uint8_t>(c.x & 0xFF),
                                        static_cast<std::uint8_t>(c.y & 0xFF));
    if (i < 0) {
        return -1;
    }
    city.state.subs.counter[static_cast<std::size_t>(i)] = 2;
    city.state.subs.last[static_cast<std::size_t>(i)] = 100;
    return i;
}

// 13ea: removes the subsidiary of the id's category at exactly (x, y); 0, -9 none, -3 the free failed.
int remove_subsidiary(City& city, int id, Cell c) {
    const int cat = building_category(id);
    if (cat < 0) {
        return kNotFound;
    }
    Subsidiaries& s = city.state.subs;
    const unsigned first = s.first(static_cast<unsigned>(cat));
    for (unsigned k = 0; k < s.count[static_cast<std::size_t>(cat)]; ++k) {
        const unsigned i = first + k;
        if (s.x[i] == static_cast<std::uint8_t>(c.x & 0xFF) && s.y[i] == static_cast<std::uint8_t>(c.y & 0xFF)) {
            return s.remove(static_cast<unsigned>(cat), k, city.net->map) ? 0 : kFreeFailed;
        }
    }
    return kNotFound;
}

// Price index of the tool's variant (2142:0d58): tool 18 5 G + V, tools 10..19 V, others 0.
int price_variant(const BuildingRequest& req) {
    if (req.tool == 18) {
        return 5 * req.group + req.variant;
    }
    return req.tool >= 10 && req.tool < 20 ? req.variant : 0;
}

int tower_index(const BuildingRequest& req) {
    return 5 * req.group + req.variant;
}

// Storeys word of tool 18 (DS:0x0FE2 + 2 (5 G + V)): the request's value, 0 = the table's.
int tower_storeys(const City& city, const BuildingRequest& req) {
    if (req.storeys > 0) {
        return req.storeys;
    }
    return i16(city.tables, kDsStoreys + 2 * static_cast<std::uint32_t>(0x98 + tower_index(req)));
}

// tool 18 scaling of the price and the materials: v x 4 S / (4 F), signed 32-bit.
std::int32_t tower_scale(const City& city, const BuildingRequest& req, std::int32_t v) {
    const std::int32_t f = 4 * tower_limit(city, 0x98 + tower_index(req));
    if (f == 0) {
        OA4_LOG_ERROR("city", "building tool: tower {} has height limit 0", tower_index(req));
        return 0;
    }
    return static_cast<std::int32_t>(static_cast<std::int64_t>(4 * tower_storeys(city, req)) * v / f);
}

std::int32_t price_word(const City& city, int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= kBuildingPriceWords) {
        OA4_LOG_ERROR("city", "building tool: price word {} outside 0..{}", index, kBuildingPriceWords - 1);
        return 0;
    }
    const bool live = std::ranges::any_of(city.state.building_prices, [](std::int16_t w) { return w != 0; });
    return live ? city.state.building_prices[static_cast<std::size_t>(index)]
                : i16(city.tables, kDsBuildingPrices + 2 * static_cast<std::uint32_t>(index));
}

}  // namespace

std::int32_t tool_selection_price(const City& city, int tool) {
    const transport::Tables& t = city.net->tables;
    const int count = t.i16(transport::kDsToolPriceCounts + 2U * static_cast<std::uint32_t>(tool));
    if (count == 0) {
        return 1;
    }
    std::int32_t sum = 0;
    const int first = t.tool_price_index(tool, 0);
    for (int k = 0; k < count; ++k) {
        sum += price_word(city, first + k);
    }
    // idiv, then imul by 1000 (32-bit wrap as in the original); a negative count leaves the sum at 0.
    return count < 0 ? 0 : static_cast<std::int32_t>(static_cast<std::uint32_t>(sum / count) * 1000U);
}

bool low_cash_warning_due(const City& city, const GameState& state, int tool) {
    // 2142:000a calls 2142:0a9c for every tool but the schedules (4, 9); the table has 30 tools, the remake's own
    // demolish tool (0x11B) has none.
    if (tool < 0 || tool > 0x1A || tool == 4 || tool == 9 ||
        !currency_rules(city.net->rules.params.currency).low_cash_warning) {
        return false;
    }
    const std::int64_t after = state.cash - tool_selection_price(city, tool);
    const bool due = after < city.net->rules.params.low_cash_warning;
    OA4_LOG_DEBUG("city", "low-cash check, tool {}: cash {} - price {} = {} (limit {}): {}", tool, state.cash,
                  tool_selection_price(city, tool), after, city.net->rules.params.low_cash_warning,
                  due ? "warn" : "ok");
    return due;
}

namespace {

// 2142:135e: used cell types + w x h > 511 (never with the unlimited catalogue).
bool catalogue_nearly_full(const City& city, int w, int h) {
    return city.net->map.catalogue_nearly_full(w, h);
}

bool in_variants(const City& city, int tool, int variant) {
    if (tool == kAirportTool || tool == kPortTool) {
        return variant == 0;
    }
    const int n = city.net->tables.i16(transport::kDsToolPriceCounts + 2 * static_cast<std::uint32_t>(tool));
    return variant >= 0 && variant < n;
}

// Validation 3.8.5b (status code) for the map cell c at level l.
int validate(City& city, const BuildingRequest& req, BuildingResult& out, int w, int h) {
    const Cell c{.x = out.x, .y = out.y};
    const int l = out.level;
    const int id = out.id;
    const BuildingClass cls = out.cls;
    const int view = req.view_level;
    const bool water =
        cls == BuildingClass::water_small || cls == BuildingClass::water_large || cls == BuildingClass::port;
    if (!req.remove) {
        if (water) {
            if (l < 0) {
                return kNoWater;
            }
            out.side = water_side(city, c, l, w, h);
            return out.side < 0 ? kNoWater : 0;
        }
        if (l < 0) {
            return kNoLevel;
        }
        if (cls != BuildingClass::ski) {
            const int r = area_free(city, c, l, w, h, 0x101, view);
            if (r == 0) {
                return kNotBuildable;
            }
            if (r < 0) {
                return kOccupied;
            }
        }
        if (cls == BuildingClass::ski) {
            if (!ski_slope(city, c, 5 - 2 * id)) {
                return kNoSlope;
            }
            return ski_cells(city, c, l, id, false, false);
        }
        if (cls == BuildingClass::tower) {
            const int n = tower_limit(city, id) - 1;
            for (const Cell t : tower_cells(city, id, c)) {
                if (area_free(city, t, l, 1, 1, 0x101, view) == 0) {
                    return kNotBuildable;
                }
                for (int v = l + 1; v < l + n; ++v) {
                    if (area_free(city, t, v, 1, 1, 1, view) == 0) {
                        return kTooHigh;
                    }
                }
            }
        }
        return 0;
    }
    if (l < 0 && cls != BuildingClass::ski) {
        return kWrongBuilding;  // remake: the original reads level -1 of the column (open question)
    }
    switch (cls) {
        case BuildingClass::water_small:
        case BuildingClass::water_large:
        case BuildingClass::port:
            out.side = water_match(city, cls, c, l) - 1;
            return out.side < 0 ? kWrongBuilding : 0;
        case BuildingClass::footprint:
        case BuildingClass::pieces:
            return footprint_match(city, id, cls == BuildingClass::pieces, c, l) ? 0 : kWrongBuilding;
        case BuildingClass::single:
            return occupancy_at(city, c, l) == 0x80 + req.tool ? 0 : kWrongBuilding;
        case BuildingClass::tower:
            for (const Cell t : tower_cells(city, id, c)) {
                if (sprite(city, t, l) != id) {
                    return kWrongBuilding;
                }
            }
            return occupancy_at(city, c, l) == 0xFD ? 0 : kWrongBuilding;
        case BuildingClass::ski:
            if (!ski_slope(city, c, 5 - 2 * id)) {
                return kNoSlope;
            }
            return ski_cells(city, c, l, id, true, false);
        default:
            return kWrongBuilding;
    }
}

// Remake extra free building placement (#195): the piece entries of a class-0 building just written at anchor c on
// `level`. On the original's grid the entry is 0 (the cells keep none); off it every cell gets the anchor's shift, so
// the map view, the turnover and footprint_cells take each cell's piece from the building, not from the grid. Without
// the switch nothing is written (the original's behaviour: the pieces follow the position).
void record_pieces(City& city, int id, Cell c, int level) {
    if (!free_placement(city)) {
        return;
    }
    const auto [w, h] = footprint_byte(city, id - 0xA8);
    const auto e = core::pieces::anchor_entry(c.x, c.y - 2 * level, level, w, h);
    walk_area(city, c, w, h, [&](Cell p, int /*i*/) {
        if (MapLayers::inside(p.x, p.y)) {
            (void)city.net->map.set_piece_entry(p.x, p.y, e);
        }
    });
    if (e != 0) {
        OA4_LOG_DEBUG("city", "free placement: building {:#04x} at ({}, {}) L{} off the grid, piece entry {:#06x}", id,
                      c.x, c.y, level, e);
    }
}

// The map changes of a build click (3.8.5d step 4), after the subsidiary of the classes that have one.
void build_map(City& city, const BuildingRequest& req, BuildingResult& out) {
    const Cell c{.x = out.x, .y = out.y};
    const int l = out.level;
    switch (out.cls) {
        case BuildingClass::footprint:
            write_footprint(city, req, out.id, false, c, l, out);
            record_pieces(city, out.id, c, l);
            break;
        case BuildingClass::pieces:
        case BuildingClass::water_small:
            write_footprint(city, req, out.id, true, c, l, out);
            break;
        case BuildingClass::water_large:
        case BuildingClass::port:
            write_water(city, req, out.cls, out.side, c, l, out);
            break;
        case BuildingClass::single:
            set_sprite(city.net->map, c.x, c.y, l, static_cast<std::uint8_t>(out.id));
            break;
        case BuildingClass::tower: {
            int a = i16(city.tables, kDsStoreys + 2 * static_cast<std::uint32_t>(out.id)) - 1;
            if (req.tool == 18) {
                a = std::min(tower_storeys(city, req) - 1, tower_limit(city, out.id) - 1);
                set_ma(city, c, static_cast<std::uint8_t>((0x88 + 16 * a) & 0xFF));
            } else {
                set_ma(city, c, static_cast<std::uint8_t>((0x88 + 0x11 * a) & 0xFF));
            }
            set_sprite(city.net->map, c.x, c.y, l, static_cast<std::uint8_t>(out.id));
            if (out.id >= 0xA2 && out.id <= 0xA6) {
                for (const Cell t : tower_cells(city, out.id, c)) {
                    set_ma(city, t, static_cast<std::uint8_t>(((a + 8) << 4) & 0xFF));
                    set_sprite(city.net->map, t.x, t.y, l, static_cast<std::uint8_t>(out.id));
                }
            }
            break;
        }
        case BuildingClass::ski:
            ski_cells(city, c, l, out.id, false, true);
            break;
        default:
            break;
    }
}

void remove_map(City& city, const BuildingRequest& req, BuildingResult& out) {
    const Cell c{.x = out.x, .y = out.y};
    const int l = out.level;
    switch (out.cls) {
        case BuildingClass::footprint:
        case BuildingClass::pieces:
            write_footprint(city, req, out.id, out.cls == BuildingClass::pieces, c, l, out);
            break;
        case BuildingClass::single:
            set_sprite(city.net->map, c.x, c.y, l, kOwnLand);
            break;
        case BuildingClass::tower:
            set_ma(city, c, 0);
            set_sprite(city.net->map, c.x, c.y, l, kOwnLand);
            if (out.id >= 0xA2 && out.id <= 0xA6) {
                for (const Cell t : tower_cells(city, out.id, c)) {
                    set_ma(city, t, 0);
                    set_sprite(city.net->map, t.x, t.y, l, kOwnLand);
                }
            }
            break;
        case BuildingClass::ski:
            ski_cells(city, c, l, out.id, true, true);
            break;
        default:
            break;
    }
}

// The click (3.8.5d) after a valid validation.
void click(City& city, GameState& state, const BuildingRequest& req, bool free, BuildingResult& out, int w, int h) {
    const std::int32_t total = out.build + out.land;
    if (!free && !transport::can_afford(state, total)) {
        out.refused_cash = true;
        return;
    }
    if (catalogue_nearly_full(city, h, w)) {
        out.message = kMsgCatalogue;
        return;
    }
    out.clicked = true;
    const Cell c{.x = out.x, .y = out.y};
    CityStats& stats = city.state.stats;
    const auto fail = [&](int code) {
        out.code = code;
        out.message = building_message(code);
    };
    if (!req.remove) {
        if (out.cls == BuildingClass::port) {
            if (stats.ports >= kMaxPorts && !city.net->rules.tweak.more_ports) {  // #363 lifts the cap
                fail(kPortsFull);
                return;
            }
            ++stats.ports;
        } else if (building_category(out.id) >= 0 && city.state.subs.total() >= kMaxSubsidiaries) {
            fail(kTableFull);
            return;
        }
        if (!free && material_free(city.net->rules, req.tool, out.id)) {
            OA4_LOG_DEBUG("city", "building {:#04x}: no material needed (tweak.green_without_material, {} units kept)",
                          out.id, out.materials);
        } else if (!free) {
            if (detail::material_ring(city, c.x, c.y, out.level, -out.materials, true, kMaterialRadius, 0xFF) > 0) {
                out.message = kMsgMaterials;
                if (out.cls == BuildingClass::port) {
                    --stats.ports;
                }
                return;
            }
            detail::material_ring(city, c.x, c.y, out.level, out.materials, true, kMaterialRadius, 0xFF);
        }
    }
    if (!free) {
        if (req.tool == 15) {
            state.cash = economy::cash_plain(state, -static_cast<std::int64_t>(total));  // plain i32 (3.8.5d step 3)
            if (!req.remove) {
                state.expense_misc = economy::money_add(state, state.expense_misc, total);
            }
        } else {
            economy::book_expense(state, Category::subsidiaries, total);
        }
        out.booked = total;
    }
    const bool water = out.cls == BuildingClass::water_small || out.cls == BuildingClass::water_large ||
                       out.cls == BuildingClass::port;
    if (!req.remove) {
        if (water) {
            if (out.cls != BuildingClass::port) {
                out.subsidiary = add_subsidiary(city, out.id, c);
                if (out.subsidiary < 0) {
                    fail(kTableFull);
                    return;
                }
            }
        } else if (req.tool == kAirportTool) {
            const bool more = city.net->rules.tweak.more_airports;  // #363: no limit of one airport
            if (stats.airport != 0 && !more) {
                fail(kAirportExists);
                return;
            }
            if (stats.airport == 0) {
                out.news.push_back(0x39);  // the airport news only for the first one
            }
            stats.airport = more ? static_cast<std::uint16_t>(stats.airport + 1) : std::uint16_t{1};
            planes_place(city, state, c.x, c.y);
            out.effects.push_back({.kind = BuildingEffect::Kind::planes_place, .x = c.x, .y = c.y});
        } else if (req.tool != 15) {
            out.subsidiary = add_subsidiary(city, out.id, c);
            if (out.subsidiary < 0) {
                fail(kTableFull);
                return;
            }
        }
        build_map(city, req, out);
        if (out.cls == BuildingClass::port) {
            const Cell dock{.x = c.x, .y = c.y + 2};
            // 41ce:0254 only decides whether a ship comes; the ship record gets the side's direction (41ce:0054).
            const int d = shore_direction(out.side);
            if (city.net->rules.modern_construction) {
                // #142: a port built next to a Super Project line gets its lane; the original adds no ship when the
                // line's pillars close every way out (super-projects.md 13).
                (void)clear_ship_lane(*city.net, dock.x, dock.y, d);
            }
            if (ship_route(city, dock.x, dock.y, d) >= 0) {
                (void)ship_add(city, state, dock.x, dock.y, d);
                out.effects.push_back({.kind = BuildingEffect::Kind::ship_add, .x = dock.x, .y = dock.y, .dir = d});
            }
        }
        if (out.id == 0x97 && city.state.subs.count[13] == 1) {
            out.news.push_back(0x67);
        }
        return;
    }
    int r = 0;
    if (water) {
        if (out.cls == BuildingClass::port) {
            if (stats.ports > 0) {
                --stats.ports;
            } else {
                r = kNoPort;
            }
        } else {
            r = remove_subsidiary(city, out.id, c);
        }
        if (r != 0) {
            fail(r);
            return;
        }
        const int which = water_match(city, out.cls, c, out.level);
        if (which > 0) {
            restore_water(city, out.cls, which - 1, c, out.level);
        }
        if (out.cls == BuildingClass::port) {
            ships_remove(state, c.x, c.y + 2);
            out.effects.push_back({.kind = BuildingEffect::Kind::ships_remove, .x = c.x, .y = c.y + 2});
        }
        return;
    }
    if (req.tool == kAirportTool) {
        if (stats.airport > 1 && city.net->rules.tweak.more_airports) {
            // #363: one of several airports: only its own planes go.
            --stats.airport;
            (void)planes_remove_airport(city, state, c.x, c.y);
            out.effects.push_back({.kind = BuildingEffect::Kind::planes_remove, .x = c.x, .y = c.y});
        } else if (stats.airport == 1) {
            stats.airport = 0;
            planes_remove(city, state);
            out.effects.push_back({.kind = BuildingEffect::Kind::planes_remove, .x = c.x, .y = c.y});
        } else {
            fail(kNoAirport);
            return;
        }
    } else if (req.tool != 15) {
        r = remove_subsidiary(city, out.id, c);
        if (r != 0) {
            fail(r);
            return;
        }
    }
    remove_map(city, req, out);
}

}  // namespace

int tower_table_storeys(const City& city, int id) {
    return id >= 0x96 && id <= 0xA6 ? i16(city.tables, kDsStoreys + 2 * static_cast<std::uint32_t>(id)) : 0;
}

int tower_height_limit(const City& city, int id) {
    return id >= 0x96 && id <= 0xA7 ? tower_limit(city, id) : 0;
}

int building_category(int id) noexcept {
    struct Range {
        int lo;
        int hi;
        int cat;
    };
    static constexpr std::array<Range, 21> kRanges{
        {{0xA8, 0xA9, 0},  {0xAA, 0xAB, 1},  {0xAC, 0xAC, 2},  {0xAD, 0xAD, 3},  {0xF0, 0xF2, 4},  {0xEB, 0xED, 5},
         {0xE0, 0xE2, 6},  {0xF3, 0xF5, 7},  {0xE8, 0xEA, 8},  {0xAE, 0xAF, 9},  {0x00, 0x01, 10}, {0x02, 0x02, 11},
         {0x96, 0x96, 12}, {0x97, 0x97, 13}, {0xB2, 0xB2, 14}, {0xF8, 0xFA, 15}, {0x93, 0x95, 16}, {0xE3, 0xE5, 17},
         {0x98, 0x9C, 18}, {0x9D, 0xA1, 19}, {0xA2, 0xA6, 20}}};
    for (const Range& r : kRanges) {
        if (id >= r.lo && id <= r.hi) {
            return r.cat;
        }
    }
    return -1;
}

Message building_message(int code) noexcept {
    switch (code) {
        case -1:
            return {.a = 0x14, .b = 0x5C};
        case -2:
        case -5:
        case -7:
        case -12:
            return {.a = 0x14, .b = 0x28};
        case -3:
            return {.a = 0x23, .b = 0x0E};
        case -4:
        case -6:
        case -13:
            return {.a = 0x14, .b = 0x39};
        case -8:
        case -9:
            return {.a = 0x14, .b = 0x2E};
        case -10:
            return {.a = 0x14, .b = 0x5F};
        case -11:
            return {.a = 0x23, .b = 0x0F};
        case -14:
            return {.a = 0x23, .b = 0x75};
        case -15:
            return {.a = 0x23, .b = 0x76};
        case -20:
            return {.a = 0x14, .b = 0x77};
        case kReservedSite:
        case kReserveNotOwned:
        case kReserveClass:
            return {.a = 0x14, .b = 0x39};
        default:
            return {};
    }
}

bool ports_over_limit(const City& city, const GameState& state) noexcept {
    const Ships& s = state.ships;
    if (city.state.stats.ports > kMaxPorts || std::cmp_greater_equal(s.current, kShipRecords)) {
        return true;
    }
    return std::any_of(s.records.begin() + static_cast<std::ptrdiff_t>(kShipRecords), s.records.end(),
                       [](const ShipRecord& r) { return r.active != 0; });
}

bool airports_over_limit(const City& city) noexcept {
    return city.state.stats.airport > 1;
}

bool material_free(const RuleOptions& rules, int tool, int id) noexcept {
    return rules.tweak.green_without_material && tool == 15 && id >= 0xB4 && id <= 0xB8;
}

BuildingKind building_kind(const City& city, int tool, int variant, int group) {
    using C = BuildingClass;
    if (!in_variants(city, tool, variant) || (tool == 18 && (group < 0 || group > 2 || variant > 4))) {
        return {};
    }
    const int v = variant;
    const auto triple = [v](std::array<int, 3> base) { return base[static_cast<std::size_t>(v / 3)] + v % 3; };
    switch (tool) {
        case 10:
            return {.id = 0xA8 + v, .cls = C::pieces};
        case 11:
            return {.id = 0xAA + v, .cls = v == 3 ? C::water_small : C::footprint};
        case 12:
            return {.id = triple({0xF0, 0xEB, 0xE0}), .cls = C::single};
        case 13:
            return v < 6 ? BuildingKind{.id = triple({0xF3, 0xE8, 0}), .cls = C::single} : BuildingKind{};
        case 14:
            if (v == 2 || v == 3) {
                return {.id = v - 2, .cls = C::ski};
            }
            if (v == 4) {
                return {.id = 2, .cls = C::water_large};
            }
            return {.id = 0xAE + v, .cls = C::footprint};
        case 15:
            if (v < 4) {
                return {.id = 0xB4 + v, .cls = C::pieces};
            }
            return {.id = v < 6 ? 0xB8 : 0xB8 + v, .cls = C::footprint};
        case 16:
            return v == 2 ? BuildingKind{.id = 0xB2, .cls = C::footprint}
                          : BuildingKind{.id = 0x96 + v, .cls = C::tower};
        case 17:
            return {.id = triple({0xF8, 0x93, 0xE3}), .cls = C::single};
        case 18:
            return {.id = 0x98 + 5 * group + v, .cls = C::tower};
        case kAirportTool:
            return {.id = 0xBA, .cls = C::pieces};
        case kPortTool:
            return {.id = 1, .cls = C::port};
        default:
            return {};
    }
}

CursorSnap cursor_snap(const City& city, int tool, int variant) {
    // 2142:0345..0487: these tools and variants pass (1, 1) whatever their size.
    const bool keep = tool == 10 || tool == 18 || tool == kAirportTool || tool == kPortTool ||
                      (tool == 11 && variant == 3) || (tool == 14 && variant >= 2 && variant <= 4) ||
                      (tool == 15 && variant >= 0 && variant <= 3);
    if (keep || tool < 10 || tool > 17 || variant < 0) {
        return {};
    }
    // 2142:027c: the pairs of the tools before this one, then the variant's pair.
    int index = 0;
    for (int k = 10; k < tool; ++k) {
        index += 2 * city.tables.u16(kDsToolSizeCounts + 2 * static_cast<std::uint32_t>(k - 10));
    }
    if (variant >= city.tables.u16(kDsToolSizeCounts + 2 * static_cast<std::uint32_t>(tool - 10))) {
        return {};  // past the tool's pairs (building_kind refuses such variants too)
    }
    index += 2 * variant;
    const int first = city.tables.u16(kDsToolSizes + 2 * static_cast<std::uint32_t>(index));
    const int second = city.tables.u16(kDsToolSizes + 2 * static_cast<std::uint32_t>(index + 1));
    // A zero size would divide by zero in the original; only tables without the EXE's values have one.
    return {.u = std::max(second, 1), .v = std::max(first, 1)};
}

transport::Cell snap_cursor(int x, int ys, CursorSnap snap) noexcept {
    if (snap.u <= 1 && snap.v <= 1) {
        return {.x = x, .y = ys};
    }
    // 1e54:0818 via 1e54:063a / 0660; C++ division truncates toward zero like idiv.
    int u = x + ys - ys / 2;
    int v = ys - u;
    u = u / std::max(snap.u, 1) * std::max(snap.u, 1);
    v = v / std::max(snap.v, 1) * std::max(snap.v, 1);
    const int sy = u + v;
    return {.x = u - (sy - sy / 2), .y = sy};
}

bool free_placement(const City& city) noexcept {
    return city.net != nullptr && city.net->rules.modern_construction && city.net->rules.tweak.free_building_placement;
}

transport::Cell tool_cursor(const City& city, int tool, int variant, bool remove, int x, int ys, int view_level) {
    const transport::Cell snapped = snap_cursor(x, ys, cursor_snap(city, tool, variant));
    const BuildingKind kind = building_kind(city, tool, variant, 0);
    if (!free_placement(city) || kind.cls != BuildingClass::footprint) {
        return snapped;
    }
    if (!remove) {
        return {.x = x, .y = ys};
    }
    const int l = top_level(city, x, ys, view_level);
    if (l < 0 || sprite(city, {.x = x, .y = ys + 2 * l}, l) != kind.id) {
        return snapped;
    }
    const std::vector<Cell> cells = footprint_cells(city, x, ys + 2 * l, l);
    return cells.empty() ? snapped : transport::Cell{.x = cells.front().x, .y = cells.front().y - 2 * l};
}

namespace {

// The area cells the building of `kind` covers from c (the cells cell_free tests, plus the extra tower cells).
std::vector<Cell> area_cells(const City& city, const BuildingKind& kind, Cell c) {
    std::vector<Cell> cells;
    if (kind.cls == BuildingClass::footprint || kind.cls == BuildingClass::pieces) {
        const auto [r, n] = footprint_byte(city, kind.id - 0xA8);
        walk_area(city, c, r, n, [&](Cell p, int /*i*/) { cells.push_back(p); });
    } else {
        cells.push_back(c);
    }
    if (kind.cls == BuildingClass::tower) {
        for (const Cell t : tower_cells(city, kind.id, c)) {
            cells.push_back(t);
        }
    }
    return cells;
}

// Reservations (transport.md 3.8.5i): the index of the reservation whose cells (on the same level) overlap `cells`, -1
// for none. `exact`: set when that reservation is the very site the request builds (tool, variant, group, anchor).
int overlapping_reservation(const City& city, const std::vector<Cell>& cells, int level) {
    const auto& list = city.state.reservations;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].level != level) {
            continue;
        }
        for (const Cell c : list[i].cells) {
            if (std::ranges::any_of(cells, [c](Cell q) { return q == c; })) {
                return static_cast<int>(i);
            }
        }
    }
    return -1;
}

}  // namespace

BuildingResult building_tool(City& city, GameState& state, const BuildingRequest& req, bool free, bool apply) {
    BuildingResult out;
    const BuildingKind kind = building_kind(city, req.tool, req.variant, req.group);
    out.id = kind.id;
    out.cls = kind.cls;
    if (kind.cls == BuildingClass::none) {
        OA4_LOG_ERROR("city", "building tool: tool {} variant {} group {} has no building", req.tool, req.variant,
                      req.group);
        out.code = kWrongBuilding;
        return out;
    }
    const bool water = kind.cls == BuildingClass::water_small || kind.cls == BuildingClass::water_large ||
                       kind.cls == BuildingClass::port;
    // 3.8.5b: the level.
    if (!req.remove) {
        out.level = water ? ground_pick_water(city, req.x, req.ys, req.view_level)
                          : ground_pick_land(city, req.x, req.ys, req.view_level);
    } else if (kind.cls == BuildingClass::ski) {
        out.level = ground_pick_land(city, req.x, req.ys, req.view_level);
    } else {
        out.level = top_level(city, req.x, req.ys, req.view_level);
    }
    out.x = req.x;
    out.y = req.ys + 2 * out.level;
    // The tool area (6a1a:4B3C, 6a1a:5D96): set only past the build-mode level test; the remove mode of classes 0..3
    // and 7 keeps the last one (state).
    CityState& cs = city.state;
    if (water && (req.remove || out.level >= 0)) {
        const std::int16_t n = kind.cls == BuildingClass::water_small ? 2 : (kind.cls == BuildingClass::port ? 3 : 4);
        cs.tool_area_w = cs.tool_area_h = n;
    } else if (!water && !req.remove && out.level >= 0) {
        if (kind.cls == BuildingClass::single || kind.cls == BuildingClass::tower) {
            cs.tool_area_w = cs.tool_area_h = 1;
        } else {
            const auto [r, c] = footprint_byte(city, kind.id - 0xA8);
            cs.tool_area_w = static_cast<std::int16_t>(r);
            cs.tool_area_h = static_cast<std::int16_t>(c);
        }
    }
    const int w = cs.tool_area_w;
    const int h = cs.tool_area_h;
    out.code = validate(city, req, out, w, h);
    if (out.code != 0) {
        out.message = building_message(out.code);
        OA4_LOG_DEBUG("city", "building tool {} variant {} at ({}, {}) L{}: refused with {}", req.tool, req.variant,
                      out.x, out.y, out.level, out.code);
        return out;
    }
    // Remake extra (3.8.5i): a reserved site is not built on by anything but its own click.
    int claimed = -1;
    if (!req.remove && !water && !city.state.reservations.empty()) {
        const int hit = overlapping_reservation(city, area_cells(city, kind, {.x = out.x, .y = out.y}), out.level);
        if (hit >= 0) {
            const Reservation& r = city.state.reservations[static_cast<std::size_t>(hit)];
            if (r.tool == req.tool && r.variant == req.variant && r.group == req.group && r.level == out.level &&
                std::ranges::any_of(r.cells, [&](Cell c) { return c.x == out.x && c.y == out.y; })) {
                claimed = hit;
            } else {
                out.code = kReservedSite;
                out.message = building_message(out.code);
                return out;
            }
        }
    }
    out.valid = true;
    // 3.8.5c: price and materials.
    const int index = city.net->tables.tool_price_index(req.tool, price_variant(req));
    // 2142:0c64 / 0cd8: the words, tool 18 scaled to the storeys (16-bit results), then x 1000.
    std::int32_t word = price_word(city, index);
    std::int32_t q = (index >= 0 && index < static_cast<int>(kBuildingPriceWords))
                         ? i16(city.tables, kDsMaterials + 2 * static_cast<std::uint32_t>(index))
                         : 0;
    if (req.tool == 18) {
        word = static_cast<std::int16_t>(tower_scale(city, req, word));
        q = static_cast<std::int16_t>(tower_scale(city, req, q));
    }
    std::int32_t base = word * 1000;
    if (q == 0) {
        q = 1;
    }
    if (req.tool == kPortTool) {
        base /= 10;
    }
    // 2282:17a6: (price << 3) / 4 and (2 land << 3) / 4; the US and floppy builds divide by 6 / 10 (#274).
    const std::int32_t d = money_divisor(city.net->rules.params);
    out.build = base * 8 / d;
    out.land = req.remove ? 0 : 16 * transport::land_price(*city.net, out.x, out.y, h, w) / d;
    out.build =
        transport::filtered_price(*city.net, state, req.tool, w * h, out.level, req.remove, out.build + out.land) -
        out.land;
    out.materials = q;
    if (!apply) {
        return out;
    }
    click(city, state, req, free, out, w, h);
    if (claimed >= 0 && out.ok()) {
        city.state.reservations.erase(city.state.reservations.begin() + claimed);  // the building stands now
    }
    OA4_LOG_DEBUG("city", "building tool {} variant {} {} id {:#04x} at ({}, {}) L{}: code {}, booked {}, news {}",
                  req.tool, req.variant, req.remove ? "remove" : "build", out.id, out.x, out.y, out.level, out.code,
                  out.booked, out.news.size());
    return out;
}

bool building_at(const City& city, int x, int y, int level, BuildingRequest& out) {
    const std::uint8_t s = sprite_at(city.net->map, x, y, level);
    if (s == kNoSprite) {
        return false;
    }
    static constexpr std::array<int, 9> kTools{10, 11, 12, 13, 14, 15, 16, 17, kAirportTool};
    for (const int tool : kTools) {
        for (int v = 0; v < 16; ++v) {
            const BuildingKind k = building_kind(city, tool, v, 0);
            if (k.cls == BuildingClass::none) {
                continue;
            }
            int want = -1;
            if (k.cls == BuildingClass::footprint || k.cls == BuildingClass::single || k.cls == BuildingClass::tower) {
                want = k.id;
            } else if (k.cls == BuildingClass::pieces) {
                want = piece(city, footprint(city, k.id).first);
            }
            if (want == s) {
                out.tool = tool;
                out.variant = v;
                out.group = 0;
                return true;
            }
        }
    }
    if (s >= 0x98 && s <= 0xA6) {
        out.tool = 18;
        out.group = (s - 0x98) / 5;
        out.variant = (s - 0x98) % 5;
        return true;
    }
    return false;
}

bool replaceable_sprite(int sprite) noexcept {
    return (sprite >= 0x93 && sprite <= 0xA1) || (sprite >= 0xE0 && sprite <= 0xE5) ||
           (sprite >= 0xE8 && sprite <= 0xED) || (sprite >= 0xF0 && sprite <= 0xF5) ||
           (sprite >= 0xF8 && sprite <= 0xFA);
}

bool replaceable_multi_sprite(int sprite) noexcept {
    return sprite == 0xAA || sprite == 0xAB || sprite == 0xAC || sprite == 0xAE || sprite == 0xAF || sprite == 0xB2;
}

bool town_land_sprite(int sprite) noexcept {
    return sprite == kField || sprite == kHouses || sprite == kSmallHouses;
}

bool demolish_town_on(const RuleOptions& rules) noexcept {
    return rules.modern_construction && rules.tweak.demolish_town;
}

std::vector<Cell> footprint_cells(const City& city, int x, int y, int level) {
    const Cell at{.x = x, .y = y};
    if (!MapLayers::inside(x, y)) {
        return {};
    }
    BuildingRequest r;
    if (!building_at(city, x, y, level, r)) {
        return {};
    }
    const BuildingKind kind = building_kind(city, r.tool, r.variant, r.group);
    const std::uint8_t s = sprite(city, at, level);
    if (kind.cls != BuildingClass::footprint || kind.id != s) {
        return {};
    }
    const auto [rows, n] = footprint_byte(city, kind.id - 0xA8);
    const CursorSnap snap = cursor_snap(city, r.tool, r.variant);
    // #195: a freely placed building's cells carry the anchor's shift; 0 = the original's grid.
    const MapLayers& map = city.net->map;
    const std::uint16_t entry = map.piece_entry(x, y, level);
    const auto anchor = [&](transport::Cell screen) {
        return entry == 0 ? snap_cursor(screen.x, screen.y, snap) == screen
                          : core::pieces::anchor_entry(screen.x, screen.y, level, rows, n) == entry;
    };
    // Anchors of one grid tile the map in blocks of the building's size, so at most one of them covers `at`.
    for (int b = 0; b < rows; ++b) {
        for (int a = 0; a < n; ++a) {
            const Cell p = offset(city, at, -a, -b);
            const transport::Cell screen{.x = p.x, .y = p.y - 2 * level};
            if (!MapLayers::inside(p.x, p.y) || !anchor(screen)) {
                continue;
            }
            std::vector<Cell> cells;
            walk_area(city, p, rows, n, [&](Cell c, int /*i*/) { cells.push_back(c); });
            const bool whole = std::ranges::all_of(cells, [&](Cell c) {
                return MapLayers::inside(c.x, c.y) && sprite(city, c, level) == s &&
                       map.piece_entry(c.x, c.y, level) == entry;
            });
            if (whole && std::ranges::any_of(cells, [&](Cell c) { return c == at; })) {
                return cells;
            }
        }
    }
    OA4_LOG_DEBUG("city", "footprint_cells: no whole building {:#04x} covers ({}, {}) L{}", s, x, y, level);
    return {};
}

namespace {

constexpr Message kMsgNotBuildable{.a = 0x14, .b = 0x39};
constexpr std::uint8_t kTowerMark = 0x08;  // MA bit 3: a tower the player built or bought

bool tower_sprite(int s) noexcept {
    return s >= 0x96 && s <= 0xA1;
}

std::uint8_t ma_of(const City& city, Cell c) {
    return MapLayers::inside(c.x, c.y) ? city.net->map.ma[MapLayers::index(c.x, c.y)] : std::uint8_t{0};
}

// A subsidiary of the category of building id `id` at exactly c (what the remove click's 13ea looks for).
bool has_subsidiary(const City& city, int id, Cell c) {
    const int cat = building_category(id);
    if (cat < 0) {
        return false;
    }
    const Subsidiaries& subs = city.state.subs;
    const unsigned first = subs.first(static_cast<unsigned>(cat));
    for (unsigned i = first; i < first + subs.count[static_cast<std::size_t>(cat)]; ++i) {
        if (subs.x[i] == static_cast<std::uint8_t>(c.x & 0xFF) && subs.y[i] == static_cast<std::uint8_t>(c.y & 0xFF)) {
            return true;
        }
    }
    return false;
}

// The player owns the building on c: a subsidiary of its category at exactly (x, y), or a marked tower.
bool owned_by_player(const City& city, Cell c, int s) {
    if (tower_sprite(s) && (ma_of(city, c) & kTowerMark) != 0) {
        return true;
    }
    return has_subsidiary(city, s, c);
}

// The price of the remove click on the building s at c (3.8.5c): the build price of its tool and variant; a tool-18
// tower scaled to its built storeys (the original scales by the tool's storey setting, which a replaced tower lacks).
std::int32_t removal_price(const City& city, Cell c, int level) {
    BuildingRequest r;
    if (!building_at(city, c.x, c.y, level, r)) {
        OA4_LOG_WARN("city", "build over: no tool builds the sprite at ({}, {}) L{}; removal priced 0", c.x, c.y,
                     level);
        return 0;
    }
    std::int32_t word = price_word(city, city.net->tables.tool_price_index(r.tool, price_variant(r)));
    if (r.tool == 18) {
        r.storeys = (ma_of(city, c) & 7) + 1;
        word = static_cast<std::int16_t>(tower_scale(city, r, word));
    }
    return word * 1000 * 8 / money_divisor(city.net->rules.params);
}

// Why the extra must not replace the building s at c (level): the player's own (kReplaceOwn), or a track piece on its
// level (kReplaceTrack); 0 when it may.
int replace_refusal(const City& city, Cell c, int level, int s) {
    if (owned_by_player(city, c, s)) {
        return kReplaceOwn;
    }
    return track(city, c, level) != kNoSprite ? kReplaceTrack : 0;
}

// The price of buying and removing the building s at c (level): (value + commission) x 100 of a market offer for the
// cell (city-and-market.md 3.5) and the remove click's price.
ReplacedBuilding price_replaced(const City& city, const GameState& state, Cell c, int level, int s) {
    const int cat = building_category(s);
    const OfferFigures f = cell_offer_figures(city, state, c.x, c.y, static_cast<unsigned>(cat));
    return {.x = c.x,
            .y = c.y,
            .level = level,
            .sprite = s,
            .category = cat,
            .purchase = wrap32(static_cast<std::int64_t>(f.value + f.commission) * 100),
            .commission = wrap32(static_cast<std::int64_t>(f.commission) * 100),
            .removal = removal_price(city, c, level)};
}

// The bought building b covers map cell c.
bool covers(const ReplacedBuilding& b, Cell c) {
    if (b.cells.empty()) {
        return b.x == c.x && b.y == c.y;
    }
    return std::ranges::any_of(b.cells, [&](Cell p) { return p == c; });
}

}  // namespace

std::optional<ReplacedBuilding> town_building(const City& city, const GameState& state, int x, int y, int level,
                                              int& refusal) {
    refusal = 0;
    const Cell at{.x = x, .y = y};
    if (!MapLayers::inside(x, y)) {
        return std::nullopt;
    }
    const std::uint8_t s = sprite(city, at, level);
    if (replaceable_sprite(s)) {
        refusal = replace_refusal(city, at, level, s);
        return price_replaced(city, state, at, level, s);
    }
    if (!replaceable_multi_sprite(s)) {
        return std::nullopt;
    }
    std::vector<Cell> cells = footprint_cells(city, x, y, level);
    if (cells.empty()) {
        return std::nullopt;  // a broken building: the vanilla validation refuses it
    }
    // The player's subsidiary may stand on the anchor (built) or on the piece the market lists (bought there).
    if (std::ranges::any_of(cells, [&](Cell c) { return has_subsidiary(city, s, c); })) {
        refusal = kReplaceOwn;
    } else if (std::ranges::any_of(cells, [&](Cell c) { return track(city, c, level) != kNoSprite; })) {
        refusal = kReplaceTrack;
    }
    // P1's price applied to the whole building: the market offer of every cell (only the piece the turnover reads
    // has a turnover, city-and-market.md 3.2; the others value at none), the remove click once (one click removes
    // the whole footprint for the tool's build price, 3.8.5c).
    ReplacedBuilding b = price_replaced(city, state, cells.front(), level, s);
    for (std::size_t i = 1; i < cells.size(); ++i) {
        const OfferFigures f =
            cell_offer_figures(city, state, cells[i].x, cells[i].y, static_cast<unsigned>(b.category));
        b.purchase = wrap_add(b.purchase, wrap32(static_cast<std::int64_t>(f.value + f.commission) * 100));
        b.commission = wrap_add(b.commission, wrap32(static_cast<std::int64_t>(f.commission) * 100));
    }
    b.cells = std::move(cells);
    return b;
}

ReplaceResult building_replace(City& city, GameState& state, const BuildingRequest& req) {
    OA4_LOG_SCOPE("building_replace", "tool={} variant={} group={} at=({}, {}) view={} cash={}", req.tool, req.variant,
                  req.group, req.x, req.ys, req.view_level, state.cash);
    ReplaceResult out;
    const BuildingKind kind = building_kind(city, req.tool, req.variant, req.group);
    const bool land_class = kind.cls == BuildingClass::footprint || kind.cls == BuildingClass::single ||
                            kind.cls == BuildingClass::tower || kind.cls == BuildingClass::pieces;
    int level = -1;
    if (!req.remove && land_class) {
        level = ground_pick_land(city, req.x, req.ys, req.view_level);
        if (level < 0) {
            // The vanilla pick refuses a building under the cursor; the extra takes its level if it can replace it.
            const int l0 = ground_pick(city, req.x, req.ys, req.view_level);
            int code = 0;
            if (l0 >= 0 && town_building(city, state, req.x, req.ys + 2 * l0, l0, code).has_value()) {
                level = l0;
            }
        }
    }
    if (level >= 3) {
        const Cell at{.x = req.x, .y = req.ys + 2 * level};
        for (const Cell p : area_cells(city, kind, at)) {
            if (!MapLayers::inside(p.x, p.y) ||
                std::ranges::any_of(out.replaced, [&](const ReplacedBuilding& b) { return covers(b, p); })) {
                continue;
            }
            int code = 0;
            std::optional<ReplacedBuilding> b = town_building(city, state, p.x, p.y, level, code);
            if (!b) {
                continue;  // the vanilla validation decides
            }
            const int s = b->sprite;
            if (code != 0) {
                out.build.code = code;
                out.build.message = kMsgNotBuildable;
                out.build.id = kind.id;
                out.build.cls = kind.cls;
                out.build.level = level;
                out.build.x = p.x;
                out.build.y = p.y;
                OA4_LOG_DEBUG("city", "build over: ({}, {}) L{} sprite {:#04x} refused with {}", p.x, p.y, level, s,
                              code);
                return out;
            }
            out.purchase = wrap_add(out.purchase, b->purchase);
            out.removal = wrap_add(out.removal, b->removal);
            out.replaced.push_back(std::move(*b));
        }
    }
    if (out.replaced.empty()) {
        out.build = building_tool(city, state, req, false, true);
        out.total = out.build.build + out.build.land;
        out.booked = out.build.booked;
        return out;
    }
    clear_bought(city.net->map, out.replaced);
    const BuildingResult check = building_tool(city, state, req, false, false);
    if (!check.valid) {
        out.build = check;
        return out;
    }
    out.total = wrap32(static_cast<std::int64_t>(check.build) + check.land + out.purchase + out.removal);
    if (!transport::can_afford(state, out.total)) {
        out.build = check;
        out.build.refused_cash = true;
        return out;
    }
    book_bought(state, out.replaced);
    out.build = building_tool(city, state, req, false, true);
    out.booked = wrap32(static_cast<std::int64_t>(out.purchase) + out.removal + out.build.booked);
    if (out.build.ok()) {
        city.state.build_over_used = true;
    }
    OA4_LOG_INFO("city",
                 "build over: tool {} variant {} at ({}, {}) L{} replaced {} building(s): purchase {}, removal {}, "
                 "build {}, land {}, code {}",
                 req.tool, req.variant, out.build.x, out.build.y, level, out.replaced.size(), out.purchase, out.removal,
                 out.build.build, out.build.land, out.build.code);
    return out;
}

BuildingResult building_sketch(City& city, GameState& state, const BuildingRequest& req) {
    const BuildingKind kind = building_kind(city, req.tool, req.variant, req.group);
    const bool land_class = kind.cls == BuildingClass::footprint || kind.cls == BuildingClass::single ||
                            kind.cls == BuildingClass::tower || kind.cls == BuildingClass::pieces;
    const int level = req.remove || !land_class ? -1 : ground_pick(city, req.x, req.ys, req.view_level);
    int cleared = 0;
    if (level >= 3) {
        for (const Cell p : area_cells(city, kind, {.x = req.x, .y = req.ys + 2 * level})) {
            if (!MapLayers::inside(p.x, p.y)) {
                continue;
            }
            const std::uint8_t s = sprite(city, p, level);
            const int occ = occupancy_at(city, p, level);
            // What the build mode's level pick keeps (ground, fields, houses, below the ground) and water stay.
            if (s == kNoSprite || s == kOwnLand || occ == 0x80 || occ == 0x81 || occ == 0x82 || occ == 0x83 ||
                occ == 0x84 || occ == 0x85 || occ == 0xFE) {
                continue;
            }
            // A whole multi-cell building goes with all its cells (issue #22: the bought one of a build over).
            if (const std::vector<Cell> whole = footprint_cells(city, p.x, p.y, level); !whole.empty()) {
                for (const Cell q : whole) {
                    set_sprite(city.net->map, q.x, q.y, level, kOwnLand);
                    ++cleared;
                }
                continue;
            }
            if (tower_sprite(s)) {
                city.net->map.ma[MapLayers::index(p.x, p.y)] = 0;
            }
            set_sprite(city.net->map, p.x, p.y, level, kOwnLand);
            ++cleared;
        }
    }
    BuildingResult out = building_tool(city, state, req, true, true);
    OA4_LOG_TRACE("city", "building sketch: tool {} variant {} at ({}, {}) L{}: {} cell(s) cleared, code {}", req.tool,
                  req.variant, req.x, req.ys, level, cleared, out.code);
    return out;
}

namespace {

// Side lengths (rows along 5, cells along 3) of the area a building of `kind` covers from its anchor; {1, 1} for the
// one-cell classes.
std::pair<int, int> area_size(const City& city, const BuildingKind& kind) {
    switch (kind.cls) {
        case BuildingClass::footprint:
        case BuildingClass::pieces:
            return footprint_byte(city, kind.id - 0xA8);
        case BuildingClass::water_small:
            return {2, 2};
        case BuildingClass::water_large:
            return {4, 4};
        case BuildingClass::port:
            return {3, 3};
        default:
            return {1, 1};
    }
}

// The cells of a building of `kind` anchored at p (the cells its remove click writes, the tower's extra cells too).
std::vector<Cell> building_cells(const City& city, const BuildingKind& kind, Cell p) {
    if (kind.cls == BuildingClass::footprint || kind.cls == BuildingClass::pieces ||
        kind.cls == BuildingClass::single || kind.cls == BuildingClass::tower) {
        return area_cells(city, kind, p);
    }
    std::vector<Cell> cells;
    const auto [rows, n] = area_size(city, kind);
    walk_area(city, p, rows, n, [&](Cell c, int /*i*/) { cells.push_back(c); });
    return cells;
}

// The remove click of 3.8.5d would find the building at anchor p the player's: a subsidiary of its category there; a
// tool-15 object has none (its remove click needs none); the airport and the ports their counters.
bool removable_own(const City& city, int tool, const BuildingKind& kind, Cell p) {
    if (tool == 15) {
        return true;
    }
    if (tool == kAirportTool) {
        return city.state.stats.airport == 1 || (city.net->rules.tweak.more_airports && city.state.stats.airport > 1);
    }
    if (kind.cls == BuildingClass::port) {
        return city.state.stats.ports > 0;
    }
    return has_subsidiary(city, kind.id, p);
}

// The candidate kinds at the cursor cell: the one building_at names (it knows a piece-built building only by its
// anchor's first piece), the piece-built kinds with the cell's sprite among their pieces (factories, tool-15 objects,
// the airport from any of their cells), and the classes no sprite names (the water projects, the port, the ski slopes).
std::vector<BuildingRequest> demolish_kinds(const City& city, Cell at, int level) {
    std::vector<BuildingRequest> out;
    BuildingRequest found;
    if (building_at(city, at.x, at.y, level, found)) {
        out.push_back(found);
    }
    const std::uint8_t s = sprite(city, at, level);
    static constexpr std::array<int, 3> kPieceTools{10, 15, kAirportTool};
    for (const int tool : kPieceTools) {
        for (int v = 0; v < 16; ++v) {
            const BuildingKind k = building_kind(city, tool, v, 0);
            if (k.cls != BuildingClass::pieces ||
                std::ranges::any_of(out, [&](const BuildingRequest& r) { return r.tool == tool && r.variant == v; })) {
                continue;
            }
            const Footprint f = footprint(city, k.id);
            for (int i = 0; i < f.rows * f.cells; ++i) {
                if (piece(city, f.first + i) == s) {
                    out.push_back({.tool = tool, .variant = v});
                    break;
                }
            }
        }
    }
    for (const BuildingRequest& k :
         {BuildingRequest{.tool = 11, .variant = 3}, BuildingRequest{.tool = 14, .variant = 4},
          BuildingRequest{.tool = kPortTool, .variant = 0}, BuildingRequest{.tool = 14, .variant = 2},
          BuildingRequest{.tool = 14, .variant = 3}}) {
        out.push_back(k);
    }
    return out;
}

// Whose building the demolish search looks for.
enum class Owner : std::uint8_t {
    player,  // the player's own (what the remove click of its tool would remove)
    nobody,  // tweak.demolish_town (#191): a building of the tools' land classes nobody owns
};

// The kinds the switch may take when nobody owns them: not the public tool-15 objects (the player removes any of
// them already), the airport, the port, the water projects or the ski slopes (their removal writes water back or
// tests counters, not a building).
bool neutral_kind(int tool, const BuildingKind& kind) noexcept {
    return tool != 15 && tool != kAirportTool && tool != kPortTool &&
           (kind.cls == BuildingClass::footprint || kind.cls == BuildingClass::single ||
            kind.cls == BuildingClass::tower || kind.cls == BuildingClass::pieces);
}

// Nobody owns the building of `kind` anchored at `anchor` with `cells`: no subsidiary of its category on any of its
// cells (the market may list a multi-cell building on another piece), no protected tower (MA bit 3).
bool nobody_owns(const City& city, const BuildingKind& kind, Cell anchor, const std::vector<Cell>& cells) {
    if (kind.cls == BuildingClass::tower && (ma_of(city, anchor) & kTowerMark) != 0) {
        return false;
    }
    return std::ranges::none_of(cells, [&](Cell c) { return has_subsidiary(city, kind.id, c); });
}

// Looks for the building of `owner` that covers `at` (level `level`): its remove request, validated (price in
// `checked`), or nullopt.
std::optional<BuildingRequest> find_building(City& city, GameState& state, Cell at, int level, Owner owner,
                                             BuildingResult& checked, std::vector<Cell>& cells) {
    for (const BuildingRequest& k : demolish_kinds(city, at, level)) {
        const BuildingKind kind = building_kind(city, k.tool, k.variant, k.group);
        if (kind.cls == BuildingClass::none || (owner == Owner::nobody && !neutral_kind(k.tool, kind))) {
            continue;
        }
        // Anchors whose area can reach `at`: back along both axes of the area; a tower's extra cells lie up to two
        // steps away on either side; a ski slope only from its own cell (its remove pick is the ground pick).
        int a0 = 0;
        int b0 = 0;
        int a1 = 0;
        int b1 = 0;
        if (kind.cls == BuildingClass::tower) {
            a0 = b0 = -2;
            a1 = b1 = 2;
        } else if (kind.cls != BuildingClass::ski) {
            const auto [rows, n] = area_size(city, kind);
            a0 = 1 - n;
            b0 = 1 - rows;
        }
        // Buildings never overlap on one level, so at most one anchor passes; the order does not matter.
        for (int b = b0; b <= b1; ++b) {
            for (int a = a0; a <= a1; ++a) {
                const Cell p = offset(city, at, a, b);
                if (!MapLayers::inside(p.x, p.y)) {
                    continue;
                }
                std::vector<Cell> area = building_cells(city, kind, p);
                if (kind.cls != BuildingClass::ski &&
                    std::ranges::none_of(area, [&](Cell c) { return c.x == at.x && c.y == at.y; })) {
                    continue;
                }
                BuildingRequest r = k;
                r.remove = true;
                r.x = p.x;
                r.ys = p.y - 2 * level;
                r.view_level = level;
                if (r.tool == 18) {
                    r.storeys = (ma_of(city, p) & 7) + 1;  // the built storeys (as removal_price)
                }
                const BuildingResult v = building_tool(city, state, r, true, false);
                if (!v.valid || (kind.cls != BuildingClass::ski && v.level != level)) {
                    continue;
                }
                const Cell anchor{.x = v.x, .y = v.y};
                if (owner == Owner::player ? !removable_own(city, r.tool, kind, anchor)
                                           : !nobody_owns(city, kind, anchor, area)) {
                    continue;
                }
                checked = v;
                cells = kind.cls == BuildingClass::ski ? std::vector<Cell>{{.x = v.x, .y = v.y}} : std::move(area);
                return r;
            }
        }
    }
    return std::nullopt;
}

// The land tool's price (3.8.5f) of one KAUF drag over `cells` on `level`: (sum of 2 x land_price(x, y, 1, 1), or 100
// when that is <= 0) x 5 / 4, through the construction.price filter of tool 19; 0..INT32_MAX, never wrapped (#79).
// 0 without cells (no filter call).
std::int32_t land_drag_price(const City& city, const GameState& state, const std::vector<Cell>& cells, int level) {
    if (cells.empty()) {
        return 0;
    }
    std::int64_t sum = 0;
    for (const Cell c : cells) {
        sum += 2 * static_cast<std::int64_t>(transport::land_price(*city.net, c.x, c.y, 1, 1));
    }
    if (sum <= 0) {
        sum = 100;
    }
    const auto n = static_cast<int>(cells.size());
    return capped_price(transport::filtered_price(*city.net, state, kLandTool, n, level, false,
                                                  capped_price(sum * 5 / money_divisor(city.net->rules.params))));
}

// The removal part of a town house under tweak.demolish_town: the remove click's price (3.8.5c, 2 x word x 1000) of
// the player's Häuser kind that matches it - small houses 0xBD as Häuser 1 (0x93, tool 17 variant 3), the bigger
// building 0xBC as Häuser 3 (0x95, variant 5). A field has nothing to remove.
std::int32_t town_land_removal(const City& city, int s) {
    if (s != kHouses && s != kSmallHouses) {
        return 0;
    }
    const BuildingRequest r{.tool = 17, .variant = s == kSmallHouses ? 3 : 5};
    const std::int32_t word = price_word(city, city.net->tables.tool_price_index(r.tool, price_variant(r)));
    return std::max(word * 1000 * 8 / money_divisor(city.net->rules.params), 0);
}

// tweak.demolish_town (#191): a town house or field at `at`, or a building of the tools' land classes nobody owns
// that covers it. Fills target, cells, the anchor, the removal and the land price (or the track refusal); false when
// there is none (the caller refuses as without the switch).
bool detect_neutral(City& city, GameState& scratch, const GameState& state, Cell at, DemolishResult& out) {
    ReplacedBuilding b{.x = at.x, .y = at.y, .level = out.level, .sprite = sprite(city, at, out.level)};
    if (town_land_sprite(b.sprite)) {
        b.cells = {at};
        b.removal = town_land_removal(city, b.sprite);
    } else {
        BuildingResult checked;
        if (!find_building(city, scratch, at, out.level, Owner::nobody, checked, b.cells)) {
            return false;
        }
        b.x = checked.x;
        b.y = checked.y;
        b.sprite = checked.id;
        b.removal = std::max(checked.build, 0);  // its own remove click's price (a tool-18 tower at its built storeys)
    }
    out.target = DemolishTarget::neutral;
    out.cells = b.cells;
    if (std::ranges::any_of(b.cells, [&](Cell c) { return track(city, c, out.level) != kNoSprite; })) {
        out.code = kReplaceTrack;  // track on the cell, as for a town building
        out.message = kMsgNotBuildable;
        return true;
    }
    out.land = land_drag_price(city, state, b.cells, out.level);
    out.total = capped_price(static_cast<std::int64_t>(out.land) + b.removal);
    out.bought = std::move(b);
    return true;
}

// The cells of a neutral building as after its removal: own land (sprite 1) on its level, a tower's MA cleared on all
// of its cells (the remove click's class-2 write, 3.8.5d).
void clear_neutral(MapLayers& map, const ReplacedBuilding& b) {
    for (const Cell c : b.cells) {
        if (!MapLayers::inside(c.x, c.y)) {
            OA4_LOG_WARN("city", "demolish: cell ({}, {}) outside the map skipped", c.x, c.y);
            continue;
        }
        if (b.sprite >= 0x96 && b.sprite <= 0xA7) {
            map.ma[MapLayers::index(c.x, c.y)] = 0;
        }
        set_sprite(map, c.x, c.y, b.level, kOwnLand);
    }
}

// What the tool finds at screen cell (x, ys): target, level, cells and the own remove request (validated, its price in
// out.remove), the town building's buy-out price or the neutral building's land and removal price; refusals with
// their code and message. Writes nothing to the map.
void demolish_detect(City& city, const GameState& state, int x, int ys, int view_level, DemolishResult& out) {
    out.level = top_level(city, x, ys, view_level);
    const auto refuse = [&](int code, Message m) {
        out.code = code;
        out.message = m;
    };
    if (out.level < 0) {
        refuse(kWrongBuilding, building_message(kWrongBuilding));
        return;
    }
    const Cell at{.x = x, .y = ys + 2 * out.level};
    GameState scratch = state;  // building_tool takes the state mutable; the validation does not change it
    if (const std::optional<BuildingRequest> own =
            find_building(city, scratch, at, out.level, Owner::player, out.remove, out.cells)) {
        out.target = DemolishTarget::own;
        out.request = *own;
        out.total = out.remove.build + out.remove.land;
        return;
    }
    int code = 0;
    std::optional<ReplacedBuilding> town = town_building(city, state, at.x, at.y, out.level, code);
    if (!town && demolish_town_on(city.net->rules) && detect_neutral(city, scratch, state, at, out)) {
        return;
    }
    if (!town || code == kReplaceOwn) {
        // A building of the player's kinds that is not the player's: the remove click's own refusal (13ea).
        BuildingRequest any;
        const bool building = building_at(city, at.x, at.y, out.level, any);
        refuse(building ? kNotFound : kWrongBuilding, building_message(building ? kNotFound : kWrongBuilding));
        return;
    }
    out.target = DemolishTarget::town;
    out.cells = town->cells.empty() ? std::vector<Cell>{at} : town->cells;  // a multi-cell one whole (#22)
    if (code == kReplaceTrack) {
        refuse(kReplaceTrack, kMsgNotBuildable);
        return;
    }
    out.bought = std::move(*town);
    out.total = wrap_add(out.bought.purchase, out.bought.removal);
}

}  // namespace

DemolishResult demolish_target(const City& city, const GameState& state, int x, int ys, int view_level) {
    City copy = city;  // the validation's building_tool takes the city mutable; nothing of the map is written
    copy.rng = nullptr;
    DemolishResult out;
    demolish_detect(copy, state, x, ys, view_level, out);
    return out;
}

DemolishResult building_demolish(City& city, GameState& state, int x, int ys, int view_level, bool free) {
    OA4_LOG_SCOPE("building_demolish", "at=({}, {}) view={} free={} cash={}", x, ys, view_level, free, state.cash);
    DemolishResult out;
    demolish_detect(city, state, x, ys, view_level, out);
    if (out.target == DemolishTarget::own) {
        out.remove = building_tool(city, state, out.request, free, true);
        out.code = out.remove.code;
        out.message = out.remove.message;
        out.refused_cash = out.remove.refused_cash;
        out.total = out.remove.build + out.remove.land;
        out.booked = out.remove.booked;
        OA4_LOG_DEBUG("city", "demolish: own tool {} variant {} at ({}, {}) L{}: code {}, price {}, booked {}",
                      out.request.tool, out.request.variant, out.remove.x, out.remove.y, out.remove.level, out.code,
                      out.total, out.booked);
        return out;
    }
    if (!out.ok()) {
        OA4_LOG_DEBUG("city", "demolish at ({}, {}) L{}: refused with {} ({:#x}, {:#x})", x, ys + 2 * out.level,
                      out.level, out.code, out.message.a, out.message.b);
        return out;
    }
    if (out.target == DemolishTarget::neutral) {
        if (!free && !transport::can_afford(state, out.total)) {
            out.refused_cash = true;
            OA4_LOG_DEBUG("city", "demolish: town cell {:#04x} at ({}, {}) L{} costs {}, cash {}: refused",
                          out.bought.sprite, out.bought.x, out.bought.y, out.level, out.total, state.cash);
            return out;
        }
        if (!free) {
            // The land as the land tool books it, the removal as the remove click (book_expense(2), 3.8.5d).
            book_land(state, out.land);
            if (out.bought.removal != 0) {
                economy::book_expense(state, Category::subsidiaries, out.bought.removal);
            }
            out.booked = out.total;
            city.state.demolish_town_used = true;
        }
        // The town's figures follow from the map like after town growth's own removals (city-and-market.md 1.9: the
        // hourly block and land-class updates read the cells).
        clear_neutral(city.net->map, out.bought);
        OA4_LOG_INFO("city",
                     "demolish: town cell {:#04x} at ({}, {}) L{} ({} cells) removed: land {}, removal {}, booked {}",
                     out.bought.sprite, out.bought.x, out.bought.y, out.level, out.bought.cells.size(), out.land,
                     out.bought.removal, out.booked);
        return out;
    }
    if (!free && !transport::can_afford(state, out.total)) {
        out.refused_cash = true;
        OA4_LOG_DEBUG("city", "demolish: town building {:#04x} at ({}, {}) L{} costs {}, cash {}: refused",
                      out.bought.sprite, out.bought.x, out.bought.y, out.level, out.total, state.cash);
        return out;
    }
    if (!free) {
        book_bought(state, {out.bought});
        out.booked = out.total;
        city.state.demolish_used = true;
    }
    clear_bought(city.net->map, {out.bought});
    OA4_LOG_INFO("city", "demolish: town building {:#04x} at ({}, {}) L{} bought ({}) and removed ({}), booked {}",
                 out.bought.sprite, out.bought.x, out.bought.y, out.level, out.bought.purchase, out.bought.removal,
                 out.booked);
    return out;
}

void clear_bought(MapLayers& map, const std::vector<ReplacedBuilding>& replaced) {
    for (const ReplacedBuilding& b : replaced) {
        const std::vector<Cell> one{{.x = b.x, .y = b.y}};
        for (const Cell c : b.cells.empty() ? one : b.cells) {
            if (!MapLayers::inside(c.x, c.y)) {
                OA4_LOG_WARN("city", "build over: bought cell ({}, {}) outside the map skipped", c.x, c.y);
                continue;
            }
            if (tower_sprite(b.sprite)) {
                map.ma[MapLayers::index(c.x, c.y)] = 0;  // a tower loses its storeys
            }
            set_sprite(map, c.x, c.y, b.level, kOwnLand);
        }
    }
}

void book_bought(GameState& state, const std::vector<ReplacedBuilding>& replaced) {
    // Booked like the original's own steps: the purchase (commission to fees, the rest as subsidiary expense, like
    // 5388:167a), then the removal (book_expense(2), 3.8.5d).
    std::int32_t removal = 0;
    for (const ReplacedBuilding& b : replaced) {
        state.expense_fees = economy::money_add(state, state.expense_fees, b.commission);
        state.cash = economy::cash_plain(state, -static_cast<std::int64_t>(b.commission));
        economy::book_expense(state, Category::subsidiaries, wrap_sub(b.purchase, b.commission));
        removal = wrap_add(removal, b.removal);
    }
    economy::book_expense(state, Category::subsidiaries, removal);
}

LineBuyOut project_line_buy_out(const City& city, const GameState& state, int flag, int px, int py) {
    LineBuyOut out;
    // Sums in 64 bits, kept in 0..INT32_MAX (issue #79): a long line of towers must not wrap into a credit, and no
    // part may be negative (ACCEPT books the parts one by one, they must add up to `total`).
    const auto sum = [](std::int32_t a, std::int64_t b) { return capped_price(static_cast<std::int64_t>(a) + b); };
    const MapLayers& map = city.net->map;
    for (const Cell c : transport::project_cells(city.net->tables, flag, px, py)) {
        const int level = map.ground_level(c.x, c.y);  // the level the terrain class reads (super-projects.md 4.3)
        const std::uint8_t s = sprite(city, c, level);
        if (!replaceable_sprite(s)) {
            continue;  // ground, houses, water, stations, multi-cell buildings: the level rule decides
        }
        if (const int code = replace_refusal(city, c, level, s); code != 0) {
            OA4_LOG_TRACE("city", "sp build over: ({}, {}) L{} sprite {:#04x} stays ({})", c.x, c.y, level, s, code);
            continue;  // protected: it blocks as in the original
        }
        ReplacedBuilding b = price_replaced(city, state, c, level, s);
        b.purchase = capped_price(b.purchase);
        b.commission = std::clamp(b.commission, 0, b.purchase);
        b.removal = capped_price(b.removal);
        out.purchase = sum(out.purchase, b.purchase);
        out.removal = sum(out.removal, b.removal);
        out.replaced.push_back(b);
    }
    out.buildings = sum(out.purchase, out.removal);
    out.land = project_line_land(city, state, flag, px, py);
    out.total = sum(out.buildings, out.land.price);
    OA4_LOG_TRACE("city",
                  "sp build over: flag {} P ({}, {}): {} building(s), purchase {}, removal {}; {} land cell(s), {}",
                  flag, px, py, out.replaced.size(), out.purchase, out.removal, out.land.cells.size(), out.land.price);
    return out;
}

LineLand project_line_land(const City& city, const GameState& state, int flag, int px, int py) {
    LineLand out;
    const MapLayers& map = city.net->map;
    std::vector<Cell> cells;
    for (const Cell c : transport::project_cells(city.net->tables, flag, px, py)) {
        const int l = map.ground_level(c.x, c.y);
        const std::uint8_t s = sprite(city, c, l);
        // The land tool's buying test (3.8.5f) with the view of the surface; houses and track are not empty cells.
        if (transport::cell_free(*city.net, c.x, c.y, l, 1, 1, 0U, 3) == 0 || s == kNoSprite || s == kOwnLand ||
            s == kHouses || s == kSmallHouses || track(city, c, l) != kNoSprite) {
            continue;
        }
        cells.push_back(c);
        out.cells.push_back({.x = c.x, .y = c.y, .level = l});
    }
    // Nothing to buy: no price and no filter call. Issue #79: never negative and never wrapped (the land joins
    // LineBuyOut::total with capped adds).
    out.price = land_drag_price(city, state, cells, out.cells.empty() ? 0 : out.cells.front().level);
    return out;
}

void claim_land(MapLayers& map, const std::vector<LandCell>& cells) {
    for (const LandCell& c : cells) {
        if (!MapLayers::inside(c.x, c.y)) {
            OA4_LOG_WARN("city", "sp build over: land cell ({}, {}) outside the map skipped", c.x, c.y);
            continue;
        }
        set_sprite(map, c.x, c.y, c.level, kOwnLand);
    }
}

void book_land(GameState& state, std::int32_t price) {
    state.cash = economy::cash_plain(state, -static_cast<std::int64_t>(price));
    state.land = economy::money_add(state, state.land, price);
}

void apply_buy_out(MapLayers& map, const LineBuyOut& buy) {
    clear_bought(map, buy.replaced);
    claim_land(map, buy.land.cells);
}

namespace {

// A purchased cell's price with tweak.land_content_surcharge (#190, Modern only): fields and town houses cost more.
std::int32_t with_content_surcharge(const City& city, std::uint8_t sprite, std::int32_t price) {
    const RuleOptions& rules = city.net->rules;
    if (!rules.tweak.land_content_surcharge || !rules.modern_construction) {
        return price;
    }
    std::int32_t percent = 0;
    if (sprite == kField) {
        percent = rules.tweak.land_field_surcharge;
    } else if (sprite == kHouses || sprite == kSmallHouses) {
        percent = rules.tweak.land_house_surcharge;
    }
    return price + static_cast<std::int32_t>(static_cast<std::int64_t>(price) * percent / 100);
}

}  // namespace

std::optional<std::int32_t> land_hover_price(const City& city, int x, int ys, int view_level) {
    const int l = ground_pick_land(city, x, ys, view_level);
    if (l < 0) {
        return std::nullopt;
    }
    const int y = ys + 2 * l;
    // #189: a road shows "-" in the original although the click buys it (cell_free(.., 0) there lets the piece pass).
    if (transport::cell_free(*city.net, x, y, l, 1, 1, kHoverCellTest, view_level) == 0) {
        return std::nullopt;
    }
    return 4 * transport::land_price(*city.net, x, y, 1, 1);
}

LandResult land_tool(City& city, GameState& state, const LandRequest& req, bool free, bool apply) {
    LandResult out;
    out.level = ground_pick_land(city, req.x0, req.ys0, req.view_level);
    if (out.level < 0) {
        out.message = kMsgNoGround;
        return out;
    }
    const int l = out.level;
    const auto diag = [](int x, int y) { return std::pair{x + y - y / 2, y - (x + y - y / 2)}; };
    const auto [u0, v0] = diag(req.x0, req.ys0 + 2 * l);
    const auto [u1, v1] = diag(req.x1, req.ys1 + 2 * l);
    const auto walk = [&](bool write) {
        int n = 0;
        std::int32_t sum = 0;
        for (int u = std::min(u0, u1); u <= std::max(u0, u1); ++u) {
            for (int v = std::min(v0, v1); v <= std::max(v0, v1); ++v) {
                const int y = u + v;
                const Cell c{.x = u - (y - y / 2), .y = y};
                const std::uint8_t s = sprite(city, c, l);
                if (!req.sell) {
                    if (transport::cell_free(*city.net, c.x, c.y, l, 1, 1, 0U, req.view_level) == 0 || s == kNoSprite ||
                        s == kOwnLand) {
                        continue;
                    }
                    ++n;
                    if (track(city, c, l) == kNoSprite) {
                        sum += with_content_surcharge(city, s, 2 * transport::land_price(*city.net, c.x, c.y, 1, 1));
                    }
                    if (write) {
                        set_sprite(city.net->map, c.x, c.y, l, kOwnLand);
                    }
                } else {
                    if (s != kOwnLand || track(city, c, l) != kNoSprite) {
                        continue;
                    }
                    ++n;
                    sum += 2 * transport::land_price(*city.net, c.x, c.y, 1, 1);
                    if (write) {
                        set_sprite(city.net->map, c.x, c.y, l, l < 3 ? kSoil : std::uint8_t{0});
                    }
                }
            }
        }
        if (sum <= 0 && n > 0) {
            sum = 100;
        }
        out.cells = n;
        // 2282:291a: x 5 / 4; x 5 / 6 and x 5 / 10 in the US and floppy builds (#274).
        return static_cast<std::int32_t>(static_cast<std::int64_t>(sum) * 5 / money_divisor(city.net->rules.params));
    };
    const std::int32_t vanilla = walk(false);  // sets out.cells
    out.price = transport::filtered_price(*city.net, state, kLandTool, out.cells, out.level, req.sell, vanilla);
    if (!apply) {
        return out;
    }
    if (!req.sell && !free && !transport::can_afford(state, out.price)) {
        out.refused_cash = true;
        return out;
    }
    if (!free) {
        if (!req.sell) {
            state.cash = economy::cash_plain(state, -static_cast<std::int64_t>(out.price));
            state.land = economy::money_add(state, state.land, out.price);
            out.booked = -out.price;
        } else {
            state.cash = economy::cash_plain(state, out.price);
            if (out.price < state.land / 10 * 8) {
                state.land -= out.price;
            } else {
                state.land /= 8;
            }
            out.booked = out.price;
        }
    }
    walk(true);
    OA4_LOG_DEBUG("city", "land tool {} ({}, {})-({}, {}) L{}: {} cells, price {}", req.sell ? "sell" : "buy", req.x0,
                  req.ys0, req.x1, req.ys1, l, out.cells, out.price);
    return out;
}

LandOverview land_overview(const City& city) {
    // One routine in the original (1177:3630) for both windows: the counts of the Filialen LAND panel.
    const std::array<std::int32_t, 4> n = land_counts(city);
    return {.own = n[0], .open = n[1], .hills = n[2], .farmland = n[3]};
}

// --- remake extra: reserve buildings (transport.md 3.8.5i; issue #230) ---

bool reserved(const City& city, int x, int y) {
    const auto& list = city.state.reservations;
    return std::ranges::any_of(list, [&](const Reservation& r) {
        return std::ranges::any_of(r.cells, [&](Cell c) { return c.x == x && c.y == y; });
    });
}

int find_reservation(const City& city, int x, int ys) {
    const auto& list = city.state.reservations;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const int y = ys + 2 * list[i].level;
        if (std::ranges::any_of(list[i].cells, [&](Cell c) { return c.x == x && c.y == y; })) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool unreserve_at(City& city, int x, int ys) {
    const int i = find_reservation(city, x, ys);
    if (i < 0) {
        return false;
    }
    OA4_LOG_INFO("city", "reservation of tool {} variant {} at ({}, {}) L{} removed",
                 city.state.reservations[static_cast<std::size_t>(i)].tool,
                 city.state.reservations[static_cast<std::size_t>(i)].variant, x, ys,
                 city.state.reservations[static_cast<std::size_t>(i)].level);
    city.state.reservations.erase(city.state.reservations.begin() + i);
    return true;
}

BuildingResult reserve_building(City& city, GameState& state, const BuildingRequest& req, bool apply) {
    BuildingResult out;
    const BuildingKind kind = building_kind(city, req.tool, req.variant, req.group);
    out.id = kind.id;
    out.cls = kind.cls;
    const auto refuse = [&out](int code) {
        out.code = code;
        out.message = building_message(code);
        return out;
    };
    if (kind.cls == BuildingClass::none) {
        return refuse(kWrongBuilding);
    }
    if (req.remove || (kind.cls != BuildingClass::footprint && kind.cls != BuildingClass::single &&
                       kind.cls != BuildingClass::tower && kind.cls != BuildingClass::pieces)) {
        return refuse(kReserveClass);  // ski slopes, water projects and ports are not reserved
    }
    // The validation of the real click on copies: the same level pick, area and refusals, no cash, nothing built.
    City probe = city;
    GameState scratch = state;
    BuildingResult checked = building_tool(probe, scratch, req, true, false);
    if (!checked.valid) {
        return checked;
    }
    out = checked;
    const std::vector<Cell> cells = area_cells(city, kind, {.x = out.x, .y = out.y});
    if (overlapping_reservation(city, cells, out.level) >= 0) {
        return refuse(kReservedSite);
    }
    for (const Cell c : cells) {
        if (!MapLayers::inside(c.x, c.y) || sprite(city, c, out.level) != kOwnLand) {
            return refuse(kReserveNotOwned);
        }
    }
    out.build = 0;
    out.land = 0;
    out.materials = 0;
    out.booked = 0;
    if (apply) {
        city.state.reservations.push_back({.tool = req.tool,
                                           .variant = req.variant,
                                           .group = req.group,
                                           .storeys = req.storeys,
                                           .x = req.x,
                                           .ys = req.ys,
                                           .view_level = req.view_level,
                                           .level = out.level,
                                           .cells = cells});
        city.state.reservations_used = true;
        OA4_LOG_INFO("city", "reserved tool {} variant {} id {:#04x} at ({}, {}) L{}: {} cells", req.tool, req.variant,
                     out.id, out.x, out.y, out.level, cells.size());
    }
    return out;
}

void sketch_reservations(City& city, GameState& state) {
    const std::vector<Reservation> list = city.state.reservations;
    city.state.reservations.clear();  // each one is validated and built as if it stood alone
    for (const Reservation& r : list) {
        const BuildingRequest req{.tool = r.tool,
                                  .variant = r.variant,
                                  .group = r.group,
                                  .storeys = r.storeys,
                                  .remove = false,
                                  .x = r.x,
                                  .ys = r.ys,
                                  .view_level = r.view_level};
        const BuildingResult b = building_tool(city, state, req, true, true);
        if (!b.ok()) {
            OA4_LOG_DEBUG("city", "reservation sketch of tool {} at ({}, {}) refused with {}", r.tool, r.x, r.ys,
                          b.code);
        }
    }
    city.state.reservations = list;
}

}  // namespace oa4::sim::city
