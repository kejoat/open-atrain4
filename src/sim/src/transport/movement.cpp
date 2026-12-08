#include "oa4/sim/transport/movement.hpp"

#include <algorithm>
#include <cstdlib>

#include "oa4/core/log.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/mod_hooks.hpp"

namespace oa4::sim::transport {
namespace {

// DGROUP tables (transport.md 3.3, 3.4, 4.4, 4.6, 5.1).
constexpr std::uint32_t kRouteRail = 0x37D8;
constexpr std::uint32_t kRouteSlope = 0x3AD8;
constexpr std::uint32_t kRouteRail2 = 0x3618;
constexpr std::uint32_t kRouteStation = 0x35F8;
constexpr std::uint32_t kRouteCrossingOpen = 0x3B20;
constexpr std::uint32_t kRouteCrossingClosed = 0x3B30;
constexpr std::uint32_t kRouteRoad = 0x3688;
constexpr std::uint32_t kRouteRoad2 = 0x3638;
constexpr std::uint32_t kRouteMonorail = 0x36D8;
constexpr std::uint32_t kSlopeSignRail = 0x495E;
constexpr std::uint32_t kSlopeSignRoad = 0x494E;
constexpr std::uint32_t kT40 = 0x3B40;
constexpr std::uint32_t kT58 = 0x3B58;
constexpr std::uint32_t kT5C = 0x3B5C;
constexpr std::uint32_t kT60 = 0x3B60;
constexpr std::uint32_t kT74 = 0x3B74;
constexpr std::uint32_t kT7C = 0x3B7C;
constexpr std::uint32_t kTC4 = 0x3AC4;
constexpr std::uint32_t kDistanceFactor = 0x4B04;
constexpr std::uint32_t kProfile1 = 0x395E;
constexpr std::uint32_t kProfile2 = 0x3976;

constexpr int kStationCells = 7;
constexpr int kDayTurns = 144;               // 24 h x 6 turns
constexpr std::uint8_t kNews3Countdown = 1;  // DS:0x556F[3], German build

unsigned piece_sprite_code(const Network& net, unsigned slot, unsigned j, const Car& car, std::uint8_t t, int d, int r);
int stock_level(Network& net, int x, int y, int level, int q, bool take);

bool is_slope(int kind) noexcept {
    return kind == kKindRailSlope || kind == kKindRoadSlope;
}

std::int16_t w16(std::int32_t v) noexcept {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::uint32_t>(v)));
}

int height_flags(const Network& net, int x, int y) {
    return MapLayers::inside(x, y) ? net.map.height_flags(x, y) : 0;
}

bool same_place(const Car& c, int x, int y, std::uint8_t level) {
    return c.x == x && c.y == y && c.level == level;
}

StopTable& stop_table(Network& net, unsigned slot) {
    return is_bus_slot(slot) ? net.bus_stops : net.stations;
}

// PB field of a bus at a road junction (3.5); -1 when the cell has no record.
int pb_field(const Network& net, int x, int y, int level, unsigned slot, int r) {
    for (std::size_t i = 0; i < kPbRecords; ++i) {
        const std::size_t o = i * kPbBytes;
        if (net.pb[o] == 0) {
            break;
        }
        if (net.pb[o] == x && net.pb[o + 1] == y && net.pb[o + 2] == level) {
            const std::uint8_t b = pb_field_byte(net, i, slot);  // buses 21..30 (#377): ExtraBuses
            return (b >> static_cast<unsigned>(((r & 7) / 2) * 2)) & 3;
        }
    }
    return -1;
}

int junction_direction(const Network& net, unsigned slot, int cls, int x, int y, int level, std::uint8_t t, int r) {
    const int base = r & 7;
    if (!is_bus_slot(slot)) {
        if (ap_choice(net, x, y, level, slot) == 1) {
            return (t < 0x58 ? base + 1 : base - 1) & 7;
        }
        return base;
    }
    const int field = pb_field(net, x, y, level, slot, r);
    const int wanted = field == 1 ? base + 2 : field == 2 ? base - 2 : base;
    for (const int c : {wanted, base, base + 2, base - 2}) {
        if (road_can_enter(net, x, y, level, c & 7, cls)) {
            return c & 7;
        }
    }
    return base;
}

void move_cars(Vehicle& v, const Position& p) {
    for (std::size_t j = kCarsMax - 1; j > 0; --j) {
        v.cars[j] = v.cars[j - 1];
        v.sprite_codes[j] = v.sprite_codes[j - 1];
    }
    for (std::size_t j = v.dirs.size() - 1; j > 0; --j) {
        v.dirs[j] = v.dirs[j - 1];
    }
    v.cars[0] = {.x = static_cast<std::uint8_t>(p.x), .y = static_cast<std::uint8_t>(p.y), .level = p.level};
    v.dirs[0] = static_cast<std::uint8_t>(p.d & 7);
    v.state = static_cast<std::uint8_t>(VehicleState::running);
}

void close_crossings_ahead(Network& net, unsigned slot) {
    Position p = head_position(net.vehicles[slot]);
    for (int i = 0; i < 4; ++i) {
        const int r = follow(net, slot, p, FollowMode::look_ahead);
        if (r == kCrossingAhead) {
            const int level = p.level & 15;
            const std::uint8_t t = net.map.track_sprite(p.x, p.y, level);
            if (t == 0x85 || t == 0x87) {
                OA4_LOG_TRACE("transport", "slot {} closes crossing ({}, {}) L{}", slot, p.x, p.y, level);
                (void)net.map.set_track_sprite(p.x, p.y, level, static_cast<std::uint8_t>(0x88 + (t & 3U)));
            }
        } else if (r != kMoved) {
            break;
        }
    }
}

