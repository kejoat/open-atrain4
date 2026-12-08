// Airport planes (docs/spec/transport.md 4.13): the original's 4fa9 segment.
#include "oa4/sim/city/planes.hpp"

#include <cstddef>
#include <utility>

#include "detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/super_project.hpp"

namespace oa4::sim::city {
namespace {

enum Phase : std::int16_t {
    kNone = -1,
    kParked = 1,
    kTakeOff = 2,
    kClimb = 3,
    kAway = 4,
    kCruise = 5,
    kDescent = 6,
};

constexpr int kHeading = 7;            // every move goes this way (record +2)
constexpr int kBack = 3;               // the opposite direction: entry and descent lie behind home
constexpr int kTopLevel = 15;          // levels stop here
constexpr int kParkedSteps = 300;      // counter after a landing
constexpr int kLaneBlockedWait = 100;  // counter when the approach lane is blocked
constexpr int kTakeOffCells = 4;       // home + 4 cells ahead: lift-off
constexpr int kDescentBase = 35;       // descent starts 35 - 2 ground cells behind home
constexpr int kEntrySearch = 200;
constexpr int kEntryRowLimit = 0x8E;  // the entry search stops beyond row 142 or at column <= 0
constexpr int kLaneSkip = 6;          // 4fa9:056e: cells skipped before the lane test
constexpr int kLaneCells = 13;        // cells tested
constexpr int kOffMapRight = 0x80;    // climb-out ends at x > 128 or y < 0
constexpr int kFoldRow = 0x7F;        // 4fa9:0a02: rows from 127 on are drawn 2 rows up and one level down

PlaneCell nb(const City& city, PlaneCell c, int d) {
    const transport::Cell n = transport::neighbour(city.net->tables, c.x, c.y, d);
    // The original's words: positions wrap like 16-bit values.
    return {.x = static_cast<std::int16_t>(n.x), .y = static_cast<std::int16_t>(n.y), .level = c.level};
}

bool at(PlaneCell c, std::int16_t x, std::int16_t y) {
    return c.x == x && c.y == y;
}

// 4fa9:0a02: one piece of a plane; `owner` is the record the original's pointer names (its ground level decides
// between the cell setter and the track setter).
void put(City& city, const PlaneRecord& owner, PlaneCell c, std::uint8_t sprite) {
    int x = c.x;
    int y = c.y;
    int level = c.level;
    if (y >= kFoldRow) {
        const int d = (y - (kFoldRow - 1)) / 2;
        level -= d;
        y -= 2 * d;
    }
    if (level < 1 || x < 0 || y < 0 || x > transport::kMapSize - 1 || y > transport::kMapSize - 1) {
        return;
    }
    transport::MapLayers& map = city.net->map;
    const bool done = owner.ground < level ? detail::set_sprite(map, x, y, level, sprite)
                                           : detail::set_track(map, x, y, level, sprite);
    if (!done) {
        OA4_LOG_DEBUG("city", "plane piece {:#04x} at ({}, {}) level {} not written (catalogue full or level range)",
                      sprite, x, y, level);
    }
}

// 4fa9:096a: the old position is cleared, the new one drawn; not while parked-away (phase 4) or switched off.
void draw(City& city, const PlaneRecord& r) {
    if (r.phase < kParked || r.phase > kDescent || r.phase == kAway) {
        return;
    }
    put(city, r, r.prev, transport::kNoSprite);
    put(city, r, r.pos, kPlaneSprite);
}

// 4fa9:056e: from home, 6 cells in direction d skipped, then up to 13 cells one level higher each; blocked when one
// of them is (4fa9:0600 = transport::project_blocked). The walk ends early at the map border or above level 15.
bool lane_blocked(const City& city, int d, PlaneCell c) {
    for (int k = 0; k < kLaneSkip; ++k) {
        c = nb(city, c, d);
    }
    for (int k = 0; k < kLaneCells; ++k) {
        c = nb(city, c, d);
        if (c.x <= 0 || c.y <= 0 || c.x > 0x7E || c.y > 0x7D) {
            return false;
        }
        if (++c.level > kTopLevel) {
            return false;
        }
        if (transport::project_blocked(*city.net, c.x, c.y, c.level)) {
            return true;
        }
    }
    return false;
}

// 4fa9:051a: the approach is clear when neither side of home is blocked.
bool approach_blocked(const City& city, const PlaneRecord& r) {
    const PlaneCell home{.x = r.home_x, .y = r.home_y, .level = r.ground};
    return lane_blocked(city, kBack, home) || lane_blocked(city, kHeading, home);
}

// Steps away by city size (DS:0x1674 0..4); other values 200.
std::int16_t away_steps(unsigned size_class) {
    switch (size_class) {
        case 0:
            return 700;
        case 1:
            return 600;
        case 2:
            return 500;
        case 3:
            return 400;
        case 4:
            return 300;
        default:
            return 200;
    }
}

// 4fa9:0696: one cell in the heading (two while descending above the ground), then the phase rules and the drawing.
void fly(City& city, GameState& state, PlaneRecord& r, std::size_t i) {
    r.prev = r.pos;
    ++r.steps;
    if (r.phase == kDescent && (r.steps & 1) != 0) {
        return;  // the descent moves on every other step only (and draws nothing in between)
    }
    PlaneCell c = nb(city, r.pos, r.dir);
    switch (r.phase) {
        case kTakeOff:
            if (at(c, r.liftoff_x, r.liftoff_y)) {
                r.phase = kClimb;
            }
            break;
        case kClimb:
            if (++c.level > kTopLevel) {
                c.level = kTopLevel;
            }
            if (c.x > kOffMapRight || c.y < 0) {
                r.phase = kAway;
                r.counter =
                    static_cast<std::int16_t>(away_steps(city.net->city.size_class) + 10 * state.planes.countdown);
                OA4_LOG_DEBUG("city", "plane {}: left the map at ({}, {}), away for {} steps", i, c.x, c.y, r.counter);
            }
            break;
        case kCruise:
            if (at(c, r.descent_x, r.descent_y)) {
                r.phase = kDescent;
            }
            break;
        case kDescent:
            --c.level;
            if (r.ground > c.level) {
                c.level = r.ground;
            } else {
                c = nb(city, c, r.dir);
            }
            if (at(c, r.home_x, r.home_y)) {
                r.phase = kParked;
                r.counter = kParkedSteps;
                // 700 DM, 466 dollars, 280 pounds (#274).
                const std::int32_t income = currency_rules(city.net->rules.params.currency).plane_landing;
                economy::book_income(state, Category::subsidiaries, income);
                OA4_LOG_DEBUG("city", "plane {}: landed at ({}, {}), income {}", i, c.x, c.y, income);
            }
            break;
        default:
            break;
    }
    r.pos = c;
    draw(city, r);
}

// 4fa9:03ba: one step of record i.
void step(City& city, GameState& state, std::size_t i) {
    state.planes.last = static_cast<std::int16_t>(i);
    PlaneRecord& r = state.planes.records[i];
    if (r.active == 0 || r.phase < 0) {
        return;
    }
    switch (r.phase) {
        case kParked:
            // At 50 the original plays a sound when the plane is in view (4820:0382, an empty routine).
            if (--r.counter < 0) {
                r.phase = kTakeOff;
            }
            break;
        case kAway:
            if (--r.counter < 0) {
                if (approach_blocked(city, r)) {
                    r.counter = kLaneBlockedWait;
                    OA4_LOG_TRACE("city", "plane {}: approach to ({}, {}) blocked, waits", i, r.home_x, r.home_y);
                } else {
                    r.counter = 0;
                    r.phase = r.approach;
                    r.pos = r.entry;
                    r.steps = 0;
                }
            }
            break;
        case kTakeOff:
        case kClimb:
        case kCruise:
        case kDescent:
            fly(city, state, r, i);
            break;
        default:
            break;  // the original ignores other values
    }
}

// 4fa9:00b0: record r for the parking cell `home`.
void setup(const City& city, PlaneRecord& r, PlaneCell home) {
    const int ground = detail::ground_level(city.net->map, home.x, home.y);
    r.active = 1;
    r.dir = kHeading;
    r.phase = kAway;
    r.counter = 0;
    r.home_x = home.x;
    r.home_y = home.y;
    r.ground = static_cast<std::int16_t>(ground);
    PlaneCell c = home;
    for (int k = 0; k < kTakeOffCells; ++k) {
        c = nb(city, c, kHeading);
    }
    r.liftoff_x = c.x;
    r.liftoff_y = c.y;
    c = home;
    for (int k = kDescentBase - 2 * ground; k > 0; --k) {
        c = nb(city, c, kBack);
    }
    r.descent_x = c.x;
    r.descent_y = c.y;
    // The entry: walking back from home, after 6 cells the plane climbs a level per cell and moves 2 cells a time
    // (1 at level 15), until column 0 or row 143.
    c = home;
    int level = ground;
    r.entry.level = -1;
    for (int n = 0; n < kEntrySearch; ++n) {
        c = nb(city, c, kBack);
        if (n > 5) {
            ++level;
        }
        if (level >= kTopLevel) {
            level = kTopLevel;
        }
        if (n > 5 && level < kTopLevel) {
            c = nb(city, c, kBack);
        }
        if (c.x <= 0 || c.y > kEntryRowLimit) {
            r.entry = {.x = c.x, .y = c.y, .level = static_cast<std::int16_t>(level)};
            // Quirk: an entry on the descent row (or beyond it) cruises first and never meets the descent cell.
            r.approach = r.descent_y > c.y ? kDescent : kCruise;
            break;
        }
    }
    if (r.entry.level < 0) {
        r.phase = kNone;
        OA4_LOG_WARN("city", "plane at ({}, {}): no entry within {} cells; the plane stays switched off", home.x,
                     home.y, kEntrySearch);
        return;
    }
    r.pos = r.entry;
    r.prev = r.entry;
}

}  // namespace

namespace {

// The parking cell of the first plane of an airport at (x, y) (4fa9:0000); the second parks one step further.
PlaneCell first_home(const City& city, int x, int y) {
    PlaneCell c{.x = static_cast<std::int16_t>(x), .y = static_cast<std::int16_t>(y), .level = 0};
    for (int k = 0; k < 2; ++k) {
        c = nb(city, c, 5);
    }
    for (int k = 0; k < 7; ++k) {
        c = nb(city, c, kBack);
    }
    return c;
}

}  // namespace

void planes_place(const City& city, GameState& state, int x, int y) {
    PlaneCell c = first_home(city, x, y);
    Planes& p = state.planes;
    std::size_t first = 0;
    // #363: a further airport (the count already includes it) gets its own pair; the original overwrites 0 and 1.
    if (city.net->rules.tweak.more_airports && city.state.stats.airport > 1 &&
        p.records.size() + 2 <= kMaxPlaneRecords) {
        first = p.records.size();
        p.records.resize(first + 2);
    }
    setup(city, p.records[first], c);
    c = nb(city, c, 5);
    setup(city, p.records[first + 1], c);
    p.last = static_cast<std::int16_t>(first + 1);
    const PlaneRecord& a = p.records[first];
    const PlaneRecord& b = p.records[first + 1];
    OA4_LOG_DEBUG(
        "city", "airport at ({}, {}): planes {} / {} park at ({}, {}) and ({}, {}), entries ({}, {}) / ({}, {})", x, y,
        first, first + 1, a.home_x, a.home_y, b.home_x, b.home_y, a.entry.x, a.entry.y, b.entry.x, b.entry.y);
}

void planes_remove(City& city, GameState& state) {
    Planes& p = state.planes;
    for (PlaneRecord& r : p.records) {
        r.active = 0;
    }
    // The original erases with the ground level of the record its pointer names (none yet: undefined memory there;
    // the record's own is taken).
    for (const PlaneRecord& r : p.records) {
        const PlaneRecord& owner =
            p.last >= 0 && std::cmp_less(p.last, p.records.size()) ? p.records[static_cast<std::size_t>(p.last)] : r;
        put(city, owner, r.pos, transport::kNoSprite);
    }
    // #363: the pairs of further airports go with them; records 0 and 1 stay (AV.DAT).
    p.records.resize(kPlaneRecords);
    if (p.last >= static_cast<int>(kPlaneRecords)) {
        p.last = 1;
    }
}

bool planes_remove_airport(City& city, GameState& state, int x, int y) {
    Planes& p = state.planes;
    const PlaneCell home = first_home(city, x, y);
    for (std::size_t first = 0; first + 1 < p.records.size(); first += 2) {
        if (p.records[first].home_x != home.x || p.records[first].home_y != home.y) {
            continue;
        }
        for (std::size_t i = first; i < first + 2; ++i) {
            put(city, p.records[i], p.records[i].pos, transport::kNoSprite);
        }
        p.records.erase(p.records.begin() + static_cast<std::ptrdiff_t>(first),
                        p.records.begin() + static_cast<std::ptrdiff_t>(first + 2));
        if (p.records.size() < kPlaneRecords) {
            p.records.resize(kPlaneRecords);  // the last pair: switched off like the original's removal
        }
        if (p.last >= 0 && std::cmp_greater_equal(p.last, p.records.size())) {
            p.last = static_cast<std::int16_t>(p.records.size() - 1);
        }
        OA4_LOG_DEBUG("city", "airport at ({}, {}) removed: plane records {} / {} erased, {} left", x, y, first,
                      first + 1, p.records.size());
        return true;
    }
    OA4_LOG_WARN("city", "airport at ({}, {}) removed: no plane pair parks at ({}, {})", x, y, home.x, home.y);
    return false;
}

void planes_tick(City& city, GameState& state) {
    if (city.state.stats.airport == 0) {
        planes_remove(city, state);
        return;
    }
    Planes& p = state.planes;
    // Records 0 and 1 as in the original; the pairs of further airports (#363) step with them.
    if (--p.countdown == 0) {
        for (std::size_t i = 0; i < p.records.size(); i += 2) {
            step(city, state, i);
        }
    }
    if (p.countdown == 6) {
        for (std::size_t i = 1; i < p.records.size(); i += 2) {
            step(city, state, i);
        }
    }
    if (p.countdown < 1) {
        p.countdown = kPlaneTicks;
    }
}

}  // namespace oa4::sim::city
