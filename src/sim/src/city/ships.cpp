// Port ships (docs/spec/transport.md 4.12): the original's 41ce segment.
#include "oa4/sim/city/ships.hpp"

#include <array>
#include <cstddef>
#include <utility>
#include <vector>

#include "detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/super_project.hpp"

namespace oa4::sim::city {
namespace {

constexpr int kStartHour = 14;    // DS:0x0FB2: a trip starts at 14:00
constexpr int kShipSubTick = 7;   // DS:0x0FB4: the ship moves once an hour
constexpr int kDockHours = 24;    // hours at the dock after the trade hour
constexpr int kTradeUnits = 2;    // units per trip
constexpr int kTradeRadius = 12;  // 6a1a:9F86
constexpr int kLoadPrice = 90;    // income per unit taken on board
// The expense per unit of the 2 a trip brings (2 - left) is the currency's (30 DM, 20 dollars, 12 pounds; #274).
constexpr std::uint8_t kLand = 0x01;  // deposit target sprite (5c31:DE8C = 0)

enum Phase : std::int16_t { kIdle = 0, kApproach = 1, kDocking = 2, kDocked = 3, kUndocking = 4, kLeaving = 5 };

ShipCell to_ship(transport::Cell c) {
    return {.x = static_cast<std::int16_t>(c.x), .y = static_cast<std::int16_t>(c.y)};
}

ShipCell nb(const City& city, ShipCell c, int d) {
    return to_ship(transport::neighbour(city.net->tables, c.x, c.y, d));
}

bool water(const City& city, ShipCell c) {
    return sea_sprite(city, c.x, c.y) == kSeaSprite;
}

// The ship's run of one hour; `s` is GameState::ships, `r` the record under way.
class Voyage {
public:
    Voyage(City& city, GameState& state)
        : city_(city), state_(state), s_(state.ships), r_(state.ships.records[static_cast<std::size_t>(s_.current)]) {}