void portal_arrival(Network& net, GameState& state, unsigned slot) {
    reverse(net, slot);
    Vehicle& v = net.vehicles[slot];
    const unsigned n = v.n();
    if ((v.flags & kFlagFreight) == 0) {
        const std::int16_t d = demand(net, state, v.cars[0].x, v.cars[0].y);
        const auto cap = static_cast<std::uint16_t>(net.tables.capacity(v.model));
        const int sum = d * static_cast<int>(net.city.size_class) * 2 + cap;
        // Kept in 16 bits and compared unsigned: a negative sum gives a full train (quirk 18).
        auto p = net.rules.fix.signed_demand ? static_cast<std::uint16_t>(std::max(sum, 0))
                                             : static_cast<std::uint16_t>(sum);
        p = std::min({p, static_cast<std::uint16_t>(cap * v.cars_n * 2),  // raw car count byte (1.12)
                      static_cast<std::uint16_t>(net.rules.params.max_passengers)});
        v.load = static_cast<std::uint8_t>(p / 10);
    } else {
        v.load = static_cast<std::uint8_t>(v.load != 0 ? 0 : n - 1);
        // tweak.freight_stop_control (#200): material bought outside the map counts from the portal.
        if (is_train_slot(slot)) {
            FreightStops::Origin& o = net.freight.origin[slot];
            o = {};
            if (freight_stops_on(net.rules) && v.load != 0) {
                o = {.x = v.cars[0].x, .y = v.cars[0].y, .set = true};
            }
        }
    }
    v.last_x = v.cars[0].x;
    v.last_y = v.cars[0].y;
    v.countdown = static_cast<std::uint8_t>(128 / (net.city.size_class + 1) + 127);
    v.flags = static_cast<std::uint8_t>(v.flags | kFlagOutside);
    ++net.counters.portal_arrivals;
    OA4_LOG_DEBUG("transport", "slot {} drained into portal ({}, {}): load {} countdown {}", slot, v.last_x, v.last_y,
                  v.load, v.countdown);
}

// Returns the income booked (0 when loading). The original's rule (4.6): an empty train picks up n - 1 units, a loaded
// one delivers everything it can. tweak.freight_stop_control (#200, 4.6a) adds the train's settings for this station
// and pays a delivery by the distance from the pick-up place instead of the last stop.
std::int32_t freight_exchange(Network& net, GameState& state, unsigned slot, std::size_t st, int f) {
    Vehicle& v = net.vehicles[slot];
    const Cell c = neighbour(net.tables, net.stations.x(st), net.stations.y(st), net.stations.orientation(st));
    const int level = v.cars[0].level;  // the head's level byte after the move (4390:0b9b)
    const int n = static_cast<int>(v.n());
    const int old = v.load;
    const bool control = freight_stops_on(net.rules) && is_train_slot(slot);
    FreightStops::Origin no_origin{};
    FreightStops::Origin& origin = is_train_slot(slot) ? net.freight.origin[slot] : no_origin;
    const std::uint8_t blocked = control && st < kStationCount ? net.freight.blocked[slot][st] : 0;
    const bool may_load = (blocked & FreightStops::kNoLoad) == 0;
    const bool may_unload = (blocked & FreightStops::kNoUnload) == 0;
    if (!control) {
        origin = {};  // switched off: no pick-up place survives to a later switch-on
    }
    // Never both at one stop: an empty train loads, a loaded one delivers; where it may not deliver, a load-only stop
    // tops it up to n - 1.
    if (old == 0) {
        if (may_load) {
            const int not_taken = material_exchange(net, c.x, c.y, level, n - 1, true);
            v.load = static_cast<std::uint8_t>((n - 1) - not_taken);
        }
    } else if (may_unload) {
        v.load = static_cast<std::uint8_t>(material_exchange(net, c.x, c.y, level, old, false));
    } else if (may_load && old < n - 1) {
        const int room = (n - 1) - old;
        const int not_taken = material_exchange(net, c.x, c.y, level, room, true);
        v.load = static_cast<std::uint8_t>(old + (room - not_taken));
    }
    if (control && blocked != 0) {
        OA4_LOG_TRACE("transport", "slot {} at station {}: freight setting {} (load {} -> {})", slot, st, blocked, old,
                      v.load);
    }
    int delta = 0;
    std::int32_t income = 0;
    if (v.load > old) {
        delta = v.load - old;
        vehicle_book_expense(net, state, slot, Category::trains, (2 * delta) / money_divisor(net.rules.params));
        if (control && !origin.set) {
            origin = {.x = static_cast<std::uint8_t>(net.stations.x(st)),
                      .y = static_cast<std::uint8_t>(net.stations.y(st)),
                      .set = true};
        }
    } else if (v.load < old) {
        delta = old - v.load;
        if (control && origin.set) {
            const int dist =
                std::min(24, (std::abs(origin.x - net.stations.x(st)) + std::abs(origin.y - net.stations.y(st))) / 4);
            const int from_last = f;
            f = net.tables.u8(kDistanceFactor + static_cast<std::uint32_t>(dist)) / 5;
            OA4_LOG_TRACE("transport", "slot {}: delivery paid from the pick-up ({}, {}): f {} instead of {}", slot,
                          origin.x, origin.y, f, from_last);
        }
        std::uint32_t b = 0;
        if (net.rules.fix.freight_income) {
            b = static_cast<std::uint32_t>(net.tables.fare(v.model)) * static_cast<unsigned>(delta) *
                static_cast<unsigned>(f);
        } else {  // two 16-bit products (quirk 5)
            const auto a = static_cast<std::uint16_t>(net.tables.fare(v.model) * static_cast<unsigned>(delta));
            b = static_cast<std::uint16_t>(a * static_cast<unsigned>(f));
        }
        const auto d = static_cast<std::uint32_t>(money_divisor(net.rules.params));  // >> 2 in DM (#274)
        income = hooks::filter(net.rules, HookId::vehicle_revenue, static_cast<std::int32_t>((b / 150) / d),
                               {slot, static_cast<std::int64_t>(st), delta}, state);
        vehicle_book_income(net, state, slot, Category::trains, income);
        if (v.load == 0) {
            origin = {};
        }
    }
    if (delta != 0) {
        net.stations.add_stat(st, kStatFreight, static_cast<std::uint32_t>(delta), net.rules.fix.station_stat_cap);
        net.stations.add_stat(st, kStatGrowth, static_cast<std::uint32_t>(delta), net.rules.fix.station_stat_cap);
        ++net.counters.freight_transfers;
    }
    // Every freight stop does stat(8) += 0: not a no-op once the value is >= 32,768 (4.6 creep).
    net.stations.add_stat(st, kStatRevenue, 0, net.rules.fix.station_stat_cap);
    return income;
}

