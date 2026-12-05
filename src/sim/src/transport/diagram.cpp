#include "oa4/sim/transport/diagram.hpp"

#include <algorithm>
#include <array>
#include <span>

#include "oa4/core/log.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::sim::transport {
namespace {

constexpr int kDayTurns = 144;
constexpr std::size_t kListMax = 64;  // entries of the route list 0x3F
constexpr unsigned kFirstStepLimit = 5000;
constexpr unsigned kStepLimit = 20000;
constexpr std::uint8_t kTrainJunctionBase = 60;  // list entries >= base are junction passes (3a59:0160)
constexpr std::uint8_t kBusJunctionBase = 40;

// One entry of the route list (5c31 list 0x3F, 4 bytes): a stop (station, platform << 4 | direction, step count) or
// a junction pass (base + record index, direction, pass count).
struct Entry {
    std::uint8_t b0 = 0;
    std::uint8_t b1 = 0;
    std::uint8_t b2 = 0;
    std::uint8_t b3 = 0;
    [[nodiscard]] unsigned steps() const { return b2 + 256U * b3; }
};

int record_index(std::span<const std::uint8_t> records, std::size_t count, std::size_t stride, int x, int y,
                 int level) {
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t o = i * stride;
        if (records[o] == 0) {
            return -1 - static_cast<int>(i);  // 1f6e:0c26 / 0c92 return -1 - (records before the end)
        }
        if (records[o] == x && records[o + 1] == y && records[o + 2] == level) {
            return static_cast<int>(i);
        }
    }
    return -999;
}

class DryRun {
public:
    DryRun(const Network& net, unsigned slot, int start)
        : net_(net),
          slot_(slot),
          v_(net.vehicles[slot]),
          train_(slot < kFirstBusSlot),
          train_stop_(slot < kFirstBusSlot || slot >= kFirstProjectSlot),
          start_(start) {}

    Diagram run() {
        Diagram d;
        int link = v_.diagram_id == 0xFF ? -1 : v_.diagram_id;
        int r = once(link, d);
        if (r == 1) {
            // The link names no list entry: the original clears it (AT 0x26 = 0xFF) and builds the list again from
            // the vehicle as the first run left it.
            OA4_LOG_DEBUG("transport", "diagram slot {}: link {} not in the list, built again without it", slot_, link);
            list_.clear();
            steps_ = 0;
            link = -1;
            r = once(link, d);
        }
        d.status = r < 0 ? r : 0;
        d.error = error_;
        return d;
    }

private:
    // 3a59:0402 + 0748: first stop, the round, the rows.
    int once(int link, Diagram& d) {
        d.rows.clear();
        const int first = to_first_stop();
        if (first != 0) {
            return first;
        }
        const std::uint8_t dir = v_.dirs[0];
        const int platform = train_ ? platform_ : 0;
        if (record_stop(station_, dir, platform) == -2) {
            return -2;
        }
        first_station_ = station_;
        first_platform_ = platform_;
        first_dir_ = dir;
        reset_hits();
        (void)round();  // the original does not check it: the rows are built from what the list holds
        return build_rows(link, d);
    }

    void reset_hits() {
        station_ = -1;
        platform_ = -1;
        wait_ = 0;
        junction_ = false;
        alt_ = {-1, -1, -1};
    }

    // 3a59:0528: run until the first stop (the clock stands still), or test the stop the vehicle waits at.
    int to_first_stop() {
        reset_hits();
        const Car head = v_.cars[0];
        const std::uint8_t d0 = v_.dirs[0];
        if (v_.countdown == 0) {
            bool moved = false;
            for (;;) {
                do {
                    step(start_);
                    ++steps_;
                    if (steps_ > kFirstStepLimit) {
                        error_ = 1;
                        return -2;
                    }
                    if (station_ != -1) {
                        if (turn_bit(station_)) {
                            reverse();
                        }
                        wait_ = -1;
                        return 0;
                    }
                    if (v_.cars[0] == head && v_.dirs[0] == d0) {
                        if (moved) {
                            return -1;  // back where it started without a stop
                        }
                    } else {
                        moved = true;
                    }
                } while (!junction_);
                const int c = junction_choice();
                if (c == 1) {
                    return 0;
                }
                if (c == -2) {
                    error_ = 2;
                    return -2;
                }
            }
        }
        int w = stop_test(start_);
        if (train_ && w == -1) {
            reverse();
            w = stop_test(start_);
            reverse();
        }
        if (w != -1) {
            return 0;
        }
        error_ = 3;
        return -2;
    }