    // 41ce:0a96
    void save_prev() {
        s_.prev_mid = s_.mid;
        s_.prev_head = s_.head;
        s_.prev_tail = s_.tail;
    }
    // 41ce:0acc: bow on c, the rest of the ship behind it against the heading.
    void place(int dir, ShipCell c) {
        const int back = (dir + 4) & 7;
        s_.head = c;
        s_.mid = nb(city_, c, back);
        s_.tail = nb(city_, s_.mid, back);
    }
    // 41ce:0b48: three water cells from c in direction d.
    [[nodiscard]] bool lane_clear(int d, ShipCell c) const {
        if (!water(city_, c)) {
            return false;
        }
        c = nb(city_, c, d);
        if (!water(city_, c)) {
            return false;
        }
        return water(city_, nb(city_, c, d));
    }
    // 41ce:0a36: the whole ship one cell in direction d (keeping its heading) if the new cells are water.
    bool shift(int d) {
        const ShipCell c = nb(city_, s_.head, d);
        if (!lane_clear((s_.dir + 4) & 7, c)) {
            return false;
        }
        place(s_.dir, c);
        return true;
    }
    // 41ce:0834: turn round (the bow becomes the stern).
    void turn() {
        s_.dir = static_cast<std::int16_t>((s_.dir + 4) & 7);
        std::swap(s_.head, s_.tail);
    }
    // 41ce:00ec: give up and sail out (the heading becomes the reverse of the record's course).
    void leave() { leave_ships(s_); }
    static void leave_ships(Ships& s) {
        s.phase = kLeaving;
        const int v = s.records[static_cast<std::size_t>(s.current)].in_dir;
        if (((v + 4) & 7) != s.dir) {
            s.dir = static_cast<std::int16_t>(v);
            s.dir = static_cast<std::int16_t>((s.dir + 4) & 7);
            std::swap(s.head, s.tail);
        }
    }
    // 41ce:0968: one cell ahead; if the bow cell is no water, one cell diagonally left/right if that lane is clear.
    void cruise() {
        save_prev();
        const int d = s_.dir;
        ShipCell c = nb(city_, s_.head, d);
        if (!water(city_, c)) {
            c = nb(city_, s_.head, (d + 1) & 7);
            if (!lane_clear((d + 4) & 7, c)) {
                c = nb(city_, s_.head, (d - 1) & 7);
                if (!lane_clear((d + 4) & 7, c)) {
                    OA4_LOG_TRACE("city", "ship {}: blocked at ({}, {}) heading {}", s_.current, s_.head.x, s_.head.y,
                                  d);
                    return;
                }
            }
        }
        place(d, c);
    }
    // 41ce:0606: the middle cell is on the line dock + k d, k = 0..3.
    [[nodiscard]] bool on_dock_line() const {
        ShipCell c = r_.dock;
        for (int k = 0; k < 4; ++k) {
            if (s_.mid == c) {
                return true;
            }
            if (k < 3) {
                c = nb(city_, c, r_.dir);
            }
        }
        return false;
    }
    // 41ce:08d8: sideways towards the dock until the middle cell is on it.
    bool dock_step() {
        save_prev();
        if (s_.mid == r_.dock) {
            return true;
        }
        if (!shift((r_.dir + 4) & 7)) {
            leave();
        }
        draw();
        return false;
    }
    // 41ce:0878: sideways back out until the middle cell is on the entry.
    bool undock_step() {
        save_prev();
        if (s_.mid == r_.entry) {
            return true;
        }
        if (!shift(r_.dir)) {
            leave();
        }
        draw();
        return false;
    }
    // 41ce:093e: the middle cell more than one cell beyond the map.
    [[nodiscard]] bool gone() const { return s_.mid.x < -1 || s_.mid.y < -1 || s_.mid.x > 0x80 || s_.mid.y > 0x80; }
    // 41ce:0bb8: the old cells the ship left become free, then the three pieces are written (bow, middle, stern).
    void draw() {
        if (s_.phase < kApproach || s_.phase > kLeaving) {
            return;
        }
        std::array<std::uint8_t, 3> piece{};  // head, mid, tail
        switch (s_.dir) {
            case 1:
                piece = {0x12, 0x13, 0x14};
                break;
            case 3:
                piece = {0x1A, 0x19, 0x18};
                break;
            case 5:
                piece = {0x14, 0x13, 0x12};
                break;
            case 7:
                piece = {0x18, 0x19, 0x1A};
                break;
            default:
                // The original reads uninitialised stack words; no shipped map or game path gets here.
                OA4_LOG_ERROR("city", "ship {}: heading {} is not 1, 3, 5 or 7; not drawn (phase {}, mid ({}, {}))",
                              s_.current, s_.dir, s_.phase, s_.mid.x, s_.mid.y);
                return;
        }
        if (s_.cargo == 0) {  // +3: the piece without load
            piece[2] = static_cast<std::uint8_t>(piece[2] + 3);
            piece[0] = static_cast<std::uint8_t>(piece[0] + 3);
        } else if (s_.cargo == 1) {
            piece[0] = static_cast<std::uint8_t>(piece[0] + 3);
        }
        transport::MapLayers& map = city_.net->map;
        const auto now = [&](ShipCell c) { return c == s_.head || c == s_.mid || c == s_.tail; };
        for (const ShipCell c : {s_.prev_head, s_.prev_mid, s_.prev_tail}) {
            if (!now(c)) {
                (void)detail::set_track(map, c.x, c.y, kShipLevel, transport::kNoSprite);
            }
        }
        (void)detail::set_track(map, s_.head.x, s_.head.y, kShipLevel, piece[0]);
        (void)detail::set_track(map, s_.mid.x, s_.mid.y, kShipLevel, piece[1]);
        (void)detail::set_track(map, s_.tail.x, s_.tail.y, kShipLevel, piece[2]);
    }
    // 41ce:06ee: the trade at the dock (material piles around the dock, 1b60:02ec with radius 12 at level 3).
    std::int32_t unload_price() const { return currency_rules(city_.net->rules.params.currency).ship_unload; }