// Returns the revenue R (trains book R / 4).
std::int32_t unload_passengers(Network& net, GameState& state, unsigned slot, std::size_t st, int f) {
    Vehicle& v = net.vehicles[slot];
    StopTable& tab = stop_table(net, slot);
    const std::int32_t load = v.load;
    tab.add_stat(st, kStatGrowth, static_cast<std::uint32_t>(2 * load), net.rules.fix.station_stat_cap);
    tab.add_stat(st, kStatPassengers, static_cast<std::uint32_t>(load), net.rules.fix.station_stat_cap);
    const std::int32_t q = std::max(1, f / 4);
    // Trains: R / 4 in DM, / 6 dollars, / 10 pounds; buses keep R, which the floppy computes with / 130 (#274).
    const CurrencyRules& cur = currency_rules(net.rules.params.currency);
    const std::int32_t per = is_bus_slot(slot) ? cur.bus_revenue_divisor : 100;
    const std::int32_t revenue = hooks::filter(net.rules, HookId::vehicle_revenue,
                                               static_cast<std::int32_t>(net.tables.fare(v.model)) * q * load / per,
                                               {slot, static_cast<std::int64_t>(st), load}, state);
    if (is_bus_slot(slot)) {
        vehicle_book_income(net, state, slot, Category::buses, revenue);
    } else {
        vehicle_book_income(net, state, slot, Category::trains, revenue / cur.divisor);
    }
    // Trains add the undivided R (quirk 4).
    const std::int32_t stat =
        net.rules.fix.station_revenue_stat && !is_bus_slot(slot) ? revenue / cur.divisor : revenue;
    tab.add_stat(st, kStatRevenue, static_cast<std::uint16_t>(static_cast<std::uint32_t>(stat) & 0xFFFFU),
                 net.rules.fix.station_stat_cap);
    OA4_LOG_TRACE("transport", "slot {} unloads {} tens at stop {} (f {}): revenue {}", slot, load, st, f, revenue);
    v.load = 0;
    return revenue;
}

void station_stop(Network& net, GameState& state, unsigned slot, bool booked_running_cost) {
    Vehicle& v = net.vehicles[slot];
    const bool bus = is_bus_slot(slot);
    int st = -1;
    if (!bus) {
        const unsigned n = v.n();
        const unsigned m = (n - 1) / 2;
        const std::uint8_t dm = v.dirs[m];
        for (unsigned j = 0; j < n; ++j) {
            if (v.dirs[j] != dm) {
                return;
            }
        }
        if ((dm & 1U) == 0) {
            return;
        }
        st = train_station_at(net, v.cars[m]);
    } else {
        if ((v.dirs[0] & 1U) == 0) {
            return;
        }
        st = bus_stop_at(net, v.cars[0]);
    }
    if (st < 0) {
        return;
    }
    const auto ust = static_cast<std::uint32_t>(st);
    const unsigned idx = bus ? bus_index(slot) : slot;
    // 5c31 offsets: slots 50/51 read past their AS record here (quirk 3), hence the far reads. Buses 21..30 (#377)
    // have their fields in ExtraBuses.
    const bool extra = is_extra_bus_slot(slot);
    const StopFields extra_fields = extra ? stop_fields(net, slot, ust) : StopFields{};
    const auto far = [&net](std::size_t off) { return net.far_byte(static_cast<std::uint32_t>(off)); };
    const std::size_t base = bus ? kFarSb + ust * kBusStopBytes : kFarAs + ust * kStationBytes;
    const std::uint8_t nib_byte = extra ? 0 : far(base + kStopNibbles + idx / 2);
    const unsigned h = extra ? extra_fields.nibble : (idx % 2 == 0) ? (nib_byte & 15U) : (nib_byte >> 4U);
    if (h == 15) {
        OA4_LOG_TRACE("transport", "slot {} passes stop {}", slot, st);
        return;
    }
    int wait = 6;
    if (h < 12) {
        const unsigned pm = extra ? extra_fields.pm : (far(base + kStopPm + idx / 8) >> (idx % 8)) & 1U;
        const int departure = static_cast<int>((pm * 12 + h) * 6);
        const int now = state.hour * 6 + state.sub_tick / 52;
        wait = now < departure ? departure - now : departure - now + kDayTurns;
    } else if (h != 14 && !net.rules.fix.schedule_12_13) {
        // 12/13 (quirk 2): the original uses a stale stack word - the head's slope sub-step (0 on flat track), or 231
        // when this very move booked the running cost. Tested for trains only; buses use the same rule here.
        wait = booked_running_cost ? 231 : v.cars[0].level >> 4U;
        OA4_LOG_DEBUG("transport", "slot {} at stop {}: schedule nibble {} leaves the stop length open, stale value {}",
                      slot, st, h, wait);
    }
    StopTable& tab = stop_table(net, slot);
    const std::size_t sti = ust;
    const int sx = tab.x(sti);
    const int sy = tab.y(sti);
    const int dist = std::min(24, (std::abs(v.last_x - sx) + std::abs(v.last_y - sy)) / 4);
    const int f = net.tables.u8(kDistanceFactor + static_cast<std::uint32_t>(dist)) / 5;
    v.last_x = static_cast<std::uint8_t>(sx);
    v.last_y = static_cast<std::uint8_t>(sy);
    v.state = static_cast<std::uint8_t>(wait < 7 ? VehicleState::stop_short : VehicleState::stop_long);
    v.countdown = static_cast<std::uint8_t>(wait);
    v.station = static_cast<std::uint8_t>(st);
    ++net.counters.arrivals;

    // The TURN bit: slots 50 / 51 read the bus-stop table here (their index is >= 30), as in the original.
    const std::size_t turn_base = is_train_slot(slot) ? kFarAs + ust * kStationBytes : kFarSb + ust * kBusStopBytes;
    const unsigned tidx = is_train_slot(slot) ? slot : slot - kFirstBusSlot;
    const bool turn =
        extra ? extra_fields.turn != 0 : ((far(turn_base + kStopTurn + tidx / 8) >> (tidx % 8)) & 1U) != 0;

    const std::int32_t unloaded = v.load;
    const std::int32_t revenue = is_freight_model(v.model) ? freight_exchange(net, state, slot, sti, f)
                                                           : unload_passengers(net, state, slot, sti, f);
    hooks::emit(net.rules, HookId::vehicle_arrived, {slot, st, unloaded, revenue});
    OA4_LOG_DEBUG("transport", "slot {} stops at {} {} for {} turns (d {} f {}, turn {})", slot,
                  bus ? "bus stop" : "station", st, wait, dist, f, turn);
    if (turn) {
        reverse(net, slot);
    } else if (!bus) {
        const unsigned n = v.n();
        const int steps = n == 2 ? 2 : (n == 3 || n == 4) ? 1 : 0;
        Position p = head_position(v);
        for (int i = 0; i < steps; ++i) {
            const Cell c = neighbour(net.tables, p.x, p.y, p.d);
            p.x = c.x;
            p.y = c.y;
        }
        if (follow(net, slot, p, FollowMode::look_ahead) == kDeadEnd) {
            reverse(net, slot);  // terminus
        }
    }
}