    // 3a59:0b46: the round with the vehicle's own clock, until it is back at the first stop.
    int round() {
        bool moved = false;
        for (;;) {
            do {
                const int now = static_cast<int>(static_cast<std::uint16_t>(start_ + steps_) % kDayTurns);
                step(now);
                steps_ = static_cast<std::uint16_t>(steps_ + 1);
                if (steps_ > kStepLimit) {
                    error_ = 1;
                    return -2;
                }
                if (junction_) {
                    const int c = junction_choice();
                    if (c == 1) {
                        return 0;
                    }
                    if (c == -2) {
                        return -2;
                    }
                }
            } while (station_ == -1);
            if (turn_bit(station_) && !terminus_) {
                reverse();
            }
            const int c = record_stop(station_, v_.dirs[0], train_ ? platform_ : 0);
            if (c == -2) {
                return -2;
            }
            wait_ = -1;
            const std::uint8_t dir = v_.dirs[0];
            const bool same =
                train_ ? (static_cast<std::uint8_t>(station_) == static_cast<std::uint8_t>(first_station_) &&
                          static_cast<std::uint8_t>(platform_) == static_cast<std::uint8_t>(first_platform_) &&
                          dir == first_dir_)
                       : (static_cast<std::uint8_t>(station_) == static_cast<std::uint8_t>(first_station_) &&
                          dir == first_dir_);
            if (same) {
                if (moved) {
                    return 0;
                }
            } else {
                moved = true;
            }
            if (c == 1) {
                return 0;
            }
            station_ = -1;
        }
    }

    // 3a59:1188: one turn of the copy (no money, no other vehicles, a portal waits 12 turns).
    void step(int now) {
        station_ = -1;
        junction_ = false;
        if (v_.countdown > 0) {
            --v_.countdown;
            return;
        }
        if (v_.speed_countdown > 0) {
            --v_.speed_countdown;
            return;
        }
        v_.speed_countdown = v_.speed_delay;
        Position p = head_position(v_);
        const int r = follow_copy(p);
        if (r != 0 && r != -2) {
            reverse();
            return;
        }
        for (std::size_t j = kCarsMax - 1; j > 0; --j) {
            v_.cars[j] = v_.cars[j - 1];
        }
        for (std::size_t j = v_.dirs.size() - 1; j > 0; --j) {
            v_.dirs[j] = v_.dirs[j - 1];
        }
        v_.cars[0] = {.x = static_cast<std::uint8_t>(p.x), .y = static_cast<std::uint8_t>(p.y), .level = p.level};
        v_.dirs[0] = static_cast<std::uint8_t>(p.d & 7);
        if (r == -2) {
            reverse();
            v_.countdown = 12;
            v_.flags = static_cast<std::uint8_t>(v_.flags | kFlagOutside);
            return;
        }
        v_.flags = static_cast<std::uint8_t>(v_.flags & ~kFlagOutside);
        wait_ = stop_test(now);
        if (wait_ < 0) {
            return;
        }
        // The terminus look-ahead of every stop, also for buses: 2 cells for 2 cars, 1 for 3 or 4, none for 1 or 5.
        Position q = head_position(v_);
        const unsigned n = v_.n();
        if (n != 1) {
            if (n < 3) {
                const Cell c = neighbour(net_.tables, q.x, q.y, q.d);
                q.x = c.x;
                q.y = c.y;
            }
            if (n < 5) {
                const Cell c = neighbour(net_.tables, q.x, q.y, q.d);
                q.x = c.x;
                q.y = c.y;
            }
        }
        if (follow_copy(q) == -1) {
            reverse();
            terminus_ = true;
        } else {
            terminus_ = false;
        }
        junction_ = false;
        v_.countdown = static_cast<std::uint8_t>(wait_);
    }

