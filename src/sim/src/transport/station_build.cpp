// The station / bus-stop tool, station records and the map rebuild of a station stage (docs/spec/transport.md
// 3.8.4-3.8.4b).
#include <algorithm>
#include <array>
#include <string>

#include "build_detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/super_project.hpp"

namespace oa4::sim::transport {
namespace {

// Station tables (3.8.4a, verified: oracle). Byte arrays: 0x47C2 / 0x47C6 [o], 0x47E2 [T], 0x486A [stage]. Word
// arrays (the code reads 16 bits at base + 2 i): 0x47CA [0..7] (rail straights [o], road straights [4 + o]; the tool
// indexes it with 6a1a:5D56 x 4 + o, 5D56 = 0 for tool 3), 0x47DA [o], 0x482A / 0x483A / 0x484A / 0x485A [T],
// 0x4872 / 0x4880 [stage] (low byte used).
constexpr std::uint32_t kTrackDir = 0x47C2;      // c per orientation (1, 7, 3, 5), bytes
constexpr std::uint32_t kRowDir = 0x47C6;        // a per orientation (3, 5, 5, 3), bytes
constexpr std::uint32_t kStraight = 0x47CA;      // straight rail along a per orientation (0x43 / 0x41), words
constexpr std::uint32_t kMonoStraight = 0x47DA;  // straight monorail along a per orientation (0x63 / 0x61), words
constexpr std::uint32_t kStopSprite = 0x47E2;    // bus-stop sprite per type (0xD8..0xDF), bytes
constexpr std::uint32_t kTemplates = 0x47EE;     // 5-sprite rows
constexpr std::uint32_t kRowDirByType = 0x482A;  // a per type, words
constexpr std::uint32_t kPlatformRow = 0x483A;   // platform template index per type, words
constexpr std::uint32_t kTrackRow = 0x484A;      // track template index per type, words
constexpr std::uint32_t kEntrance = 0x485A;      // entrance cell + 1 per type, words
constexpr std::uint32_t kRemoveMask = 0x486A;    // rows removed per stage, bytes
constexpr std::uint32_t kStageA = 0x4872;        // AS+0x3A per stage, words
constexpr std::uint32_t kStageB = 0x4880;        // AS+0x3B per stage, words
constexpr std::size_t kNameOffset = 0x10;
constexpr std::size_t kNameBytes = 16;
constexpr int kStationTool = 3;
constexpr int kBusStopTool = 8;

std::uint32_t word_at(std::uint32_t base, int i) {
    return base + 2U * static_cast<std::uint32_t>(i);
}

// The area (w, h) the station / bus-stop tool and the station window use for land_price and the catalogue test
// (3c1f:0295, 3c1f:0f8a): (5, 1) when ((variant mod 4) + 1) & 2 is 0, i.e. orientations 0 and 3, else (1, 5).
struct Area {
    int w;
    int h;
};
Area tool_area(int variant) noexcept {
    const int o = variant % 4;  // C remainder: a negative variant keeps its sign, as the original's idiv
    return ((o + 1) & 2) == 0 ? Area{.w = 5, .h = 1} : Area{.w = 1, .h = 5};
}

struct Geometry {
    int type = 0;
    int o = 0;
    int a = 0;  // row direction
    int c = 0;  // track direction
    int level = 0;
    Cell anchor{};
};

Cell step(const Network& net, Cell p, int d, int count) {
    const int dir = count < 0 ? (d + 4) & 7 : d & 7;
    for (int k = 0; k < (count < 0 ? -count : count); ++k) {
        p = neighbour(net.tables, p.x, p.y, dir);
    }
    return p;
}

Geometry station_geometry(const Network& net, std::size_t st) {
    Geometry g;
    const std::uint8_t kind = net.stations.byte(st, kStopKind);
    g.type = kind >> 4U;
    g.o = g.type & 3;
    g.c = kind & 0x0F;
    g.a = net.tables.i16(word_at(kRowDirByType, g.type));
    g.level = net.stations.level(st);
    g.anchor = {.x = net.stations.x(st), .y = net.stations.y(st)};
    return g;
}

// Cell j (0..4) of row r (0..7): anchor + r c + (j - 2) a.
Cell row_cell(const Network& net, const Geometry& g, int r, int j) {
    return step(net, step(net, g.anchor, g.c, r), g.a, j - 2);
}

std::uint16_t platform_word(const Network& net, std::size_t st) {
    return static_cast<std::uint16_t>(net.stations.byte(st, kStationTrack) |
                                      (net.stations.byte(st, kStationTrack + 1) << 8U));
}
void set_platform_word(Network& net, std::size_t st, std::uint16_t p) {
    net.stations.set_byte(st, kStationTrack, static_cast<std::uint8_t>(p & 0xFFU));
    net.stations.set_byte(st, kStationTrack + 1, static_cast<std::uint8_t>(p >> 8U));
}
int field(std::uint16_t p, int r) {
    return r < 1 ? 1 : (p >> (2U * static_cast<unsigned>(r - 1))) & 3;
}

// Remake rule of the Modern run (#141; RuleOptions::modern_construction): a stage that adds rows (3: rows 2..4, 4: rows
// 5..7; the country station's expansion of #220: rows 2..3) is refused when one of their cells lies off the map or
// over water (the sprite on level 3 is water, or the terrain class of the cell's ground is water, super-projects.md
// 4.3). The original tests neither: it builds the rows over the sea on no supports and writes off-map cells into the
// aliased layers (verified: oracle, 2026-12-07).
bool new_rows_unsuitable(const Network& net, const Geometry& g, int stage, bool country) {
    if (stage != 3 && stage != 4) {
        return false;
    }
    const int first = stage == 3 ? 2 : 5;
    const int last = country ? 3 : first + 2;
    for (int r = first; r <= last; ++r) {
        for (int j = 0; j < 5; ++j) {
            const Cell c = row_cell(net, g, r, j);
            if (!MapLayers::inside(c.x, c.y)) {
                OA4_LOG_DEBUG("transport", "station stage {}: row {} cell ({}, {}) is off the map", stage, r, c.x, c.y);
                return true;
            }
            const std::uint8_t s3 = net.map.cell_sprite(c.x, c.y, 3);
            if (s3 == 0x34 || s3 == 0x35 || project_terrain_class(net, c.x, c.y) == 0) {
                OA4_LOG_DEBUG("transport", "station stage {}: row {} cell ({}, {}) is over water", stage, r, c.x, c.y);
                return true;
            }
        }
    }
    return false;
}

void set_db(Network& net, int x, int y, int level, std::uint8_t sprite) {
    (void)net.map.set_cell_sprite(x, y, level, sprite);
}

// The shaft of a station below ground (3c1f:1c3e), only for L <= 2. The ground level gets the entrance 0x1E even when
// it is L itself (a stair sprite at the ground level is replaced; verified: oracle).
void shaft(Network& net, int x, int y, int level, bool remove) {
    if (level > 2 || !MapLayers::inside(x, y)) {
        return;
    }
    const int g = net.map.ground_level(x, y);
    if (!remove) {
        const std::uint8_t s = net.map.cell_sprite(x, y, level);
        if (!((s >= 0xCC && s <= 0xCF) || (s >= 0xDC && s <= 0xDF))) {
            return;
        }
        for (int l = level; l < g; ++l) {
            const std::uint8_t here = net.map.cell_sprite(x, y, l);
            if (here == kNoSprite || here == 0x36) {
                set_db(net, x, y, l, 0x1F);
            }
        }
        set_db(net, x, y, g, 0x1E);
        return;
    }
    for (int l = level; l < g; ++l) {
        if (net.map.cell_sprite(x, y, l) == 0x1F) {
            set_db(net, x, y, l, l < 3 ? 0x36 : kNoSprite);
        }
    }
    if (net.map.cell_sprite(x, y, g) == 0x1E) {
        set_db(net, x, y, g, 1);
    }
}

// Support piece of a building / platform sprite through the pseudo tool (3.8.4a).
int station_support(std::uint8_t s) noexcept {
    if (s >= 0xCC && s <= 0xCF) {
        return 0x28 + (s - 0xCC);
    }
    return (s & 1U) != 0 ? 0x2C : 0x2D;
}

// Cell stamping 3c1f:12a6.
void stamp_cell(Network& net, Cell cell, int level, std::uint8_t s, int f, bool remove) {
    if (!MapLayers::inside(cell.x, cell.y)) {
        OA4_LOG_WARN("transport", "station stamp: cell ({}, {}) outside the map; skipped", cell.x, cell.y);
        return;
    }
    const std::uint8_t ground_db = net.map.ground_level(cell.x, cell.y) >= level ? 1 : kNoSprite;
    if (s < 0xC0) {
        const auto piece = static_cast<std::uint8_t>(remove ? s - 0x3F : s + (f & 1));
        (void)net.map.set_track_sprite(cell.x, cell.y, level, piece);
        set_db(net, cell.x, cell.y, level, ground_db);
        if (!remove) {
            (void)detail::supports(net, detail::Builder::rail, 0x3F, cell.x, cell.y, level, false, 0);
        }
    } else if (!remove) {
        int s2 = s;
        if ((f & 1) != 0) {
            s2 -= 2;
        } else if ((f & 2) != 0) {
            s2 += 2;
        }
        const auto sprite = static_cast<std::uint8_t>(s2);
        if (net.map.cell_sprite(cell.x, cell.y, level) != sprite) {
            set_db(net, cell.x, cell.y, level, sprite);
            // The pseudo tool comes from the template sprite, before the entrance / end adjustment.
            (void)detail::supports(net, detail::Builder::station, station_support(s), cell.x, cell.y, level, false, 0);
        }
    } else {
        set_db(net, cell.x, cell.y, level, ground_db);
        (void)detail::supports(net, detail::Builder::station, station_support(s), cell.x, cell.y, level, true, 0);
    }
    shaft(net, cell.x, cell.y, level, remove);
}

// Whether stamping track row r leaves its S-Bahn (monorail) cells alone. The original: row 7 when building (3.8.4a
// step 2); a removed row's S-Bahn track becomes plain rail (verified: oracle, #203). Modern (#199, #203): every track
// row, building and removing, so an S-Bahn line through a station survives EXPAND, REDUCE and the station's removal
// (a Classic game never has S-Bahn track in rows 1..5).
bool keep_monorail(const Network& net, int r, bool remove) noexcept {
    if (r < 1 || r % 3 == 0) {
        return false;  // building and platform rows hold no track
    }
    return net.rules.modern_construction || (r == 7 && !remove);
}

// Whether a track row of a station may hold the S-Bahn straight before it is built (EXPAND, the new station's row 1):
// the original allows it in row 7 only; Modern (#203) in every track row.
bool monorail_row_ok(const Network& net, int r) noexcept {
    return r == 7 || net.rules.modern_construction;
}

// Row stamping 3c1f:14f4 with template `tpl`; `p` is the platform word after the stage.
void stamp_row(Network& net, const Geometry& g, int r, int tpl, bool remove, std::uint16_t p) {
    int f_row = 0;
    if (r <= 3 && (p & 0x30U) != 0) {
        f_row = 1;
    } else if (r >= 4 && r <= 6 && (p & 0xC00U) != 0) {
        f_row = 1;
    }
    const int entrance = net.tables.i16(word_at(kEntrance, g.type)) * f_row - 1;
    for (int j = 0; j < 5; ++j) {
        const Cell cell = row_cell(net, g, r, j);
        if (keep_monorail(net, r, remove) &&
            net.tables.track_kind(net.map.track_sprite(cell.x, cell.y, g.level)) == kKindMonorail) {
            continue;  // row 7 leaves monorail cells alone (Modern: see keep_monorail)
        }
        int f = 0;
        if (j == entrance) {
            f = 1;
        } else if (j == 0 || j == 4) {
            bool high = g.level < 3;
            for (int l = g.level + 1; l < kDrLevels && !high; ++l) {  // levels L + 1 .. 11
                const std::uint8_t s = net.map.cell_sprite(cell.x, cell.y, l);
                high = s >= 0xC0 && s <= 0xD8;
            }
            f = high ? 2 : 0;
        }
        const std::uint8_t s = net.tables.u8(kTemplates + static_cast<std::uint32_t>(5 * tpl + j));
        stamp_cell(net, cell, g.level, s, f, remove);
    }
}

// Map rebuild 3c1f:15ae with apply: 0 done, -1 rows not free, -2 level. `country` (#220, 3.8.4e): the new rows of a
// small station's one expansion are rows 2..3 only (the original's stage 3 also tests its outer track row 4).
int rebuild(Network& net, std::size_t st, unsigned mask, int view_level, bool country = false) {
    const Geometry g = station_geometry(net, st);
    const std::uint16_t p = platform_word(net, st);
    const bool long_rows = g.o == 0 || g.o == 3;
    const int w = long_rows ? 1 : 5;
    const int h = long_rows ? 5 : 1;
    const auto straight = net.tables.u16(word_at(kStraight, g.o));
    const auto mono = net.tables.u16(word_at(kMonoStraight, g.o));
    if (mask == 0) {
        // All rows are tested (no early exit); the level test runs last and its -2 wins over a row's -1.
        int result = 0;
        int first = 0;
        int last = 1;
        if ((p & 0xC00U) != 0) {
            first = 5;
            last = 7;
        } else if ((p & 0x30U) != 0) {
            first = 2;
            last = country ? 3 : 4;
        }
        for (int r = first; r <= last; ++r) {
            const Cell start = row_cell(net, g, r, 0);
            if (cell_free(net, start.x, start.y, g.level, w, h, r % 3 == 0 ? 1U : 0U, view_level) == 0) {
                result = -1;
            }
            if (r % 3 != 0) {
                for (int j = 0; j < 5; ++j) {
                    const Cell c = row_cell(net, g, r, j);
                    const std::uint8_t t = net.map.track_sprite(c.x, c.y, g.level);
                    // Row 7 also accepts the S-Bahn straight; Modern every track row (#203).
                    if (t != kNoSprite && t != straight && !(monorail_row_ok(net, r) && t == mono)) {
                        result = -1;
                    }
                }
            }
        }
        const Cell row0 = row_cell(net, g, 0, 0);
        if (g.type < 4 && net.map.ground_level(row0.x, row0.y) != g.level) {
            result = -2;
        }
        if (result != 0) {
            return result;
        }
    }
    const int track_tpl = net.tables.i16(word_at(kTrackRow, g.type));
    const int platform_tpl = net.tables.i16(word_at(kPlatformRow, g.type));
    stamp_row(net, g, 0, g.type, (mask & 1U) != 0, p);
    stamp_row(net, g, 1, track_tpl, (mask & 2U) != 0, p);
    for (int r = 2; r <= 7; ++r) {
        const bool platform_row = r == 3 || r == 6;
        if ((mask & (1U << static_cast<unsigned>(r))) != 0) {
            stamp_row(net, g, r, platform_row ? platform_tpl : track_tpl, true, p);
            continue;
        }
        const int fr = field(p, r);
        if (fr == 0) {
            break;
        }
        if (fr == 1) {
            stamp_row(net, g, r, track_tpl, false, p);
        } else if (fr == 3) {
            stamp_row(net, g, r, platform_tpl, false, p);
        }
    }
    return 0;
}

StopTable& table_of(Network& net, bool bus) {
    return bus ? net.bus_stops : net.stations;
}

int find_record(const StopTable& t, int x, int y, int level) {
    for (std::size_t i = 0; i < t.count() && t.active(i); ++i) {
        if (t.x(i) == x && t.y(i) == y && t.level(i) == level) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string record_name(const StopTable& t, std::size_t i) {
    std::string name;
    for (std::size_t k = 0; k < kNameBytes; ++k) {
        const std::uint8_t ch = t.byte(i, kNameOffset + k);
        if (ch == 0) {
            break;
        }
        name.push_back(static_cast<char>(ch));
    }
    return name;
}

// Record creation (1f6e:16bc AS, 1f6e:1802 SB): index, -2 key exists, -1 table full.
int create_record(Network& net, bool bus, Cell anchor, int level, int type, int c) {
    StopTable& t = table_of(net, bus);
    if (find_record(t, anchor.x, anchor.y, level) >= 0) {
        return -2;
    }
    std::size_t i = 0;
    while (i < t.count() && t.active(i)) {
        ++i;
    }
    if (i == t.count()) {
        return -1;
    }
    const std::string& tpl = bus ? net.tables.stop_name_template : net.tables.station_name_template;
    std::string name;
    for (int n = 1; n < 100; ++n) {
        name = tpl;
        if (name.size() >= 11) {
            name[9] = static_cast<char>(name[9] + n / 10);
            name[10] = static_cast<char>(name[10] + n % 10);
        }
        bool used = false;
        for (std::size_t k = 0; k < t.count() && t.active(k) && !used; ++k) {
            used = record_name(t, k) == name;
        }
        if (!used) {
            break;
        }
    }
    t.set_byte(i, kStopX, static_cast<std::uint8_t>(anchor.x));
    t.set_byte(i, kStopY, static_cast<std::uint8_t>(anchor.y));
    t.set_byte(i, kStopLevel, static_cast<std::uint8_t>(level));
    t.set_byte(i, kStopKind, static_cast<std::uint8_t>((type << 4) + c));
    for (std::size_t off = 0x04; off <= 0x0F; ++off) {
        t.set_byte(i, off, 0);
    }
    const std::size_t len = std::min(name.size(), kNameBytes - 1);
    for (std::size_t k = 0; k < len; ++k) {
        t.set_byte(i, kNameOffset + k, static_cast<std::uint8_t>(name[k]));
    }
    t.set_byte(i, kNameOffset + len, 0);
    for (std::size_t off = 0x22; off <= 0x29; ++off) {
        t.set_byte(i, off, 0);
    }
    const std::size_t nibbles = bus ? 10 : 16;
    for (std::size_t k = 0; k < nibbles; ++k) {
        t.set_byte(i, kStopNibbles + k, 0xEE);
    }
    if (!bus) {
        net.freight.station_created(i);  // remake per-stop freight settings (#200) start at the automatic rule
    } else {
        net.extra_buses.stop_created(i);  // buses 21..30 (#377): their fields start like the record's (one hour)
    }
    return static_cast<int>(i);
}

// Record delete (1f6e:194a AS, 1f6e:19cc SB): shift the following records down, zero the last one.
void delete_record(Network& net, bool bus, std::size_t i) {
    StopTable& t = table_of(net, bus);
    std::size_t last = i;
    while (last + 1 < t.count() && t.active(last + 1)) {
        ++last;
    }
    auto raw = t.raw();
    const std::size_t stride = t.stride();
    std::copy(raw.begin() + static_cast<std::ptrdiff_t>((i + 1) * stride),
              raw.begin() + static_cast<std::ptrdiff_t>((last + 1) * stride),
              raw.begin() + static_cast<std::ptrdiff_t>(i * stride));
    std::fill_n(raw.begin() + static_cast<std::ptrdiff_t>(last * stride), stride, std::uint8_t{0});
    if (!bus) {
        net.freight.station_deleted(i);  // the per-stop freight settings (#200) follow their records
    } else {
        net.extra_buses.stop_deleted(i, last);  // so do the fields of buses 21..30 (#377)
    }
}

int track_level(const Network& net, Cell screen, int view_level) {
    return detail::top_track_level(net, screen.x, screen.y, view_level);
}

// The top occupied level of (x, ys + 2l) (1f6e:05ec): track, DB sprite or inside the terrain, from min(view level, 15)
// down. Quirk: "inside the terrain" compares with the ground level of the screen cell (x, ys) itself, not of the map
// cell (x, ys + 2l) whose piece and sprite are tested (verified: oracle).
int top_level(const Network& net, Cell screen, int view_level) {
    const int screen_ground = net.map.ground_level(screen.x, screen.y);
    for (int l = std::min(view_level, kDbLevels - 1); l >= 0; --l) {
        const int y = screen.y + 2 * l;
        if (!MapLayers::inside(screen.x, y)) {
            continue;
        }
        if (net.map.track_sprite(screen.x, y, l) != kNoSprite || net.map.cell_sprite(screen.x, y, l) != kNoSprite ||
            l < screen_ground) {
            return l;
        }
    }
    return -1;
}

// 2142:135e(w, h): used cell types 1..511 + w x h > 511 (w x h is always 5 here; never with the unlimited catalogue).
bool catalogue_nearly_full(const Network& net, Area area) {
    return net.map.catalogue_nearly_full(area.w, area.h);
}

}  // namespace

std::vector<MirroredStationCell> country_station_mirror(const Network& net) {
    std::vector<MirroredStationCell> out;
    if (!net.rules.tweak.larger_country_station) {
        return out;
    }
    for (std::size_t st = 0; st < net.stations.count(); ++st) {
        if (!country_station_rule(net, st) || platform_word(net, st) != kCountryExpanded) {
            continue;
        }
        const Geometry g = station_geometry(net, st);
        // The opposite orientation has the same row direction and the opposite track direction (0 <-> 3, 1 <-> 2).
        const int other = (g.type & 4) | (3 - g.o);
        const auto tpl = [&net](int type, int j) {
            return static_cast<int>(net.tables.u8(kTemplates + static_cast<std::uint32_t>(5 * type + j)));
        };
        // #374: the entrance column (the original's footbridge over all rows) is drawn as the plain small station
        // draws it: track pieces 0x81 / 0x83 -> 0x80 / 0x82, platform 0xD0 / 0xD1 (rows 0 and 3; #391: row 0 showed the
        // light-blue bridge head) -> 0xD2 / 0xD3, building cell plain.
        const int entrance = static_cast<int>(net.tables.i16(word_at(kEntrance, g.type))) - 1;
        if (entrance >= 0 && entrance < 5) {
            for (int r = 0; r <= 3; ++r) {
                const Cell c = row_cell(net, g, r, entrance);
                if (!MapLayers::inside(c.x, c.y)) {
                    continue;
                }
                if (r == 3 || r == 0) {
                    const int s = net.map.cell_sprite(c.x, c.y, g.level);
                    if (s == 0xD0 || s == 0xD1) {
                        out.push_back(
                            {.x = c.x, .y = c.y, .level = g.level, .sprite = static_cast<std::uint8_t>(s + 2)});
                    }
                } else {
                    const int t = net.map.track_sprite(c.x, c.y, g.level);
                    if (t == 0x81 || t == 0x83) {
                        out.push_back({.x = c.x,
                                       .y = c.y,
                                       .level = g.level,
                                       .sprite = kNoSprite,
                                       .piece = static_cast<std::uint8_t>(t - 1)});
                    }
                }
            }
            const Cell b = row_cell(net, g, 0, entrance);
            const int here = tpl(g.type, entrance);
            if (MapLayers::inside(b.x, b.y) && here >= 0xC8 && here <= 0xCF &&
                net.map.cell_sprite(b.x, b.y, g.level) == here - 2) {
                out.push_back({.x = b.x, .y = b.y, .level = g.level, .sprite = static_cast<std::uint8_t>(here)});
            }
        }
        for (int j = 0; j < 5; ++j) {
            const int here = tpl(g.type, j);
            if (here < 0xC8 || here > 0xCF) {
                continue;  // not a building cell of the template (the platform cells stay as they are)
            }
            const Cell src = row_cell(net, g, 0, j);
            const Cell dst = row_cell(net, g, 3, 4 - j);
            if (!MapLayers::inside(src.x, src.y) || !MapLayers::inside(dst.x, dst.y)) {
                continue;
            }
            // The building as stamped, plain or with the end adjustment of stamp_row (+-2); the entrance variant
            // counts as plain (no footbridge, #374).
            int delta = net.map.cell_sprite(src.x, src.y, g.level) - here;
            if (j == entrance && delta == -2) {
                delta = 0;
            }
            if (delta < -2 || delta > 2) {
                continue;
            }
            out.push_back(
                {.x = dst.x, .y = dst.y, .level = g.level, .sprite = static_cast<std::uint8_t>(tpl(other, j) + delta)});
        }
    }
    return out;
}

int detail::top_track_level(const Network& net, int x, int ys, int view_level) {
    for (int l = std::min(view_level, kDrLevels - 1); l >= 0; --l) {
        const int y = ys + 2 * l;
        if (!MapLayers::inside(x, y)) {
            continue;
        }
        const std::uint8_t t = net.map.track_sprite(x, y, l);
        if (t != kNoSprite) {
            return net.tables.track_kind(t) > 0 ? l : -1;
        }
    }
    return -1;
}

std::int32_t station_land(const Network& net, std::size_t st) {
    // 3c1f:0f8a: the area comes from the variant of the tool opened last (5c31:DE6A), not from the station (quirk).
    const Area area = tool_area(net.tool_variant);
    return land_price(net, net.stations.x(st), net.stations.y(st), area.w, area.h);
}

int station_stage(Network& net, std::size_t st, int code, int view_level) {
    const std::uint8_t pa = net.stations.byte(st, kStationTrack);
    const std::uint8_t pb = net.stations.byte(st, kStationTrack + 1);
    int stage = 0;
    switch (code) {
        case 0:
            stage = 1;
            break;
        case 1:
            stage = 2;
            break;
        case 2:
            stage = (pa & 0x30U) == 0 ? 3 : ((pb & 0x0CU) != 0 ? -23 : 4);
            break;
        default:
            stage = (pb & 0x0CU) != 0 ? 5 : ((pa & 0x30U) != 0 ? 6 : -24);
            break;
    }
    // #220 (3.8.4e): with the switch a small station expands once, from stage 1 to kCountryExpanded; any other word
    // is full. Such a station never expands further, also with the switch off: the original's stage 4 would stamp its
    // row 4 without testing it.
    const bool country = code == 2 && country_station_rule(net, st);
    const std::uint16_t word = platform_word(net, st);
    if (code == 2 && ((country && word != 0x0001U) || (word == kCountryExpanded && net.stations.size_class(st) < 4))) {
        stage = -23;
    }
    if (stage < 0) {
        OA4_LOG_DEBUG("transport", "station {} stage code {} refused: {} (platform word {:#06x})", st, code, stage,
                      platform_word(net, st));
        return stage;
    }
    if (net.rules.modern_construction && code == 2 &&
        new_rows_unsuitable(net, station_geometry(net, st), stage, country)) {
        return -21;  // as if the rows were not free (Modern only)
    }
    const std::uint16_t old = platform_word(net, st);
    unsigned exists = 1;
    for (int r = 1; r <= 7; ++r) {
        if (field(old, r) != 0) {
            exists |= 1U << static_cast<unsigned>(r);
        }
    }
    const unsigned mask = net.tables.u8(kRemoveMask + static_cast<std::uint32_t>(stage)) & exists;
    const auto p =
        country ? kCountryExpanded
                : static_cast<std::uint16_t>(net.tables.u8(kStageA + 2U * static_cast<std::uint32_t>(stage)) |
                                             (net.tables.u8(kStageB + 2U * static_cast<std::uint32_t>(stage)) << 8U));
    set_platform_word(net, st, p);
    const int r = rebuild(net, st, mask, view_level, country);
    if (r < 0) {
        set_platform_word(net, st, old);
        OA4_LOG_DEBUG("transport", "station {} stage {}: map rebuild refused ({})", st, stage, r);
        return r == -1 ? -21 : -22;
    }
    OA4_LOG_DEBUG("transport", "station {} stage {}: platform word {:#06x} -> {:#06x}, removal mask {:#04x}", st, stage,
                  old, p, mask);
    return stage;
}

ActionResult apply_station_stage(Network& net, GameState& state, std::size_t st, bool expand, int view_level,
                                 bool free) {
    OA4_LOG_SCOPE("apply_station_stage", "station={} expand={} view={} free={} cash={}", st, expand, view_level, free,
                  state.cash);
    if (st >= net.stations.count() || !net.stations.active(st)) {
        OA4_LOG_ERROR("transport", "apply_station_stage: station {} is not in use", st);
        return {.refusal = Refusal::invalid_argument, .amount = 0, .slot = -1};
    }
    // 3c1f:0f8a: a button whose price is 0 still runs the click (afford 0, catalogue test, stage refused -23 / -24).
    const std::int32_t price =
        filtered_price(net, state, kStationTool, 1, net.stations.level(st), !expand,
                       expand ? station_expand_price(net, st, station_land(net, st)) : station_reduce_price(net, st));
    const std::int32_t d = money_divisor(net.rules.params);  // 4 DM, 6 dollars, 10 pounds (#274)
    if (!free && !can_afford(state, price / d)) {
        return {.refusal = Refusal::cannot_afford, .amount = 0, .slot = -1};
    }
    if (catalogue_nearly_full(net, tool_area(net.tool_variant))) {
        OA4_LOG_DEBUG("transport", "station {} stage: cell catalogue nearly full ({} used)", st,
                      net.map.used_cell_types());
        return {.refusal = Refusal::catalogue_full, .amount = 0, .slot = -1};
    }
    const int r = station_stage(net, st, expand ? 2 : 3, view_level);
    if (r == -23 || r == -24) {
        return {.refusal = Refusal::stage_refused, .amount = 0, .slot = -1};
    }
    if (r < 0) {
        return {.refusal = Refusal::rebuild_failed, .amount = 0, .slot = -1};
    }
    const std::int32_t booked = free ? 0 : price / d;
    if (!free) {
        economy::book_expense(state, Category::trains, booked);
    }
    sync_economy(net, state);
    OA4_LOG_DEBUG("transport", "station {} stage {}: price {} booked {}", st, r, price, booked);
    return {.refusal = Refusal::none, .amount = booked, .slot = -1};
}

namespace {

// The original's click (3c1f:0000): validation and, with `apply`, the build or removal.
StationResult station_click(Network& net, GameState& state, const StationRequest& req, bool free, bool apply) {
    StationResult out;
    const int type = req.type & 7;
    const int o = type & 3;
    if (apply) {
        net.tool_variant = static_cast<std::int16_t>(type);  // the type buttons write 5c31:DE6A (3c1f:00cf)
    }
    const int a = net.tables.u8(kRowDir + static_cast<std::uint32_t>(o));
    const int c = net.tables.u8(kTrackDir + static_cast<std::uint32_t>(o));
    const Cell cursor_screen{.x = req.x, .y = req.ys};
    const Cell anchor_screen = req.bus ? cursor_screen : step(net, cursor_screen, a, 2);
    const int level = (req.bus && req.remove) ? top_level(net, anchor_screen, req.view_level)
                                              : track_level(net, step(net, anchor_screen, c, 1), req.view_level);
    out.level = level;
    const Cell anchor{.x = anchor_screen.x, .y = anchor_screen.y + 2 * level};
    out.anchor_x = anchor.x;
    out.anchor_y = anchor.y;
    StopTable& table = table_of(net, req.bus);
    if (req.remove) {
        if (level < 0) {
            out.code = -11;
        } else {
            out.record = find_record(table, anchor.x, anchor.y, level);
            if (out.record < 0) {
                out.code = req.bus ? -13 : -12;
            }
        }
    } else if (level < 0) {
        out.code = -1;
    } else {
        const Cell cursor{.x = req.x, .y = req.ys + 2 * level};
        const int g = MapLayers::inside(cursor.x, cursor.y) ? net.map.ground_level(cursor.x, cursor.y) : 0;
        const auto straight = net.tables.u16(word_at(kStraight, o));  // 6a1a:5D56 = 0 for the station tool
        const auto mono = net.tables.u16(word_at(kMonoStraight, o));
        const int n = req.bus ? 1 : 5;
        int monos = 0;  // Modern (#203): cells of the track row that hold the S-Bahn straight
        if ((req.bus || type < 4) && level > g) {
            out.code = -2;
        } else if (type < 4 && level < g) {
            out.code = -3;
        }
        for (int l = level; out.code == 0 && level < g && l <= g; ++l) {
            if (cell_free(net, anchor.x, anchor.y, l, 1, 1, 1, req.view_level) == 0) {
                out.code = -30;
            }
        }
        for (int i = 0; out.code == 0 && i < n; ++i) {
            const Cell t = step(net, step(net, cursor, c, 1), a, i);
            const std::uint8_t piece = net.map.track_sprite(t.x, t.y, level);
            const int k = net.tables.track_kind(piece);
            if (req.bus) {
                if (k != kKindRoad) {
                    out.code = -4;
                }
            } else if (k == kKindMonorail && piece == mono && net.rules.modern_construction) {
                ++monos;  // Modern (#203): a station onto a straight S-Bahn line
            } else if (k <= 0 || k == kKindMonorail) {
                out.code = -4;
            } else if (piece != straight && piece != mono) {
                out.code = -5;
            }
        }
        if (out.code == 0 && monos != 0 && monos != n) {
            out.code = -5;  // half rail, half S-Bahn: no straight track row
        }
        out.on_monorail = monos == n;
        for (int i = 0; out.code == 0 && i < n; ++i) {
            const Cell b = step(net, cursor, a, i);
            if (net.tables.track_kind(net.map.track_sprite(b.x, b.y, level)) != 0 ||
                cell_free(net, b.x, b.y, g, 1, 1, 1, req.view_level) == 0) {
                out.code = -6;
            }
        }
    }
    const Area area = tool_area(type);
    if (out.code != 0) {
        OA4_LOG_DEBUG("transport", "{} tool: cursor ({}, {}) refused with code {} (level {})",
                      req.bus ? "bus-stop" : "station", req.x, req.ys, out.code, level);
        return out;  // 3c1f:0ab8(0): no price
    }
    // 3c1f:0ab8: tool_price(3 / 8, T) x 1000 / 4 (/5 removing) and, building, land_price(anchor, w, h) / 4; the
    // US and floppy builds divide by 6 / 10 (#274).
    const std::int32_t d = money_divisor(net.rules.params);
    out.price = net.tables.tool_price(req.bus ? kBusStopTool : kStationTool, type, req.prices) * 1000 / d;
    if (req.remove) {
        out.price /= net.rules.params.remove_divisor;
    } else {
        out.land = land_price(net, anchor.x, anchor.y, area.w, area.h) / d;
    }
    out.price = filtered_price(net, state, req.bus ? kBusStopTool : kStationTool, area.w * area.h, level, req.remove,
                               out.price + out.land) -
                out.land;
    const std::int32_t total = out.price + out.land;
    if (!free && !can_afford(state, net.rules.fix.station_price ? total : total / d)) {
        out.refused_cash = true;  // quirk 23: a quarter of the price is tested
        return out;
    }
    if (catalogue_nearly_full(net, area)) {
        out.message = {.a = 0x23, .b = 0xD1};
        return out;
    }
    if (!apply) {
        return out;
    }
    if (!free) {
        economy::book_expense(state, req.bus ? Category::buses : Category::trains, total);
        out.booked = total;
    }
    if (!req.remove) {
        out.record = create_record(net, req.bus, anchor, level, type, c);
        if (out.record < 0) {
            out.message = {.a = 0x14, .b = 0x26};  // the money is gone (quirk 23)
            if (net.rules.fix.station_price && out.booked != 0) {
                economy::book_expense(state, req.bus ? Category::buses : Category::trains, -out.booked);
                out.booked = 0;
            }
            OA4_LOG_DEBUG("transport", "{} record for ({}, {}) L{} not created: {}", req.bus ? "SB" : "AS", anchor.x,
                          anchor.y, level, out.record);
        } else if (!req.bus) {
            out.stage = station_stage(net, static_cast<std::size_t>(out.record), 0, req.view_level);
            if (out.on_monorail) {
                net.monorail_station_track_used = true;  // #203: S-Bahn track in platform 1 (remake-only)
            }
        } else {
            set_db(net, anchor.x, anchor.y, level, net.tables.u8(kStopSprite + static_cast<std::uint32_t>(type)));
            shaft(net, anchor.x, anchor.y, level, false);
        }
    } else {
        const auto idx = static_cast<std::size_t>(out.record);
        if (!req.bus) {
            out.stage = station_stage(net, idx, 1, req.view_level);
        } else {
            set_db(net, anchor.x, anchor.y, level, 1);
            shaft(net, anchor.x, anchor.y, level, true);
        }
        delete_record(net, req.bus, idx);
    }
    sync_economy(net, state);
    OA4_LOG_DEBUG("transport", "{} tool {} at ({}, {}) L{} type {}: record {}, stage {}, price {} + {}, booked {}",
                  req.bus ? "bus-stop" : "station", req.remove ? "remove" : "build", anchor.x, anchor.y, level, type,
                  out.record, out.stage, out.price, out.land, out.booked);
    return out;
}

// The codes that say "the five straight rails are not there" (3.8.4b): -1 no track below the cursor, -4 a cell of the
// track row without rail, -5 a rail piece that is not the straight along a.
bool rails_missing(int code) noexcept {
    return code == -1 || code == -4 || code == -5;
}

// Remake extra station rails (transport.md 3.8.4d): the rail tool's straight drag over the track row (from cursor + c,
// four steps along a), then the plain click, both on copies; the copies replace `net` and `state` only when both
// succeed at the drag's level. nullopt = the drag itself was refused (not the money): the caller keeps the plain
// result.
std::optional<StationResult> station_with_rails(Network& net, GameState& state, const StationRequest& req, bool free,
                                                bool apply) {
    const int o = (req.type & 7) & 3;
    const int a = net.tables.u8(kRowDir + static_cast<std::uint32_t>(o));
    const int c = net.tables.u8(kTrackDir + static_cast<std::uint32_t>(o));
    const Cell start = step(net, Cell{.x = req.x, .y = req.ys}, c, 1);
    const DragRequest drag{.tool = TrackTool::rail,
                           .remove = false,
                           .x = start.x,
                           .ys = start.y,
                           .view_level = req.view_level,
                           .tunnel_level = 0,
                           .dir = a,
                           .steps = 4};
    Network work = net;
    GameState ws = state;
    const DragResult laid = track_drag(work, ws, drag, free, true);
    if (laid.refused_cash) {
        StationResult out;
        out.level = laid.level;
        out.refused_cash = true;
        OA4_LOG_DEBUG("transport", "station rails: the drag from ({}, {}) dir {} cannot be paid", start.x, start.y, a);
        return out;
    }
    if (!laid.ok() || laid.level < 0) {
        OA4_LOG_DEBUG("transport", "station rails: the drag from ({}, {}) dir {} is refused ({:#x}, {:#x})", start.x,
                      start.y, a, laid.refusal.a, laid.refusal.b);
        return std::nullopt;
    }
    StationResult r = station_click(work, ws, req, free, true);
    if (r.code == 0 && r.level != laid.level) {
        r.code = -1;  // the station would stand on other track than the rails just laid
    }
    if (!r.ok()) {
        OA4_LOG_DEBUG("transport",
                      "station rails: station refused after the drag at L{} (code {}, message ({:#x}, "
                      "{:#x}), cash {})",
                      laid.level, r.code, r.message.a, r.message.b, r.refused_cash);
        r.record = -1;
        r.stage = 0;
        r.booked = 0;
        return r;  // nothing of the copies is kept
    }
    r.rails_built = laid.built;
    r.rails_cost = laid.booked;
    r.booked += laid.booked;
    if (apply) {
        net = std::move(work);
        state = std::move(ws);
    }
    OA4_LOG_DEBUG("transport", "station rails: {} cells laid at L{} for {}, station record {}, total {}", laid.built,
                  laid.level, laid.booked, r.record, r.booked);
    return r;
}

}  // namespace

StationResult station_tool(Network& net, GameState& state, const StationRequest& req, bool free, bool apply) {
    OA4_LOG_SCOPE("station_tool", "bus={} type={} remove={} cursor=({}, {}) view={} rails={} free={} apply={}", req.bus,
                  req.type, req.remove, req.x, req.ys, req.view_level, req.rails, free, apply);
    if (!req.rails || req.bus || req.remove) {
        return station_click(net, state, req, free, apply);
    }
    const StationResult plain = station_click(net, state, req, free, false);
    if (!rails_missing(plain.code)) {
        return apply ? station_click(net, state, req, free, true) : plain;
    }
    if (apply) {
        net.tool_variant = static_cast<std::int16_t>(req.type & 7);  // as the plain click (3c1f:00cf)
    }
    if (std::optional<StationResult> r = station_with_rails(net, state, req, free, apply)) {
        return *r;
    }
    return plain;
}

}  // namespace oa4::sim::transport