void board_passengers(Network& net, GameState& state, unsigned slot) {
    Vehicle& v = net.vehicles[slot];
    StopTable& tab = stop_table(net, slot);
    const std::size_t st = v.station;
    if (st >= tab.count()) {
        OA4_LOG_ERROR("transport", "slot {} boards at stop {} but the table has {} records; skipped", slot, st,
                      tab.count());
        return;
    }
    // D is the u16 of the demand; buses halve it with a logical shift (4390:022f), so a negative demand stays large.
    auto d = static_cast<std::uint16_t>(demand(net, state, v.cars[0].x, v.cars[0].y));
    if (is_bus_slot(slot)) {
        if (net.rules.fix.signed_demand) {
            d = static_cast<std::uint16_t>(std::max(static_cast<std::int16_t>(d) / 2, 0));
        } else {
            d = static_cast<std::uint16_t>(d >> 1U);
        }
    } else if (net.rules.fix.signed_demand && static_cast<std::int16_t>(d) < 0) {
        d = 0;
    }
    const unsigned last = tab.byte(st, kStopLastHour);
    unsigned f = 12;
    if (last != 0) {
        f = std::clamp<unsigned>(static_cast<std::uint16_t>(state.hour - last), 2U, 12U);
    }
    auto p = static_cast<std::uint16_t>(static_cast<std::uint16_t>(f * d) / 12U);
    tab.set_byte(st, kStopLastHour, static_cast<std::uint8_t>(state.hour));
    const auto cap = static_cast<std::uint16_t>(net.tables.capacity(v.model) * v.cars_n * 2);  // raw byte (1.12)
    p = std::min({p, cap, static_cast<std::uint16_t>(net.rules.params.max_passengers)});
    v.load = static_cast<std::uint8_t>(p / 10);
    // Category 0 also for buses (quirk 5).
    const Category cat = net.rules.fix.boarding_cost_category && is_bus_slot(slot) ? Category::buses : Category::trains;
    vehicle_book_expense(net, state, slot, cat, (2 * (v.load / 10)) / money_divisor(net.rules.params));
    tab.add_stat(st, kStatPassengers, v.load, net.rules.fix.station_stat_cap);
    ++net.counters.boardings;
    OA4_LOG_TRACE("transport", "slot {} boards at stop {}: demand {} f {} -> load {}", slot, st, d, f, v.load);
}

void move_one_cell(Network& net, GameState& state, unsigned slot, const Position& p, int r) {
    Vehicle& v = net.vehicles[slot];
    ++v.run_counter;
    bool booked_running_cost = false;
    if (v.run_counter >= net.rules.params.running_cost_interval) {
        v.run_counter = 0;
        booked_running_cost = true;
        // The car count byte as it is (not n()): a stray city write can leave 0 there (city-and-market.md 1.12).
        const auto n = static_cast<std::int32_t>(v.cars_n);
        const bool bus = is_bus_slot(slot);
        // Trains: 4 n / 4 in the German code, 4 n / 6 and 4 n / 10 in the US and floppy builds (#274).
        const std::int32_t train = 4 * net.rules.params.running_cost_train * n / money_divisor(net.rules.params);
        const std::int32_t cost = hooks::filter(net.rules, HookId::vehicle_running_cost,
                                                bus ? net.rules.params.running_cost_bus * n : train, {slot, n}, state);
        vehicle_book_expense(net, state, slot, bus ? Category::buses : Category::trains, cost);
    }
    const Car vacated = v.cars[v.n() - 1];
    move_cars(v, p);
    ++net.counters.moves;
    if (r == kPortal) {
        portal_arrival(net, state, slot);
    } else {
        v.flags = static_cast<std::uint8_t>(v.flags & ~kFlagOutside);
        station_stop(net, state, slot, booked_running_cost);
    }
    update_sprite_codes(net, slot);
    if (uses_crossings(net.vehicles[slot].model)) {
        const int level = vacated.level & 15;
        const std::uint8_t t = net.map.track_sprite(vacated.x, vacated.y, level);
        if (net.tables.track_kind(t) == kKindCrossingClosed) {
            OA4_LOG_TRACE("transport", "slot {} reopens crossing ({}, {}) L{}", slot, vacated.x, vacated.y, level);
            (void)net.map.set_track_sprite(vacated.x, vacated.y, level, static_cast<std::uint8_t>(0x84 + (t & 3U)));
        }
    }
}

void blocked(Network& net, GameState& state, unsigned slot, int r) {
    Vehicle& v = net.vehicles[slot];
    // The original raises news 3 on every blocked turn at 8:00 but shows it only while its mark is clear (4.7).
    if (state.hour == 8 && !net.news3_shown) {
        hooks::post(net.news, net.rules,
                    {.kind = EventKind::transport_news, .a = 3, .b = static_cast<std::int32_t>(slot)});
        net.news3_shown = true;
        net.news3_countdown = kNews3Countdown;
    }
    v.state = static_cast<std::uint8_t>(VehicleState::blocked);
    ++net.counters.blocked_turns;
    OA4_LOG_TRACE("transport", "slot {} blocked ({}) at ({}, {})", slot, r, v.cars[0].x, v.cars[0].y);
}

}  // namespace