    // 3a59:1650: the follower of the copy. Like follow() (transport.md 4.3) without vehicles, crossings and the
    // slope checks of the descent; at a junction it notes the possible directions instead of choosing one.
    int follow_copy(Position& p) {
        const Tables& tb = net_.tables;
        alt_ = {-1, -1, -1};
        junction_ = false;
        int level = p.level & 15;
        int a = p.level >> 4;
        const int d = p.d & 7;
        const std::uint8_t t0 = net_.map.track_sprite(p.x, p.y, level);
        const int k0 = tb.track_kind(t0);
        const bool slope0 = k0 == kKindRailSlope || k0 == kKindRoadSlope;
        const int s0 = slope0 ? slope_sign(tb, k0, t0, d) : 0;
        if (k0 == kKindPortal && (v_.flags & kFlagOutside) == 0) {
            const Car& last = v_.cars[v_.n() - 1];
            return last == v_.cars[0] ? -2 : 0;
        }
        const Cell c = neighbour(tb, p.x, p.y, d);
        bool descended = false;
        if (slope0 && s0 > 0 && a == 4) {
            a = 0;
            ++level;
        } else if (tb.track_kind(net_.map.track_sprite(c.x, c.y, level)) == kKindNone && level != 0) {
            a = 4;
            --level;
            descended = true;
        }
        const std::uint8_t t1 = net_.map.track_sprite(c.x, c.y, level);
        const int k1 = tb.track_kind(t1);
        if (!descended) {
            if (k1 == kKindRailSlope || k1 == kKindRoadSlope) {
                a += slope_sign(tb, k1, t1, d);
                if (a < 1) {
                    a = 4;
                    --level;
                }
                if (a > 4) {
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
        const auto out = [&](int nd) {
            p.x = c.x;
            p.y = c.y;
            p.level = static_cast<std::uint8_t>(a * 16 + level);
            p.d = nd & 7;
        };
        if (k1 == kKindPortal) {
            out(d);
            return 0;
        }
        if (k1 < 1) {
            return -1;
        }
        const int cls = vehicle_class(v_.model);
        const int r = route_next(tb, cls, t1, d);
        junction_ = train_ ? (t1 >= 0x50 && t1 <= 0x5F) : t1 == 0x8E;
        if (r != -1 && r / 16 == 2) {
            const int base = r & 7;
            if (train_stop_) {
                alt_[0] = base;
                alt_[1] = (t1 < 0x58 ? base + 1 : base - 1) & 7;
            } else {
                if (road_can_enter(net_, c.x, c.y, level, (base - 2) & 7, cls)) {
                    alt_[2] = (base - 2) & 7;
                }
                if (road_can_enter(net_, c.x, c.y, level, (base + 2) & 7, cls)) {
                    alt_[1] = (base + 2) & 7;
                }
                if (road_can_enter(net_, c.x, c.y, level, base, cls)) {
                    alt_[0] = base;
                }
            }
        }
        if (r == -1) {
            return -1;
        }
        out(r & 7);
        return 0;
    }

    // 1f6e:1118 / 12da: the stop test with the stop length; -1 = no stop here. Sets station_ (and platform_ for
    // trains).
    int stop_test(int now) {
        station_ = -1;
        int index = 0;
        if (train_stop_) {
            platform_ = -1;
            const unsigned n = v_.n();
            const std::uint8_t dm = v_.dirs[(n - 1) / 2];
            if ((dm & 1U) == 0) {
                return -1;
            }
            for (unsigned j = 0; j < n; ++j) {
                if (v_.dirs[j] != dm) {
                    return -1;
                }
            }
            int platform = -1;
            const int st = station_platform_at(v_.cars[(n - 1) / 2], platform);
            if (st < 0) {
                return -1;
            }
            station_ = st;
            platform_ = platform;
            index = static_cast<int>(slot_);
        } else {
            if ((v_.dirs[0] & 1U) == 0) {
                return -1;
            }
            const int st = bus_stop_at(net_, v_.cars[0]);
            if (st < 0) {
                return -1;
            }
            station_ = st;
            index = static_cast<int>(slot_ - kFirstBusSlot);
        }
        const StopTable& tab = train_stop_ ? net_.stations : net_.bus_stops;
        const auto st = static_cast<std::size_t>(station_);
        const auto ui = static_cast<std::size_t>(index);
        const unsigned h = (tab.byte(st, kStopNibbles + ui / 2) >> (4U * (ui % 2))) & 15U;
        if (h < 12) {
            const unsigned pm = (tab.byte(st, kStopPm + ui / 8) >> (ui % 8)) & 1U;
            const int departure = static_cast<int>((pm * 12 + h) * 6);
            return now < departure ? departure - now : departure - now + kDayTurns;
        }
        if (h == 14) {
            return 6;
        }
        // 15 passes; 12 and 13 leave the original's stop length in an unset stack word (hypothesis: 0).
        return 0;
    }

    // station_at (1f6e:1444) with the platform: track cell j of the station, minus 1 above 2 and again above 5.
    int station_platform_at(const Car& car, int& platform) const {
        const StopTable& as = net_.stations;
        for (std::size_t s = 0; s < as.count(); ++s) {
            if (!as.active(s)) {
                break;
            }
            int x = as.x(s);
            int y = as.y(s);
            const int dir = as.orientation(s);
            for (int j = 0; j < 7; ++j) {
                const Cell c = neighbour(net_.tables, x, y, dir);
                x = c.x;
                y = c.y;
                const auto ju = static_cast<unsigned>(j);
                const unsigned byte = as.byte(s, kStationTrack + ju / 4);
                const unsigned field =
                    net_.rules.fix.station_track_field ? (byte >> (2 * (ju % 4))) & 3U : byte >> (ju % 4);
                if (field == 0) {
                    break;
                }
                if (field != 3 && car.x == x && car.y == y && car.level == as.level(s)) {
                    platform = j;
                    if (platform > 5) {
                        --platform;
                    }
                    if (platform > 2) {
                        --platform;
                    }
                    return static_cast<int>(s);
                }
            }
        }
        return -1;
    }

    [[nodiscard]] bool turn_bit(int station) const {
        const StopTable& tab = train_ ? net_.stations : net_.bus_stops;
        const unsigned i = train_ ? slot_ : slot_ - kFirstBusSlot;
        return ((tab.byte(static_cast<std::size_t>(station), kStopTurn + i / 8) >> (i % 8)) & 1U) != 0;
    }

    [[nodiscard]] unsigned nibble(int station) const {
        const StopTable& tab = train_ ? net_.stations : net_.bus_stops;
        const unsigned i = train_ ? slot_ : slot_ - kFirstBusSlot;
        return (tab.byte(static_cast<std::size_t>(station), kStopNibbles + i / 2) >> (4U * (i % 2))) & 15U;
    }

    [[nodiscard]] unsigned pm_bit(int station) const {
        const StopTable& tab = train_ ? net_.stations : net_.bus_stops;
        const unsigned i = train_ ? slot_ : slot_ - kFirstBusSlot;
        return (tab.byte(static_cast<std::size_t>(station), kStopPm + i / 8) >> (i % 8)) & 1U;
    }

    // 1177:30e4 without the sprite codes (the copy is never drawn).
    void reverse() {
        const unsigned n = v_.n();
        std::reverse(v_.cars.begin(), v_.cars.begin() + n);
        std::reverse(v_.dirs.begin(), v_.dirs.begin() + n + 1);
        for (std::uint8_t& d : v_.dirs) {
            d = static_cast<std::uint8_t>((d + 4U) & 7U);
        }
        v_.flags = static_cast<std::uint8_t>(v_.flags ^ kFlagReversed);
    }

    // 3a59:0e88: the route choice at a junction piece the copy just entered, then the pass is noted (104e).
    int junction_choice() {
        const Car& h = v_.cars[0];
        int node = 0;
        if (train_) {
            if (alt_[0] != -1) {
                const int bit = ap_choice(net_, h.x, h.y, h.level, slot_);
                // No record: the original reads the word before its list (undefined); the remake keeps the default.
                v_.dirs[0] = static_cast<std::uint8_t>(alt_[bit == 1 ? 1 : 0]);
            }
            node = record_index(net_.ap, kApRecords, kApBytes, h.x, h.y, h.level);
        } else {
            const int field = pb_choice(h.x, h.y, h.level, v_.dirs[0]);
            if (field < 0) {
                return 0;
            }
            int i = field;
            int tries = 0;
            while (alt_[static_cast<std::size_t>(i)] == -1) {
                ++tries;
                i = (i + 1) % 3;
                if (tries > 2) {
                    error_ = 3;
                    return 2;
                }
            }
            v_.dirs[0] = static_cast<std::uint8_t>(alt_[static_cast<std::size_t>(i)]);
            node = record_index(net_.pb, kPbRecords, kPbBytes, h.x, h.y, h.level);
        }
        return record_junction(node, v_.dirs[0]);
    }

    // 1f6e:0d58: the PB field of this bus for the default direction d; -1 without a record.
    [[nodiscard]] int pb_choice(int x, int y, int level, int d) const {
        const int i = record_index(net_.pb, kPbRecords, kPbBytes, x, y, level);
        if (i < 0) {
            return -1;
        }
        const std::uint8_t b = net_.far_byte(
            kFarPb + static_cast<std::uint32_t>(static_cast<std::size_t>(i) * kPbBytes + 3 + slot_ - kFirstBusSlot));
        return (b >> static_cast<unsigned>((d / 2) * 2)) & 3;
    }

    // 3a59:104e: a junction pass. An equal entry (record, direction) counts the pass; only its 256th pass ends the
    // round (1). Every pass is also appended.
    int record_junction(int node, std::uint8_t dir) {
        const std::uint8_t base = train_ ? kTrainJunctionBase : kBusJunctionBase;
        for (Entry& e : list_) {
            if (static_cast<std::uint8_t>(e.b0 - base) == static_cast<std::uint8_t>(node) && (e.b1 & 15U) == dir) {
                ++e.b2;
                if (e.b2 == 0) {
                    return 1;
                }
            }
        }
        return append({static_cast<std::uint8_t>(base + node), dir, 0, 0});
    }

    // 3a59:0d4e: a stop. Returns 1 when the list already holds it (same station and platform, and the same direction
    // unless the copy turned at a terminus), -2 when the list is full; the stop is appended in any case.
    int record_stop(int station, std::uint8_t dir, int platform) {
        bool found = false;
        for (const Entry& e : list_) {
            if (e.b0 != static_cast<std::uint8_t>(station)) {
                continue;
            }
            const bool plat = static_cast<unsigned>(e.b1 >> 4U) == static_cast<unsigned>(platform & 15);
            if (plat && (terminus_ || (e.b1 & 15U) == static_cast<unsigned>(dir))) {
                found = true;
                break;
            }
        }
        const int r =
            append({static_cast<std::uint8_t>(station), static_cast<std::uint8_t>(((platform & 15) << 4) + dir),
                    static_cast<std::uint8_t>(steps_ & 0xFFU), static_cast<std::uint8_t>(steps_ >> 8U)});
        return r == -2 ? -2 : (found ? 1 : 0);
    }

    int append(const Entry& e) {
        if (list_.size() >= kListMax) {
            error_ = 2;
            return -2;
        }
        list_.push_back(e);
        if (list_.size() >= kListMax) {
            error_ = 2;
            return -2;
        }
        return 0;
    }

    // 3a59:0748: the rows from the list, starting at the vehicle's link entry (if any) and wrapping around.
    int build_rows(int link, Diagram& d) {
        const std::uint8_t base = train_ ? kTrainJunctionBase : kBusJunctionBase;
        const auto count = static_cast<int>(list_.size());
        int cur = 0;
        int last = -1;
        if (link != -1) {
            cur = -1;
            for (int i = 0; i < count; ++i) {
                if (list_[static_cast<std::size_t>(i)].b0 == static_cast<std::uint8_t>(link) &&
                    (list_[static_cast<std::size_t>(i)].b1 & 15U) == static_cast<unsigned>(v_.diagram_link)) {
                    cur = i;
                    last = i;
                    break;
                }
            }
            if (cur == -1) {
                return 1;
            }
        }
        d.rows.clear();
        for (const Entry& e : list_) {
            OA4_LOG_TRACE("transport", "diagram slot {}: list entry {} {:#04x} step {}", slot_, e.b0, e.b1, e.steps());
        }
        int offset = 0;
        for (int k = 0; k < count; ++k) {
            const Entry& e = list_[static_cast<std::size_t>(cur)];
            if (e.b0 < base) {
                const int arrive = static_cast<int>(
                    static_cast<std::uint16_t>(start_ + static_cast<int>(e.steps()) + offset) / 6 % 24);
                const unsigned h = nibble(e.b0);
                DiagramRow row{.station = e.b0,
                               .arrive = arrive,
                               .platform = static_cast<int>(e.b1 >> 4U),
                               .direction = static_cast<int>(e.b1 & 15U)};
                if (h == 14) {
                    row.depart = (arrive + 1) % 24;
                    row.flags = kDiagramOneHour;
                } else if (h == 15) {
                    row.depart = 15;
                    row.flags = 0;
                } else {
                    row.depart = static_cast<int>((pm_bit(e.b0) * 12 + h) % 24);
                    row.flags = kDiagramFixedTime;
                    offset = 0;
                }
                if (turn_bit(e.b0)) {
                    if (row.flags == 0) {
                        row.flags = kDiagramOneHour;
                    }
                    row.flags |= kDiagramTurn;
                }
                if (link != -1 && k == 0) {
                    row.flags |= kDiagramFirst;
                }
                if (d.rows.size() >= kDiagramRows) {
                    error_ = 2;
                    return -2;
                }
                d.rows.push_back(row);
                last = cur;
            }
            ++cur;
            if (cur >= count && link != -1) {
                if (last == -1) {
                    return 0;
                }
                cur = 0;
                for (;;) {
                    if (cur == last) {
                        return 0;
                    }
                    const Entry& a = list_[static_cast<std::size_t>(cur)];
                    const Entry& b = list_[static_cast<std::size_t>(last)];
                    if (a.b0 == b.b0 && a.b1 == b.b1) {
                        break;
                    }
                    ++cur;
                    ++k;
                    if (count < k) {
                        return 0;
                    }
                }
                offset = static_cast<int>(list_[static_cast<std::size_t>(last)].steps()) -
                         static_cast<int>(list_[static_cast<std::size_t>(cur)].steps());
                ++cur;
            }
        }
        return 0;
    }

    const Network& net_;
    unsigned slot_;
    Vehicle v_;                // the copy that runs (the original runs the real record and puts it back)
    bool train_;               // DS:0x0E8E = 4: the diagram of a train (slot < 30)
    bool train_stop_;          // the train stop test and junction rules (slots < 30 and > 49)
    int start_;                // DS:0xA22E = hour * 6 + sub_tick / 52
    std::uint16_t steps_ = 0;  // 5c31:D77C
    std::vector<Entry> list_;
    int station_ = -1;                    // DS:0x76E6: stop reached by the last turn
    int platform_ = -1;                   // DS:0x7776
    int wait_ = 0;                        // DS:0x76E0
    bool junction_ = false;               // DS:0x7768: the last move entered a junction piece
    std::array<int, 3> alt_{-1, -1, -1};  // DS:0xA122 / A124 / A126: directions offered by the junction
    bool terminus_ = false;               // DS:0x7772 = 0: the last stop reversed at a terminus
    int first_station_ = -1;
    int first_platform_ = -1;
    std::uint8_t first_dir_ = 0;
    int error_ = 0;
};

}  // namespace

Diagram schedule_diagram(const Network& net, int hour, int sub_tick, unsigned slot) {
    Diagram d;
    if (slot >= kFirstProjectSlot) {
        OA4_LOG_ERROR("transport", "schedule_diagram: slot {} is not a train or bus (0..49)", slot);
        d.status = -2;
        return d;
    }
    const Vehicle& v = net.vehicles[slot];
    if (v.model == 0) {
        d.error = 6;
        d.status = -2;
        return d;
    }
    if (!v.on_map()) {
        d.error = 7;
        d.status = -2;
        return d;
    }
    const int start = hour * 6 + sub_tick / 52;
    d = DryRun(net, slot, start).run();
    OA4_LOG_DEBUG("transport", "diagram slot {} at {}:{}: {} rows, status {}, error {}", slot, hour, sub_tick,
                  d.rows.size(), d.status, d.error);
    return d;
}

}  // namespace oa4::sim::transport