    void trade() {
        const int x = r_.dock.x;
        const int y = r_.dock.y;
        if (s_.cargo == 0) {
            const int left = detail::material_ring(city_, x, y, kShipLevel, kTradeUnits, true, kTradeRadius, kLand);
            economy::book_income(state_, Category::trains, kLoadPrice * (kTradeUnits - left));
            s_.cargo = static_cast<std::int16_t>(kTradeUnits - left);
            r_.cargo = left == kTradeUnits ? 1 : 0;
            OA4_LOG_DEBUG("city", "ship {}: loaded {} unit(s) at ({}, {})", s_.current, kTradeUnits - left, x, y);
        } else {
            const int left = detail::material_ring(city_, x, y, kShipLevel, s_.cargo, false, kTradeRadius, kLand);
            // Quirk: the price counts 2 - left even when only one unit was on board.
            economy::book_expense(state_, Category::subsidiaries, unload_price() * (kTradeUnits - left));
            OA4_LOG_DEBUG("city", "ship {}: unloaded {} of {} unit(s) at ({}, {})", s_.current, s_.cargo - left,
                          s_.cargo, x, y);
            s_.cargo = static_cast<std::int16_t>(left);
            r_.cargo = left == kTradeUnits ? 0 : 1;
        }
        draw();
    }

private:
    City& city_;
    GameState& state_;
    Ships& s_;
    ShipRecord& r_;
};

// 41ce:03bc: the next record with a ship after the current one starts its trip from the map edge.
void start_next(City& city, Ships& s) {
    int i = s.current;
    bool found = false;
    const int n = static_cast<int>(s.records.size());  // 5 in the original; more with tweak.more_ports (#363)
    for (int k = 0; k < n; ++k) {
        if (++i > n - 1) {
            i = 0;
        }
        if (s.records[static_cast<std::size_t>(i)].active == 1) {
            found = true;
            break;
        }
    }
    if (!found) {
        s.phase = -1;
        return;
    }
    s.current = static_cast<std::int16_t>(i);
    ShipRecord& r = s.records[static_cast<std::size_t>(i)];
    if (city.net->rules.modern_construction) {
        (void)clear_ship_lane(*city.net, r.dock.x, r.dock.y, r.dir);  // #142: pillars give way to the ship
    }
    if (ship_plan(city, r) < 0) {
        OA4_LOG_DEBUG("city", "ship {}: no trip (dock ({}, {}), edge ({}, {}))", i, r.dock.x, r.dock.y, r.edge.x,
                      r.edge.y);
        return;
    }
    s.phase = kApproach;
    s.mid = r.edge;
    s.dir = r.in_dir;
    s.cargo = static_cast<std::int16_t>(r.cargo * 2);
    s.hours = 0;
    s.head = s.mid;
    s.tail = s.mid;
    s.prev_mid = s.mid;
    s.prev_head = s.head;
    s.prev_tail = s.tail;
    OA4_LOG_DEBUG("city", "ship {}: sets out from ({}, {}) heading {} to dock ({}, {}) with {} unit(s)", i, s.mid.x,
                  s.mid.y, s.dir, r.dock.x, r.dock.y, s.cargo);
}

}  // namespace

namespace {

// The sea seen by the ship code: the network, and whether Super Project pillars count as water (Modern lanes, #142).
struct Sea {
    const transport::Network& net;
    bool pillars_free = false;
};

ShipCell nb(const Sea& sea, ShipCell c, int d) {
    return to_ship(transport::neighbour(sea.net.tables, c.x, c.y, d));
}

std::uint8_t sea_at(const Sea& sea, int x, int y) {
    if (x <= 0 || y <= 0 || x > 126 || y > 125) {
        return kSeaSprite;
    }
    const std::uint8_t s = sprite_at(sea.net.map, x, y, kShipLevel);
    if (s == kSeaSprite) {
        const std::uint8_t t = track_at(sea.net.map, x, y, kShipLevel);
        if (t != transport::kNoSprite && !(sea.pillars_free && transport::project_pillar(sea.net, x, y))) {
            return t;
        }
    }
    return s;
}

bool open_at(const Sea& sea, int d, int x, int y) {
    ShipCell c{.x = static_cast<std::int16_t>(x), .y = static_cast<std::int16_t>(y)};
    for (int n = 0;; ++n) {
        if (sea_at(sea, c.x, c.y) != kSeaSprite) {
            return false;
        }
        c = nb(sea, c, d);
        if (c.x < 0 || c.y < 0 || c.x > 127 || c.y > 127 || n + 1 > 127) {
            return true;
        }
    }
}

int route_at(const Sea& sea, int x, int y, int d) {
    const int u = (d + 2) & 7;
    const int w = (u + 4) & 7;
    const ShipCell dock{.x = static_cast<std::int16_t>(x), .y = static_cast<std::int16_t>(y)};
    const ShipCell n1 = nb(sea, dock, d);
    if (open_at(sea, u, n1.x, n1.y)) {
        return w + 16;
    }
    if (open_at(sea, w, n1.x, n1.y)) {
        return u + 16;
    }
    if (open_at(sea, u, x, y)) {
        return w;
    }
    if (open_at(sea, w, x, y)) {
        return u;
    }
    const ShipCell n2 = nb(sea, n1, d);
    if (open_at(sea, u, n2.x, n2.y)) {
        return w + 32;
    }
    if (open_at(sea, w, n2.x, n2.y)) {
        return u + 32;
    }
    return -1;
}

bool on_map(ShipCell c) {
    return c.x >= 0 && c.y >= 0 && c.x <= 127 && c.y <= 127;
}

}  // namespace

std::uint8_t sea_sprite(const City& city, int x, int y) {
    return sea_at({.net = *city.net}, x, y);
}

bool open_sea(const City& city, int d, int x, int y) {
    return open_at({.net = *city.net}, d, x, y);
}

int shore_direction(int side) {
    static constexpr std::array<int, 4> kDir{5, 3, 7, 1};
    return kDir[static_cast<std::size_t>(side & 3)];
}

int ship_route(const City& city, int x, int y, int d) {
    return route_at({.net = *city.net}, x, y, d);
}

std::vector<transport::Cell> ship_lane(const transport::Network& net, int x, int y, int d) {
    const Sea sea{.net = net, .pillars_free = true};
    const int route = route_at(sea, x, y, d);
    if (route < 0) {
        return {};
    }
    const int course = route & 7;
    const int out = (course + 4) & 7;
    const int k = route >> 4;
    std::vector<transport::Cell> cells;
    const auto add = [&cells](ShipCell c) {
        if (on_map(c)) {
            cells.push_back({.x = c.x, .y = c.y});
        }
    };
    const auto line = [&](ShipCell c) {  // from c in direction `out` to the map edge
        for (int n = 0; n < 128 && on_map(c); ++n) {
            add(c);
            c = nb(sea, c, out);
        }
    };
    ShipCell c{.x = static_cast<std::int16_t>(x), .y = static_cast<std::int16_t>(y)};
    // The docking band: the middle cell runs from the dock to the entry E = dock + (k + 1) d (41ce:012a), the ship's
    // three cells lie along its course; the lane the route tested starts k cells out (41ce:0254).
    for (int n = 0; n <= k + 1; ++n) {
        if (n == k) {
            line(c);
        }
        add(nb(sea, c, course));
        add(c);
        add(nb(sea, c, out));
        if (n == k + 1) {
            line(c);  // the ship's own way in and out runs one cell further out than the tested lane
        } else {
            c = nb(sea, c, d);
        }
    }
    return cells;
}

std::vector<bool> ship_lanes(const transport::Network& net, const Ships& ships) {
    std::vector<bool> mask(static_cast<std::size_t>(transport::kMapSize) * transport::kMapSize, false);
    for (const ShipRecord& r : ships.records) {
        if (r.active != 1) {
            continue;
        }
        for (const transport::Cell c : ship_lane(net, r.dock.x, r.dock.y, r.dir)) {
            mask[transport::MapLayers::index(c.x, c.y)] = true;
        }
    }
    return mask;
}

int clear_ship_lane(transport::Network& net, int x, int y, int d) {
    int n = 0;
    for (const transport::Cell c : ship_lane(net, x, y, d)) {
        if (transport::remove_project_pillar(net, c.x, c.y)) {
            ++n;
        }
    }
    if (n > 0) {
        OA4_LOG_INFO("city", "port at dock ({}, {}): {} Super Project pillar(s) on the ship lane removed (Modern)", x,
                     y, n);
    }
    return n;
}

int ship_plan(const City& city, ShipRecord& r) {
    const int route = ship_route(city, r.dock.x, r.dock.y, r.dir);
    if (route < 0) {
        return -1;
    }
    r.in_dir = static_cast<std::int16_t>(route & 7);
    const int out = (route + 4) & 7;
    ShipCell c = nb(city, r.dock, r.dir);
    for (int n = route >> 4; n > 0; --n) {
        c = nb(city, c, r.dir);
    }
    r.entry = c;
    for (int n = 0;;) {
        c = nb(city, c, out);
        if (c.x < 0 || c.y < 0 || c.x > 127 || c.y > 127 || ++n >= 128) {
            break;
        }
    }
    r.edge = c;
    return c.y;
}

int ship_add(const City& city, GameState& state, int x, int y, int d) {
    Ships& s = state.ships;
    for (std::size_t i = 0;; ++i) {
        if (i == s.records.size()) {
            // #363: a port beyond the five records gets one of its own (the save sidecar keeps it).
            if (!city.net->rules.tweak.more_ports || s.records.size() >= kMaxShipRecords) {
                break;
            }
            s.records.emplace_back();
        }
        ShipRecord& r = s.records[i];
        if (r.active != 0) {
            continue;
        }
        r.active = 1;
        r.dock = {.x = static_cast<std::int16_t>(x), .y = static_cast<std::int16_t>(y)};
        r.cargo = 1;
        r.dir = static_cast<std::int16_t>(d);
        (void)ship_plan(city, r);
        OA4_LOG_DEBUG("city", "ship record {}: dock ({}, {}) direction {}, entry ({}, {}), edge ({}, {})", i, x, y, d,
                      r.entry.x, r.entry.y, r.edge.x, r.edge.y);
        return static_cast<int>(i);
    }
    OA4_LOG_DEBUG("city", "port at dock ({}, {}): all {} ship records in use, no ship", x, y, s.records.size());
    return -1;
}

void ships_remove(GameState& state, int x, int y) {
    Ships& s = state.ships;
    for (std::size_t i = 0; i < s.records.size(); ++i) {
        ShipRecord& r = s.records[i];
        if (r.dock.x == x && r.dock.y == y) {
            r.active = 0;
            if (s.current == static_cast<int>(i)) {
                Voyage::leave_ships(s);  // even when no trip is under way (the original does the same)
            }
        }
    }
    // #363: free records beyond the original's five go away from the end (not the one of the ship under way).
    while (s.records.size() > kShipRecords && s.records.back().active == 0 &&
           s.current != static_cast<int>(s.records.size() - 1)) {
        s.records.pop_back();
    }
}

void ships_tick(City& city, GameState& state) {
    if (state.sub_tick != kShipSubTick) {
        return;
    }
    Ships& s = state.ships;
    if (s.phase < kApproach) {
        if (state.hour == kStartHour) {
            start_next(city, s);
        }
        return;
    }
    if (s.current < 0 || std::cmp_greater_equal(s.current, s.records.size())) {
        OA4_LOG_ERROR("city", "ship record index {} outside 0..{} (phase {}); the ship stops", s.current,
                      s.records.size() - 1, s.phase);
        return;
    }
    Voyage v(city, state);
    switch (s.phase) {
        case kApproach:
            v.cruise();
            v.draw();
            if (v.on_dock_line()) {
                s.phase = kDocking;
                s.hours = 0;
            }
            break;
        case kDocking:
            if (v.dock_step()) {
                s.phase = kDocked;
                s.hours = 0;
            }
            break;
        case kDocked:
            if (s.hours == 0) {
                v.turn();
                v.trade();
                ++s.hours;
            } else if (++s.hours > kDockHours) {
                s.phase = kUndocking;
                s.hours = 0;
            }
            break;
        case kUndocking:
            if (v.undock_step()) {
                s.phase = kLeaving;
                s.hours = 0;
            }
            break;
        case kLeaving:
            v.cruise();
            v.draw();
            if (v.gone()) {
                s.phase = kIdle;
                s.hours = 0;
            }
            break;
        default:
            return;  // the original ignores other values
    }
    // The original's arrival / departure sound (4820:0386 / 0388 when the ship is in view) is an empty routine.
    if (v.gone()) {
        s.phase = kIdle;
        s.hours = 0;
    }
}

}  // namespace oa4::sim::city