int vehicle_class(unsigned model) noexcept {
    if (model >= 53) {
        return kClassProject;
    }
    if (model >= 43) {
        return kClassRoad;
    }
    if (model == 31 || model == 32) {
        return kClassMonorail;
    }
    return kClassRail;
}

Cell neighbour(const Tables& tables, int x, int y, int d) {
    d &= 7;
    return {.x = x + tables.dx(y & 1, d), .y = y + tables.dy(d)};
}

int route_next(const Tables& tables, int cls, std::uint8_t t, int d) {
    d &= 7;
    const int k = tables.track_kind(t);
    const int ti = t;
    const auto entry = [&](std::uint32_t base, int index) -> int {
        if (index < 0) {
            return -1;
        }
        return tables.i8(base + static_cast<std::uint32_t>(8 * index + d));
    };
    if (cls == kClassProject) {
        if (k == kKindRailSlope || k == kKindRail2) {
            return -1;
        }
        cls = kClassRail;
        if (k != kKindRail && k != kKindRailHalf && k != kKindStation && k != kKindStation2 && k != kKindCrossingOpen &&
            k != kKindCrossingClosed) {
            return -1;
        }
    }
    if (cls == kClassRail || cls == kClassRoad) {
        if (k == kKindCrossingOpen) {
            return entry(kRouteCrossingOpen, (ti - 0x84) / 2);
        }
        if (k == kKindCrossingClosed) {
            return entry(kRouteCrossingClosed, (ti - 0x88) / 2);
        }
    }
    switch (cls) {
        case kClassRail:
            switch (k) {
                case kKindRail:
                case kKindRailHalf:
                    return entry(kRouteRail, ti);
                case kKindRailSlope:
                    return entry(kRouteSlope, (ti - 0x70) / 2);
                case kKindRail2:
                    return entry(kRouteRail2, ti);
                case kKindStation:
                case kKindStation2:
                    return entry(kRouteStation, ti);
                default:
                    return -1;
            }
        case kClassRoad:
            switch (k) {
                case kKindRoad:
                    return entry(kRouteRoad, ti);
                case kKindRoad2:
                    return entry(kRouteRoad2, ti);
                case kKindRoadSlope:
                    return entry(kRouteSlope, (ti - 0x74) / 2);
                default:
                    return -1;
            }
        case kClassMonorail:
            return k == kKindMonorail ? entry(kRouteMonorail, ti) : -1;
        default:
            return -1;
    }
}

int slope_sign(const Tables& tables, int kind, std::uint8_t t, int d) {
    const auto off = static_cast<std::uint32_t>(4 * t + (d & 7) / 2);
    if (kind == kKindRailSlope) {
        return tables.i8(kSlopeSignRail + off);
    }
    if (kind == kKindRoadSlope) {
        return tables.i8(kSlopeSignRoad + off);
    }
    return 0;
}

bool road_can_enter(const Network& net, int x, int y, int level, int d, int cls) {
    const Cell c = neighbour(net.tables, x, y, d);
    std::uint8_t t = net.map.track_sprite(c.x, c.y, level);
    const int k = net.tables.track_kind(t);
    bool ok = k == kKindRoad || k == kKindRoad2 || k == kKindCrossingOpen || k == kKindCrossingClosed ||
              (k == kKindRoadSlope && height_flags(net, c.x, c.y) == 0);
    if (!ok && level > 0) {
        const std::uint8_t below = net.map.track_sprite(c.x, c.y, level - 1);
        if (net.tables.track_kind(below) == kKindRoadSlope && height_flags(net, c.x, c.y) == 3) {
            ok = true;
            t = below;
        }
    }
    return ok && route_next(net.tables, cls, t, d) != -1;
}

namespace {

// The block sum s of transport.md 5.1, before the economy factor and the two integer divisions.
std::int16_t demand_sum(const Network& net, const GameState& state, int x, int y) {
    const int bx = std::clamp(x, 0, kMapSize - 1) / 8;
    const int by = std::clamp(y, 0, kMapSize - 1) / 8;
    const auto b = static_cast<std::size_t>(by * 16 + bx);
    const int a_lo = net.city.a[b] & 15;
    const int b_hi = net.city.a[b] >> 4;
    const int c_sum = (net.city.b[b] & 15) + (net.city.b[b] >> 4);
    const unsigned hour = std::min<unsigned>(state.hour, 23U);
    const int h1 = net.tables.i8(kProfile1 + hour);
    const int h2 = net.tables.i8(kProfile2 + hour);
    if (state.day_type == 0) {
        return w16((h1 * b_hi) / 5 + (h2 * b_hi) / 5 + h1 * c_sum + h2 * a_lo);
    }
    return w16((h1 * c_sum) / 5 + (h1 + h2) * b_hi + (h2 * a_lo) / 5);
}

}  // namespace

std::int16_t demand(const Network& net, const GameState& state, int x, int y) {
    const std::int16_t s = demand_sum(net, state, x, y);
    const int factor = state.economy_index / 10 + 13;
    return static_cast<std::int16_t>(w16(factor * w16(s / 4)) / 20);
}

std::int32_t demand_fine(const Network& net, const GameState& state, int x, int y) {
    return (state.economy_index / 10 + 13) * static_cast<std::int32_t>(demand_sum(net, state, x, y));
}

Position head_position(const Vehicle& v) {
    return {.x = v.cars[0].x, .y = v.cars[0].y, .level = v.cars[0].level, .d = v.dirs[0] & 7};
}

int vehicle_at(const Network& net, int x, int y, int level, unsigned skip_slot) {
    for (unsigned s = 0; s < kAllSlots; ++s) {
        const Vehicle& v = net.vehicles[s];
        if (!v.on_map() || s == skip_slot) {
            continue;
        }
        for (unsigned j = 0; j < v.n(); ++j) {
            if (v.cars[j].x == x && v.cars[j].y == y && (v.cars[j].level & 15) == level) {
                return static_cast<int>(s);
            }
        }
    }
    return -1;
}

int ap_choice(const Network& net, int x, int y, int level, unsigned slot) {
    for (std::size_t i = 0; i < kApRecords; ++i) {
        const std::size_t o = i * kApBytes;
        if (net.ap[o] == 0) {
            break;
        }
        if (net.ap[o] == x && net.ap[o + 1] == y && net.ap[o + 2] == level) {
            // Slots 50/51 read past the 7-byte record (quirk 3), hence the far read.
            return (net.far_byte(kFarAp + static_cast<std::uint32_t>(o + 3 + slot / 8)) >> (slot % 8)) & 1;
        }
    }
    return -1;
}

int follow(const Network& net, unsigned slot, Position& p, FollowMode mode) {
    const Vehicle& v = net.vehicles[slot];
    const Tables& tb = net.tables;
    int level = p.level & 15;
    int a = p.level >> 4;
    const int d = p.d & 7;

    const std::uint8_t t0 = net.map.track_sprite(p.x, p.y, level);
    const int k0 = tb.track_kind(t0);
    if (k0 == kKindPortal && (v.flags & kFlagOutside) == 0) {
        if (v.cars_n == 0) {
            // Car n - 1 = car -1: the record bytes -1..1 (the previous slot's last byte, flags, model) as x, y and
            // level byte, so the train drains into the portal forever (a car count of 0 comes from a stray city
            // write, city-and-market.md 1.12; verified: Vancouver lock-step, slot 50, 5 July year 1).
            const std::uint8_t before = net.far_byte(kFarAt + static_cast<std::uint32_t>(slot * kVehicleBytes) - 1U);
            return before == p.x && v.flags == p.y && v.model == p.level ? kPortal : kMoved;
        }
        return same_place(v.cars[v.n() - 1], p.x, p.y, p.level) ? kPortal : kMoved;
    }
    const Cell c = neighbour(tb, p.x, p.y, d);
    bool skip_adjust = false;
    if (is_slope(k0) && slope_sign(tb, k0, t0, d) > 0 && a == 4) {
        a = 0;
        ++level;  // top of the slope reached
    } else {
        const std::uint8_t tn = net.map.track_sprite(c.x, c.y, level);
        const int kn = tb.track_kind(tn);
        if (kn == kKindNone && level > 0 && height_flags(net, c.x, c.y) == 3 &&
            is_slope(tb.track_kind(net.map.track_sprite(c.x, c.y, level - 1)))) {
            a = 4;
            --level;
            skip_adjust = true;
        } else if (is_slope(k0) && is_slope(kn) && slope_sign(tb, k0, t0, d) != slope_sign(tb, kn, tn, d)) {
            return kDeadEnd;
        }
    }
    const std::uint8_t t1 = net.map.track_sprite(c.x, c.y, level);
    const int k1 = tb.track_kind(t1);
    if (!skip_adjust) {
        if (is_slope(k1)) {
            a += slope_sign(tb, k1, t1, d);
            if (a < 1) {
                a = 4;
                --level;
            } else if (a > 4) {
                a = 1;
                ++level;
            }
        } else {
            if (a > 1) {
                ++level;
            }
            a = 0;
        }
    }
    level = std::clamp(level, 0, kDrLevels - 1);
    const auto out_level = static_cast<std::uint8_t>(a * 16 + level);
    const auto set_out = [&](int nd) {
        p.x = c.x;
        p.y = c.y;
        p.level = out_level;
        p.d = nd & 7;
    };
    if (k1 == kKindPortal) {
        set_out(d);
        return kMoved;
    }
    if (k1 < 1) {
        return kDeadEnd;
    }
    if (mode == FollowMode::move) {
        if (is_bus_slot(slot) && t1 >= 0x88 && t1 <= 0x8B) {
            return kBlocked;
        }
        const int other =
            net.rules.fix.no_self_block ? vehicle_at(net, c.x, c.y, level, slot) : vehicle_at(net, c.x, c.y, level);
        if (other >= 0) {
            const bool self_blocked = v.state == static_cast<std::uint8_t>(VehicleState::blocked);
            const bool other_blocked =
                net.vehicles[static_cast<std::size_t>(other)].state == static_cast<std::uint8_t>(VehicleState::blocked);
            return (self_blocked || !other_blocked) ? kBlocked : kBlockedByBlocked;
        }
    } else if (t1 >= 0x84 && t1 <= 0x87) {
        set_out(d);
        return kCrossingAhead;
    }
    const int cls = vehicle_class(v.model);
    const int r = route_next(tb, cls, t1, d);
    if (r == -1) {
        return kDeadEnd;
    }
    int nd = r & 7;
    if (r / 16 == 2) {
        nd = junction_direction(net, slot, cls, c.x, c.y, level, t1, r);
    }
    set_out(nd);
    return kMoved;
}

int train_station_at(const Network& net, const Car& car) {
    const StopTable& as = net.stations;
    for (std::size_t s = 0; s < as.count(); ++s) {
        if (!as.active(s)) {
            break;
        }
        int x = as.x(s);
        int y = as.y(s);
        const int dir = as.orientation(s);
        for (int j = 0; j < kStationCells; ++j) {
            const Cell c = neighbour(net.tables, x, y, dir);
            x = c.x;
            y = c.y;
            // Quirk 1: shift of j % 4 instead of 2 (j % 4), and no `& 3`: the unmasked byte is compared with 0 and 3.
            const auto ju = static_cast<unsigned>(j);
            const unsigned byte = as.byte(s, kStationTrack + ju / 4);
            const unsigned field = net.rules.fix.station_track_field ? (byte >> (2 * (ju % 4))) & 3U : byte >> (ju % 4);
            if (field == 0) {
                break;
            }
            if (field != 3 && car.x == x && car.y == y && car.level == as.level(s)) {
                return static_cast<int>(s);
            }
        }
    }
    return -1;
}

int bus_stop_at(const Network& net, const Car& car) {
    const StopTable& sb = net.bus_stops;
    for (std::size_t s = 0; s < sb.count(); ++s) {
        if (!sb.active(s)) {
            break;
        }
        const Cell c = neighbour(net.tables, sb.x(s), sb.y(s), sb.orientation(s));
        if (car.x == c.x && car.y == c.y && car.level == sb.level(s)) {
            return static_cast<int>(s);
        }
    }
    return -1;
}

void vehicle_book_income(Network& net, GameState& state, unsigned slot, Category cat, std::int32_t value) {
    economy::book_income(state, cat, value);
    Vehicle& v = net.vehicles[slot];
    v.income_today = static_cast<std::uint16_t>(v.income_today + static_cast<std::uint32_t>(value));
}

void vehicle_book_expense(Network& net, GameState& state, unsigned slot, Category cat, std::int32_t value) {
    economy::book_expense(state, cat, value);
    Vehicle& v = net.vehicles[slot];
    v.cost_today = static_cast<std::uint16_t>(v.cost_today + static_cast<std::uint32_t>(value));
}

void reverse(Network& net, unsigned slot) {
    Vehicle& v = net.vehicles[slot];
    const unsigned n = v.n();
    std::reverse(v.cars.begin(), v.cars.begin() + n);
    std::reverse(v.dirs.begin(), v.dirs.begin() + n + 1);
    for (std::uint8_t& d : v.dirs) {
        d = static_cast<std::uint8_t>((d + 4U) & 7U);
    }
    v.flags = static_cast<std::uint8_t>(v.flags ^ kFlagReversed);
    update_sprite_codes(net, slot, !net.rules.fix.reversal_sprites);
    ++net.counters.reversals;
}

std::uint8_t car_sprite_code(const Network& net, unsigned slot, unsigned j, bool after_reversal) {
    const Vehicle& v = net.vehicles[slot];
    const Tables& tb = net.tables;
    const Car& car = v.cars[j];
    const int cls = vehicle_class(v.model);
    // After a reversal the whole level byte is the level (no masking): a car on a slope cell finds no piece (4.4).
    const int lookup_level = after_reversal ? car.level : car.level & 15;
    const std::uint8_t t = net.map.track_sprite(car.x, car.y, lookup_level);
    const int d = v.dirs[j + 1] & 7;
    const int r = route_next(tb, cls, t, d);
    unsigned code = 0;
    if (r != -1) {
        code = piece_sprite_code(net, slot, j, car, t, d, r);
    }
    if (!after_reversal && (car.level >> 4U) != 0) {
        // Slope fix-up, applied after the 0xFF -> 0 step and so also when route_next gave -1.
        const unsigned base = is_train_slot(slot) ? 0x70U : 0x74U;
        code = ((code & 0xF0U) + (static_cast<unsigned>(t) - base) + 12U) & 0xFFU;
    }
    return static_cast<std::uint8_t>(code);
}

void update_sprite_codes(Network& net, unsigned slot, bool after_reversal) {
    Vehicle& v = net.vehicles[slot];
    for (unsigned j = 0; j < v.n(); ++j) {
        v.sprite_codes[j] = car_sprite_code(net, slot, j, after_reversal);
    }
}

namespace {

// The piece-dependent part of the sprite code (4.4 step 4) up to the freight and 0xFF -> 0 steps; r != -1.
unsigned piece_sprite_code(const Network& net, unsigned slot, unsigned j, const Car& car, std::uint8_t t, int d,
                           int r) {
    const Vehicle& v = net.vehicles[slot];
    const Tables& tb = net.tables;
    const int cls = vehicle_class(v.model);
    const auto c16 = static_cast<unsigned>(16 * cls);
    const auto sw = [&](unsigned idx) { return tb.u8((t >= 0x58 ? kT7C : kT74) + idx); };
    unsigned code = 0;
    if (t == 0x8E) {
        code = tb.u8(kT40 + static_cast<unsigned>((v.dirs[0] + d) / 2)) + 0x10U;
    } else if (t >= 0x50 && t <= 0x5F) {
        switch (r / 16) {
            case 0:
                code = cls == kClassRail ? tb.u8(kT40 + (t & 7U)) : tb.u8(kT40 + static_cast<unsigned>(r % 16)) + 16U;
                break;
            case 1:
                code = sw(t & 7U) + c16;
                break;
            case 2: {
                int s = ap_choice(net, car.x, car.y, car.level & 15, slot) == 1 ? 1 : 0;
                if (j > 0 && ((s == 1 && v.dirs[j] == d) || (s == 0 && v.dirs[j] != d))) {
                    s = 1 - s;
                }
                code = (s == 1 ? sw(t & 7U) : tb.u8(kT40 + (t & 7U))) + c16;
                break;
            }
            default:
                OA4_LOG_WARN("transport", "car_sprite_code: switch {:#04x} gave route value {} (slot {} car {})", t, r,
                             slot, j);
                code = 0;
                break;
        }
    } else {
        switch (cls) {
            case kClassRail:
                code = t < 0x78 ? tb.u8(kT40 + (t & 15U)) : tb.u8(kT40 + ((t & 6U) | 1U));
                break;
            case kClassRoad:
                if (t >= 0x8C) {
                    code = tb.u8(kTC4 + t);
                } else if (t >= 0x84 && t <= 0x8B) {
                    code = tb.u8(kT5C + (t & 3U));
                } else {
                    code = tb.u8(kT58 + (t & 3U));
                }
                code += 0x10U;
                break;
            case kClassMonorail:
                code = tb.u8(kT40 + (t & 15U)) + 0x40U;
                break;
            default:
                code = tb.u8(kT60 + 4U * j + static_cast<unsigned>(r / 2)) + 0x50U;
                break;
        }
    }
    code &= 0xFFU;
    if (is_freight_model(v.model)) {
        const unsigned jj = (v.flags & kFlagReversed) != 0 ? v.n() - 1 - j : j;
        if (jj != 0) {
            code = (code & 0x0FU) | ((jj <= v.load ? 3U : 2U) << 4U);
        }
    }
    return code == 0xFF ? 0 : code;
}

// One level of a material cell (1b60:0438): offers q (1..4) units, returns what is left of it. Nothing happens (q
// returned) outside the map, for another q, when the DB sprite is not 1 (deliver) / 1 or 0xB (take), or for a track
// piece. Stock is DR 0xFB..0xFE = 1..4 units, 0xFF = 0.
int stock_level(Network& net, int x, int y, int level, int q, bool take) {
    if (!MapLayers::inside(x, y) || q < 1 || q > 4) {
        return q;
    }
    const std::uint8_t ground = net.map.cell_sprite(x, y, level);
    if (!(ground == 1 || (take && ground == 0x0B))) {
        return q;
    }
    const int piece = net.map.track_sprite(x, y, level);
    int now = 0;
    int left = 0;
    if (take) {
        if (piece < 0xFB || piece > 0xFE) {
            return q;
        }
        now = piece - q;
        if (now < 0xFB) {
            left = 0xFA - now;
            now = kNoSprite;
        }
    } else {
        if (piece != kNoSprite && (piece < 0xFB || piece > 0xFE)) {
            return q;
        }
        now = (piece == kNoSprite ? 0xFA : piece) + q;
        if (now > 0xFE) {
            left = now - 0xFE;
            now = 0xFE;
        }
    }
    if (now != piece && !net.map.set_track_sprite(x, y, level, static_cast<std::uint8_t>(now))) {
        return q;
    }
    return left;
}

}  // namespace

void news_weekly(Network& net) {
    if (net.news3_shown && net.news3_countdown > 0 && --net.news3_countdown == 0) {
        net.news3_shown = false;
    }
}

int material_exchange(Network& net, int x, int y, int level, int amount, bool take) {
    int remaining = amount;
    int d = 1;
    for (int ring = 1; ring <= 18 && remaining > 0; ++ring) {
        for (int leg = 0; leg < 2 && remaining > 0; ++leg) {
            for (int step = 0; step < ring && remaining > 0; ++step) {
                const Cell c = neighbour(net.tables, x, y, d);
                x = c.x;
                y = c.y;
                if (!MapLayers::inside(x, y)) {
                    continue;
                }
                // 1b60:03aa: the cell's quota q is offered to level L then L + 1 below level 3, else to the ground
                // level then level 2; the second level gets what the first left, a non-qualifying level stops nothing.
                const int quota = std::min(remaining, 4);
                const std::array<int, 2> levels = level < 3 ? std::array<int, 2>{level, level + 1}
                                                            : std::array<int, 2>{net.map.ground_level(x, y), 2};
                int left = stock_level(net, x, y, levels[0], quota, take);
                if (left > 0) {
                    left = stock_level(net, x, y, levels[1], left, take);
                }
                remaining -= quota - left;
            }
            d = (d + 2) & 7;
        }
    }
    return remaining;
}

void vehicle_step(Network& net, GameState& state, unsigned slot) {
    if (slot >= kAllSlots) {
        OA4_LOG_ERROR("transport", "vehicle_step: slot {} outside 0..61", slot);
        return;
    }
    Vehicle& v = net.vehicles[slot];
    if (v.model == 0 || !v.on_map()) {
        return;
    }
    if (state.month >= 1 && state.month <= 12 && ((v.month_mask >> (state.month - 1U)) & 1U) != 0) {
        return;
    }
    if (v.countdown > 0) {
        --v.countdown;
        if (v.countdown == 0 && (v.flags & kFlagOutside) == 0) {
            hooks::emit(net.rules, HookId::vehicle_departed, {slot, v.station, v.load});
        }
        if (is_freight_model(v.model) || (v.flags & kFlagOutside) != 0) {
            return;
        }
        if (v.countdown == 3) {
            board_passengers(net, state, slot);
        }
        return;
    }
    if (v.speed_countdown > 0) {
        --v.speed_countdown;
        return;
    }
    v.speed_countdown = v.speed_delay;
    if (uses_crossings(v.model)) {
        close_crossings_ahead(net, slot);
    }
    Position p = head_position(v);
    const int r = follow(net, slot, p, FollowMode::move);
    if (r == kDeadEnd) {
        reverse(net, slot);
        return;
    }
    if (r != kMoved && r != kPortal) {
        blocked(net, state, slot, r);
        return;
    }
    move_one_cell(net, state, slot, p, r);
}

void daily_reset(Network& net) {
    for (Vehicle& v : net.vehicles) {
        v.income_today = 0;
        v.cost_today = 0;
    }
    for (std::size_t i = 0; i < net.stations.count(); ++i) {
        net.stations.set_byte(i, kStopLastHour, 0);
    }
    for (std::size_t i = 0; i < net.bus_stops.count(); ++i) {
        net.bus_stops.set_byte(i, kStopLastHour, 0);
    }
}

void monthly_reset(Network& net) {
    for (StopTable* tab : {&net.stations, &net.bus_stops}) {
        for (std::size_t i = 0; i < tab->count(); ++i) {
            for (std::size_t off = kStatPassengers; off <= kStatFreight + 1; ++off) {
                tab->set_byte(i, off, 0);
            }
        }
    }
}

void sync_economy(const Network& net, GameState& state) {
    for (std::size_t i = 0; i < kStationCount; ++i) {
        state.stations[i].active = net.stations.active(i);
        state.stations[i].byte3 = net.stations.byte(i, kStopKind);
        state.stations[i].word3a = static_cast<std::uint16_t>(net.stations.byte(i, kStationTrack) |
                                                              (net.stations.byte(i, kStationTrack + 1) << 8U));
    }
    for (std::size_t i = 0; i < kBusStopCount; ++i) {
        state.bus_stops[i].active = net.bus_stops.active(i);
        state.bus_stops[i].byte3 = net.bus_stops.byte(i, kStopKind);
    }
    // The original's 50 valued slots, then the extra buses 52..61 (#377; empty without tweak.more_buses).
    for (std::size_t i = 0; i < state.vehicle_records.size(); ++i) {
        const std::size_t slot = i < kVehicleValuedSlots ? i : kFirstExtraBusSlot + (i - kVehicleValuedSlots);
        state.vehicle_records[i].model = net.vehicles[slot].model;
        state.vehicle_records[i].b = net.vehicles[slot].cars_n;
    }
}

}  // namespace oa4::sim::transport
