#include "oa4/sim/transport/schedule.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "oa4/core/log.hpp"
#include "oa4/sim/transport/movement.hpp"

// Port of the route trace (segment 3a59) and the router (segment 34c3) of the schedule windows. The functions keep
// the original's structure and names its globals after their addresses, because the oracle comparison
// (local/tmp/sched) checks them byte for byte; the spec is docs/spec/transport.md 4.10.
namespace oa4::sim::transport {
namespace {

constexpr int kRoutes = 64;
constexpr int kEntries = 64;
constexpr int kTraceRoute = 0x3F;
constexpr std::size_t kSnapBytes = 0x30;
constexpr std::uint16_t kDead = 0xFFFF;

// AT byte offsets (4.1).
constexpr std::size_t kAtFlags = 0x00;
constexpr std::size_t kAtModel = 0x01;
constexpr std::size_t kAtX = 0x02;
constexpr std::size_t kAtY = 0x03;
constexpr std::size_t kAtLevel = 0x04;
constexpr std::size_t kAtDir = 0x11;
constexpr std::size_t kAtCars = 0x17;
constexpr std::size_t kAtCountdown = 0x19;
constexpr std::size_t kAtSpeedDelay = 0x1D;
constexpr std::size_t kAtSpeedCountdown = 0x1E;
constexpr std::size_t kAtStartDir = 0x25;
constexpr std::size_t kAtStart = 0x26;

using At = std::array<std::uint8_t, kVehicleBytes>;

int s8(int v) {
    return static_cast<std::int8_t>(static_cast<std::uint8_t>(v & 0xFF));
}

class Machine {
public:
    Machine(const Network& net, Network* out, unsigned slot, int hour, int sub_tick)
        : net_(net), out_(out), slot_(slot), train_(!is_bus_slot(slot)), extra_(is_extra_bus_slot(slot)) {
        at_ = net.vehicles[slot].to_bytes();
        hour_ = hour;
        sub_ = sub_tick;
        base_ = static_cast<std::int16_t>(hour * 6 + sub_tick / 52);
    }

    // --- 3a59:02ea -----------------------------------------------------------------------------------------
    int trace() {
        if (at_[kAtModel] == 0) {
            error_ = 6;
            return -2;
        }
        clear_list();
        if ((at_[kAtFlags] & kFlagOnMap) == 0) {
            error_ = 7;
            return -2;
        }
        reset_routes();
        scratch_ = at_;
        int r = trace_list();
        if (r == 1) {
            reset_routes();
            r = trace_list();
        }
        at_ = scratch_;
        return r;
    }

    // --- 34c3:02fc ---------------------------------------------------------------------------------------
    int route(int row, int mode) {
        error_ = 0;
        int res = 0;
        if (at_[kAtModel] == 0) {
            error_ = 6;
            res = -2;
            clear_list();
        }
        if ((at_[kAtFlags] & kFlagOnMap) == 0) {
            error_ = 7;
            res = -2;
            clear_list();
        }
        if (res != -2) {
            reset_routes();
            ends_ = {0xFF, 0xFF, 0xFF, 0};
            scratch_ = at_;
            res = route_row(row, mode);
            at_ = scratch_;
        }
        return res;
    }

    std::array<StopRow, kStopRows>& rows() { return list_; }
    [[nodiscard]] int list_count() const { return list_n_; }
    [[nodiscard]] int error() const { return error_; }
    [[nodiscard]] std::uint8_t start() const { return scratch_[kAtStart]; }
    [[nodiscard]] const At& at() const { return at_; }

private:
    // --- tables --------------------------------------------------------------------------------------------
    std::uint8_t& entry(int route, int i, int byte) {
        const int k = ((route * kEntries + i) * 4 + byte) & 0x3FFF;
        return entries_[static_cast<std::size_t>(k)];
    }
    std::uint8_t& choice(int route, int i) {
        return choices_[static_cast<std::size_t>((route * kEntries + i) & 0xFFF)];
    }
    std::uint8_t& count(int route) { return counts_[static_cast<std::size_t>(route & 0x3F)]; }
    std::uint16_t& live(int route) { return live_[static_cast<std::size_t>(route & 0x3F)]; }
    void store_snap(int route) {
        std::copy_n(at_.begin(), kSnapBytes, snaps_[static_cast<std::size_t>(route & 0x3F)].begin());
    }
    void load_snap(int route) {
        std::copy_n(snaps_[static_cast<std::size_t>(route & 0x3F)].begin(), kSnapBytes, at_.begin());
    }
    std::uint8_t& snap(int route, std::size_t off) { return snaps_[static_cast<std::size_t>(route & 0x3F)][off]; }

    [[nodiscard]] int junction_base() const { return train_ ? 60 : 40; }
    [[nodiscard]] bool is_junction(int st) const { return (st & 0xFF) >= junction_base(); }  // 3a59:0160

    // 3a59:02a6
    void reset_routes() {
        live_.fill(kDead);
        counts_.fill(0);
        time_ = 0;
    }
    // 3a59:1ad6
    void reset_hits() {
        hit_ = -1;
        plat_ = -1;
        stop_len_ = 0;
        junction_ = 0;
        choices3_ = {-1, -1, -1};
    }
    // 3a59:1b18
    void clear_list() {
        for (StopRow& r : list_) {
            r.station = 0xFF;
            r.flags = kRowHour;
            r.hour = 0;
            r.departure = 0;
            r.platform = 0;
        }
        list_n_ = 0;
    }

    // --- station record bits ---------------------------------------------------------------------------------
    [[nodiscard]] const StopTable& stops() const { return train_ ? net_.stations : net_.bus_stops; }
    [[nodiscard]] unsigned index() const { return train_ ? slot_ : bus_index(slot_); }
    [[nodiscard]] std::uint8_t stop_byte(int st, std::size_t off) const {
        const std::uint32_t base = train_ ? kFarAs : kFarSb;
        const std::size_t stride = train_ ? kStationBytes : kBusStopBytes;
        return net_.far_byte(base + static_cast<std::uint32_t>(static_cast<std::size_t>(st & 0xFF) * stride + off));
    }
    // 3a59:000e TURN bit, 3a59:00f0 nibble. Buses 21..30 (#377) read ExtraBuses.
    [[nodiscard]] StopFields extra_fields(int st) const {
        return stop_fields(net_, slot_, static_cast<std::size_t>(st & 0xFF));
    }
    [[nodiscard]] int turn_bit(int st) const {
        if (extra_) {
            return static_cast<int>(extra_fields(st).turn);
        }
        return (stop_byte(st, kStopTurn + index() / 8) >> (index() % 8)) & 1;
    }
    [[nodiscard]] int pm_bit(int st) const {
        if (extra_) {
            return static_cast<int>(extra_fields(st).pm);
        }
        return (stop_byte(st, kStopPm + index() / 8) >> (index() % 8)) & 1;
    }
    [[nodiscard]] int nibble(int st) const {
        if (extra_) {
            return static_cast<int>(extra_fields(st).nibble);
        }
        return (stop_byte(st, kStopNibbles + index() / 2) >> ((index() % 2) * 4)) & 15;
    }
    StopTable* out_table() const {
        if (out_ == nullptr) {
            return nullptr;
        }
        return train_ ? &out_->stations : &out_->bus_stops;
    }
    void write_bits(int st, std::size_t base, unsigned shift_unit, unsigned mask, unsigned value) {
        StopTable* t = out_table();
        if (t == nullptr || (st & 0xFF) >= static_cast<int>(t->count())) {
            OA4_LOG_WARN("transport", "schedule router: station {} outside the table, write skipped", st);
            return;
        }
        const unsigned i = index();
        const std::size_t off = base + (shift_unit == 1 ? i / 8 : i / 2);
        const unsigned shift = shift_unit == 1 ? i % 8 : (i % 2) * 4;
        const auto rec = static_cast<std::size_t>(st & 0xFF);
        const std::uint8_t b = t->byte(rec, off);
        t->set_byte(rec, off, static_cast<std::uint8_t>((b & ~(mask << shift)) | ((value & mask) << shift)));
    }
    void write_extra(int st, int turn, int nibble) {
        if (out_ == nullptr || !set_stop_fields(*out_, slot_, static_cast<std::size_t>(st & 0xFF), turn, nibble, -1)) {
            OA4_LOG_WARN("transport", "schedule router: bus stop {} outside the table, write skipped", st);
        }
    }
    void set_turn(int st, int v) {  // 34c3:000c
        if (extra_) {
            write_extra(st, v & 1, -1);
            return;
        }
        write_bits(st, kStopTurn, 1, 1, static_cast<unsigned>(v));
    }
    void set_nibble(int st, int v) {
        if (extra_) {
            write_extra(st, -1, v & 15);
            return;
        }
        write_bits(st, kStopNibbles, 4, 15, static_cast<unsigned>(v));
    }
    void set_pass(int st) {  // 36bd:35ae
        set_turn(st, 0);
        set_nibble(st, 15);
    }

    // --- junction records (1f6e:0c26 / 0c92, 1f6e:0cfe / 0d58, 3a59:007e, 34c3:00d8) ---------------------------
    [[nodiscard]] int ap_index(int x, int y, int lv) const {
        for (int i = 0; i < static_cast<int>(kApRecords); ++i) {
            const auto o = static_cast<std::size_t>(i) * kApBytes;
            if (net_.ap[o] == 0) {
                return -1 - i;
            }
            if (net_.ap[o] == (x & 0xFF) && net_.ap[o + 1] == (y & 0xFF) && net_.ap[o + 2] == (lv & 0xFF)) {
                return i;
            }
        }
        return -999;
    }
    [[nodiscard]] int pb_index(int x, int y, int lv) const {
        for (int i = 0; i < static_cast<int>(kPbRecords); ++i) {
            const auto o = static_cast<std::size_t>(i) * kPbBytes;
            if (net_.pb[o] == 0) {
                return -1 - i;
            }
            if (net_.pb[o] == (x & 0xFF) && net_.pb[o + 1] == (y & 0xFF) && net_.pb[o + 2] == (lv & 0xFF)) {
                return i;
            }
        }
        return -999;
    }
    [[nodiscard]] std::uint8_t ap_byte(int j) const {
        const int off = j * static_cast<int>(kApBytes) + 3 + static_cast<int>(slot_ / 8);
        return off < 0 ? 0 : net_.far_byte(kFarAp + static_cast<std::uint32_t>(off));
    }
    [[nodiscard]] std::uint8_t pb_byte(int j) const {
        if (extra_) {
            return j < 0 ? 0 : pb_field_byte(net_, static_cast<std::size_t>(j), slot_);
        }
        const int off = j * static_cast<int>(kPbBytes) + 3 + static_cast<int>(index());
        return off < 0 ? 0 : net_.far_byte(kFarPb + static_cast<std::uint32_t>(off));
    }
    // The bus field shift of 3a59:007e / 34c3:00d8 (DS:0x1E7A: odd directions only).
    static unsigned pb_shift(int dir) { return (dir & 1) != 0 ? static_cast<unsigned>((dir & 7) / 2) * 2 : 30; }
    // 3a59:007e: the vehicle's current choice at junction record j.
    [[nodiscard]] int junction_choice(int j, int dir) const {
        if (train_) {
            return (ap_byte(j) >> (slot_ % 8)) & 1;
        }
        const unsigned sh = pb_shift(dir);
        return sh >= 8 ? 0 : (pb_byte(j) >> sh) & 3;
    }
    // 34c3:00d8
    void set_junction_choice(int j, int value, int dir) {
        if (out_ == nullptr || j < 0) {
            OA4_LOG_WARN("transport", "schedule router: junction record {} not written", j);
            return;
        }
        if (train_) {
            const std::size_t o = static_cast<std::size_t>(j) * kApBytes + 3 + slot_ / 8;
            if (o < out_->ap.size()) {
                const auto bit = static_cast<std::uint8_t>(1U << (slot_ % 8));
                out_->ap[o] = static_cast<std::uint8_t>((out_->ap[o] & ~bit) | ((value & 1) != 0 ? bit : 0));
            }
            return;
        }
        const unsigned sh = pb_shift(dir);
        if (extra_) {
            if (sh < 8 && static_cast<std::size_t>(j) < kPbRecords) {
                const auto mask = static_cast<std::uint8_t>(3U << sh);
                const std::uint8_t b = pb_field_byte(*out_, static_cast<std::size_t>(j), slot_);
                set_pb_field_byte(*out_, static_cast<std::size_t>(j), slot_,
                                  static_cast<std::uint8_t>((b & ~mask) | ((static_cast<unsigned>(value) & 3U) << sh)));
            }
            return;
        }
        const std::size_t o = static_cast<std::size_t>(j) * kPbBytes + 3 + index();
        if (sh < 8 && o < out_->pb.size()) {
            const auto mask = static_cast<std::uint8_t>(3U << sh);
            out_->pb[o] =
                static_cast<std::uint8_t>((out_->pb[o] & ~mask) | ((static_cast<unsigned>(value) & 3U) << sh));
        }
    }

    // --- vehicle helpers ---------------------------------------------------------------------------------------
    // 1177:30e4 on the working record (the sprite codes are not needed by the trace).
    void reverse() {
        const unsigned n = std::clamp<unsigned>(at_[kAtCars], 1, kCarsMax);
        for (unsigned j = 0; j < n / 2; ++j) {
            for (unsigned b = 0; b < 3; ++b) {
                std::swap(at_[2 + 3 * j + b], at_[2 + 3 * (n - 1 - j) + b]);
            }
        }
        std::reverse(at_.begin() + kAtDir, at_.begin() + kAtDir + n + 1);
        for (std::size_t k = 0; k < 6; ++k) {
            at_[kAtDir + k] = static_cast<std::uint8_t>((at_[kAtDir + k] + 4U) & 7U);
        }
        at_[kAtFlags] = static_cast<std::uint8_t>(at_[kAtFlags] ^ kFlagReversed);
    }

    // 1f6e:1118 (trains) / 1f6e:12da (buses): the stop length when the vehicle stands at a stop, else -1; sets
    // hit_ (station) and for trains plat_ (platform).
    int stop_test() {
        const int cur = hour_ * 6 + sub_ / 52;
        hit_ = -1;
        if (train_) {
            plat_ = -1;
        }
        int st = -1;
        int pl = -1;
        if (train_) {
            const int n = at_[kAtCars];
            const int m = (n - 1) / 2;
            const std::uint8_t dm = at_[kAtDir + static_cast<std::size_t>(std::clamp(m, 0, 5))];
            if ((dm & 1) != 1) {
                return -1;
            }
            for (int j = 0; j < n && j < 6; ++j) {
                if (at_[kAtDir + static_cast<std::size_t>(j)] != dm) {
                    return -1;
                }
            }
            const auto c = static_cast<std::size_t>(2 + 3 * std::clamp(m, 0, 4));
            const Car car{.x = at_[c], .y = at_[c + 1], .level = at_[c + 2]};
            st = station_platform(car, pl);
        } else {
            if ((at_[kAtDir] & 1) != 1) {
                return -1;
            }
            const Car car{.x = at_[kAtX], .y = at_[kAtY], .level = at_[kAtLevel]};
            st = bus_stop_at(net_, car);
        }
        if (st < 0) {
            return -1;
        }
        const int nib = nibble(st);
        int w = 0;  // nibbles 12/13 leave the original's local unset (quirk 2); the remake uses 0
        if (nib < 12) {
            const int d = (pm_bit(st) * 12 + nib) * 6;
            w = cur < d ? d - cur : d - cur + 144;
        } else if (nib == 14) {
            w = 6;
        }
        hit_ = static_cast<std::int16_t>(st);
        if (train_) {
            plat_ = static_cast<std::int16_t>(pl);
        }
        return w;
    }

    // 1f6e:1444: train station and platform index of a car.
    int station_platform(const Car& car, int& platform) const {
        const StopTable& as = net_.stations;
        for (std::size_t s = 0; s < as.count(); ++s) {
            if (!as.active(s)) {
                return -1;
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
                if (field != 3 && car.x == (x & 0xFF) && car.y == (y & 0xFF) && car.level == as.level(s)) {
                    int p = j;
                    if (p > 5) {
                        --p;
                    }
                    if (p > 2) {
                        --p;
                    }
                    platform = p;
                    return static_cast<int>(s);
                }
            }
        }
        return -1;
    }

    // 3a59:1650: the trace's path follower (no other vehicles, junction candidates into choices3_).
    int follow(int& x, int& y, int& lv, int& d) {
        choices3_ = {-1, -1, -1};
        junction_ = 0;
        const Tables& tb = net_.tables;
        int X = x;
        int Y = y;
        int L = lv & 15;
        int A = lv / 16;
        const std::uint8_t t0 = net_.map.track_sprite(X, Y, L);
        const int k0 = tb.track_kind(t0);
        int s0 = 0;
        if (k0 == kKindRailSlope || k0 == kKindRoadSlope) {
            s0 = slope_sign(tb, k0, t0, d);
        }
        if (k0 == kKindPortal && (at_[kAtFlags] & kFlagOutside) == 0) {
            const std::size_t n = std::clamp<std::size_t>(at_[kAtCars], 1, kCarsMax);
            if (at_[3 * n - 1] == at_[kAtX] && at_[3 * n] == at_[kAtY] && at_[3 * n + 1] == at_[kAtLevel]) {
                return -2;
            }
            return 0;
        }
        const Cell c = neighbour(tb, X, Y, d);
        X = c.x;
        Y = c.y;
        bool dropped = false;
        if ((k0 == kKindRailSlope || k0 == kKindRoadSlope) && s0 > 0 && A == 4) {
            A = 0;
            ++L;
        } else if (tb.track_kind(net_.map.track_sprite(X, Y, L)) == kKindNone && L > 0) {
            A = 4;
            --L;
            dropped = true;
        }
        const std::uint8_t t1 = net_.map.track_sprite(X, Y, L);
        const int k1 = tb.track_kind(t1);
        if (!dropped) {
            if (k1 == kKindRailSlope || k1 == kKindRoadSlope) {
                A += slope_sign(tb, k1, t1, d);
                if (A < 1) {
                    A = 4;
                    --L;
                }
                if (A > 4) {
                    A = 1;
                    ++L;
                }
            } else {
                if (A > 1) {
                    ++L;
                }
                A = 0;
            }
        }
        L = std::clamp(L, 0, 11);
        if (k1 == kKindPortal) {
            x = X;
            y = Y;
            lv = A * 16 + L;
            return 0;
        }
        if (k1 <= 0) {
            return -1;
        }
        const int cls = vehicle_class(at_[kAtModel]);
        const int r = route_next(tb, cls, t1, d);
        int nd = r & 7;
        junction_ = train_ ? (t1 >= 0x50 && t1 < 0x60 ? 1 : 0) : (t1 == 0x8E ? 1 : 0);
        if (r != -1 && r / 16 == 2) {
            if (!train_) {
                const int base = nd;
                if (road_can_enter(net_, X, Y, L, (base - 2) & 7, cls)) {
                    choices3_[2] = static_cast<std::int16_t>((base - 2) & 7);
                }
                if (road_can_enter(net_, X, Y, L, (base + 2) & 7, cls)) {
                    choices3_[1] = static_cast<std::int16_t>((base + 2) & 7);
                }
                if (road_can_enter(net_, X, Y, L, base, cls)) {
                    choices3_[0] = static_cast<std::int16_t>(base);
                }
                nd = base;
            } else {
                choices3_[0] = static_cast<std::int16_t>(nd);
                choices3_[1] = static_cast<std::int16_t>((t1 < 0x58 ? nd + 1 : nd - 1) & 7);
            }
        }
        if (r == -1) {
            return -1;
        }
        x = X;
        y = Y;
        lv = A * 16 + L;
        d = nd;
        return 0;
    }

    // 3a59:1188: one turn of the traced vehicle (no money, no passengers, no TURN).
    void step() {
        hit_ = -1;
        junction_ = 0;
        if (at_[kAtCountdown] != 0) {
            --at_[kAtCountdown];
            return;
        }
        if (at_[kAtSpeedCountdown] != 0) {
            --at_[kAtSpeedCountdown];
            return;
        }
        at_[kAtSpeedCountdown] = at_[kAtSpeedDelay];
        int x = at_[kAtX];
        int y = at_[kAtY];
        int lv = at_[kAtLevel];
        int d = at_[kAtDir];
        const int r = follow(x, y, lv, d);
        if (r != 0 && r != -2) {
            reverse();
            return;
        }
        for (std::size_t j = 4; j > 0; --j) {
            for (std::size_t b = 0; b < 3; ++b) {
                at_[2 + 3 * j + b] = at_[2 + 3 * (j - 1) + b];
            }
            at_[0x27 + j] = at_[0x27 + j - 1];
        }
        for (std::size_t j = 5; j > 0; --j) {
            at_[kAtDir + j] = at_[kAtDir + j - 1];
        }
        at_[kAtDir] = static_cast<std::uint8_t>(d);
        at_[kAtX] = static_cast<std::uint8_t>(x);
        at_[kAtY] = static_cast<std::uint8_t>(y);
        at_[kAtLevel] = static_cast<std::uint8_t>(lv);
        if (r == -2) {
            reverse();
            at_[kAtCountdown] = 12;
            at_[kAtFlags] = static_cast<std::uint8_t>(at_[kAtFlags] | kFlagOutside);
            return;
        }
        at_[kAtFlags] = static_cast<std::uint8_t>(at_[kAtFlags] & ~kFlagOutside);
        const int w = stop_test();
        stop_len_ = static_cast<std::int16_t>(w);
        if (w < 0) {
            return;
        }
        x = at_[kAtX];
        y = at_[kAtY];
        lv = at_[kAtLevel];
        d = at_[kAtDir];
        const int n = at_[kAtCars];
        if (n != 1) {
            if (n <= 2) {
                const Cell c = neighbour(net_.tables, x, y, d);
                x = c.x;
                y = c.y;
            }
            if (n <= 4) {
                const Cell c = neighbour(net_.tables, x, y, d);
                x = c.x;
                y = c.y;
            }
        }
        if (follow(x, y, lv, d) == -1) {
            reverse();
            look_ = 0;
        } else {
            look_ = -1;
        }
        junction_ = 0;
        at_[kAtCountdown] = static_cast<std::uint8_t>(stop_len_);
    }

    // --- the trace (3a59) ------------------------------------------------------------------------------------
    // 3a59:0d4e: a stop of the trace in `route`; 1 when the same stop (and direction) is already recorded.
    int record_stop(int route, int st, int dir, int pl, int t) {
        int ret = 0;
        const int n = count(route);
        for (int i = 0; i < n; ++i) {
            if (entry(route, i, 0) == (st & 0xFF)) {
                const std::uint8_t b = entry(route, i, 1);
                const bool same =
                    look_ == -1 ? ((b >> 4) == (pl & 0xFF) && (b & 15) == (dir & 0xFF)) : (b >> 4) == (pl & 0xFF);
                if (same) {
                    ret = 1;
                    break;
                }
            }
        }
        entry(route, n, 0) = static_cast<std::uint8_t>(st);
        entry(route, n, 1) = static_cast<std::uint8_t>(pl * 16 + dir);
        entry(route, n, 2) = static_cast<std::uint8_t>(t & 0xFF);
        entry(route, n, 3) = static_cast<std::uint8_t>((t >> 8) & 0xFF);
        ++count(route);
        if (count(route) > 0x3F) {
            error_ = 2;
            ret = -2;
        }
        return ret;
    }
    // 3a59:104e: a junction of the trace; 1 after the 256th pass with the same choice.
    int record_junction(int route, int j, int ch) {
        const int base = junction_base();
        const int n = count(route);
        for (int i = 0; i < n; ++i) {
            if (((entry(route, i, 0) - base) & 0xFF) == (j & 0xFF) && (entry(route, i, 1) & 0x0F) == (ch & 0xFF)) {
                if (++entry(route, i, 2) == 0) {
                    return 1;
                }
            }
        }
        entry(route, n, 0) = static_cast<std::uint8_t>(base + j);
        entry(route, n, 1) = static_cast<std::uint8_t>(ch);
        entry(route, n, 2) = 0;
        ++count(route);
        if (count(route) > 0x3F) {
            error_ = 2;
            return -2;
        }
        return 0;
    }
    // 3a59:0e88: the trace passes a junction: take the vehicle's current choice and record it.
    int pass_junction(int route) {
        int ch = 0;
        int j = 0;
        if (train_) {
            if (choices3_[0] == -1) {
                ch = at_[kAtDir];
            } else {
                const int idx = ap_index(at_[kAtX], at_[kAtY], at_[kAtLevel]);
                if (idx < 0) {
                    OA4_LOG_WARN("transport", "route trace: junction piece without AP record at ({}, {})", at_[kAtX],
                                 at_[kAtY]);
                    ch = at_[kAtDir];
                } else {
                    ch = choices3_[static_cast<std::size_t>(junction_choice(idx, 0))] & 0xFF;
                    at_[kAtDir] = static_cast<std::uint8_t>(ch);
                }
            }
            j = ap_index(at_[kAtX], at_[kAtY], at_[kAtLevel]);
        } else {
            const int pi = pb_index(at_[kAtX], at_[kAtY], at_[kAtLevel]);
            if (pi < 0) {
                return 0;
            }
            int idx = (pb_byte(pi) >> static_cast<unsigned>((at_[kAtDir] / 2) * 2)) & 3;
            int k = 0;
            while (idx > 2 || choices3_[static_cast<std::size_t>(idx)] == -1) {
                ++k;
                idx = (idx + 1) % 3;
                if (k > 2) {
                    error_ = 3;
                    return 2;
                }
            }
            ch = choices3_[static_cast<std::size_t>(idx)] & 0xFF;
            at_[kAtDir] = static_cast<std::uint8_t>(ch);
            j = pb_index(at_[kAtX], at_[kAtY], at_[kAtLevel]);
        }
        return record_junction(route, j, ch);
    }

    // 3a59:0528: drives the vehicle to its next stop (or finds it standing at one).
    int find_first_stop() {
        reset_hits();
        const std::uint8_t x0 = at_[kAtX];
        const std::uint8_t y0 = at_[kAtY];
        const std::uint8_t l0 = at_[kAtLevel];
        const std::uint8_t d0 = at_[kAtDir];
        // Modern run (#192): a train waiting outside the map behind a portal stands at no station, so it is stepped
        // like a moving one (the step counts its wait down) and its list starts at the first stop after its return.
        // The original refuses it with error 3 below; its window never offers such a train (ui.md 16.4).
        const bool outside = net_.rules.modern_construction && (at_[kAtFlags] & kFlagOutside) != 0;
        if (at_[kAtCountdown] == 0 || outside) {
            bool moved = false;
            for (;;) {
                do {
                    step();
                    if (++time_ > 5000) {
                        error_ = 1;
                        return -2;
                    }
                    if (hit_ != -1) {
                        if (turn_bit(hit_) != 0) {
                            reverse();
                        }
                        stop_len_ = -1;
                        return 0;
                    }
                    if (at_[kAtX] == x0 && at_[kAtY] == y0 && at_[kAtLevel] == l0 && at_[kAtDir] == d0) {
                        if (moved) {
                            return -1;
                        }
                    } else {
                        moved = true;
                    }
                } while (junction_ == 0);
                const int c = pass_junction(kTraceRoute);
                if (c == 1) {
                    return 0;
                }
                if (s8(c) == -2) {
                    break;
                }
            }
            error_ = 2;
            return -2;
        }
        int w = stop_test();
        if (train_ && w == -1) {
            reverse();
            w = stop_test();
            reverse();
        }
        if (w != -1) {
            return 0;
        }
        error_ = 3;
        return -2;
    }

    // 3a59:0b46: runs the trace in `route` until it returns to the target stop (or a stop repeats).
    int run_trace(int route) {
        bool moved = false;
        for (;;) {
            do {
                const int saved_hour = hour_;
                const int saved_sub = sub_;
                const auto t = static_cast<std::uint16_t>(base_ + time_);
                hour_ = (t / 6) % 24;
                sub_ = (t % 6) * 52;
                step();
                hour_ = saved_hour;
                sub_ = saved_sub;
                if (++time_ > 20000) {
                    error_ = 1;
                    return -2;
                }
                if (junction_ != 0) {
                    const int c = s8(pass_junction(route));
                    if (c == 1) {
                        return 0;
                    }
                    if (c == -2) {
                        return -2;
                    }
                }
            } while (hit_ == -1);
            if (turn_bit(hit_) != 0 && look_ != 0) {
                reverse();
            }
            const int d0 = at_[kAtDir];
            const int c = s8(record_stop(route, hit_, d0, train_ ? plat_ : 0, time_));
            if (c == -2) {
                return -2;
            }
            stop_len_ = -1;
            const bool at_target =
                train_ ? ((hit_ & 0xFF) == target_st_ && (plat_ & 0xFF) == target_pl_ && target_dir_ == d0)
                       : ((hit_ & 0xFF) == target_st_ && target_dir_ == d0);
            if (at_target) {
                if (moved) {
                    return 0;
                }
            } else {
                moved = true;
            }
            if (c == 1) {
                return 0;
            }
            hit_ = -1;
        }
    }

    // 3a59:0402 + 3a59:0748: the trace of the vehicle and the stop list built from it.
    int trace_list() {
        const int r = find_first_stop();
        if (r == -1) {
            clear_list();
            return -1;
        }
        if (r == -2) {
            return -2;
        }
        const int d0 = at_[kAtDir];
        if (s8(record_stop(kTraceRoute, hit_, d0, train_ ? plat_ : 0, time_)) == -2) {
            return -2;
        }
        target_st_ = hit_ & 0xFF;
        target_pl_ = plat_ & 0xFF;
        target_dir_ = d0;
        reset_hits();
        time_ = static_cast<std::uint16_t>(time_ + stop_len_);
        (void)run_trace(kTraceRoute);
        return build_list(kTraceRoute, s8(at_[kAtStart]), at_[kAtStartDir]);
    }

    [[nodiscard]] int entry_time(int route, int i) { return entry(route, i, 3) * 256 + entry(route, i, 2); }
    [[nodiscard]] int hour_of(int t) const {
        return static_cast<int>((static_cast<std::uint16_t>(base_ + t) / 6U) % 24U);
    }

    // 3a59:1b94
    int append_row(int st, int pl, int flags, int hour, int dep, int dir) {
        if (list_n_ == static_cast<int>(kStopRows)) {
            return -1;
        }
        StopRow& r = list_[static_cast<std::size_t>(list_n_)];
        r.station = static_cast<std::uint8_t>(st);
        r.flags = static_cast<std::uint8_t>(flags);
        r.hour = static_cast<std::uint8_t>(hour);
        r.departure = static_cast<std::uint8_t>(dep);
        r.platform = static_cast<std::uint8_t>(pl);
        r.dir = static_cast<std::uint8_t>(dir);
        ++list_n_;
        return 0;
    }

    // 3a59:0748
    int build_list(int route, int start_st, int start_dir) {
        int start = 0;
        int last = -1;
        int off = 0;
        if (start_st != -1) {
            start = -1;
            for (int i = 0; i < count(route); ++i) {
                if (entry(route, i, 0) == (start_st & 0xFF) && (entry(route, i, 1) & 15) == (start_dir & 0xFF)) {
                    start = i;
                    last = i;
                    break;
                }
            }
            if (start == -1) {
                at_[kAtStart] = 0xFF;
                scratch_[kAtStart] = 0xFF;
                return 1;
            }
        }
        clear_list();
        int k = 0;
        for (;;) {
            if (k >= count(route)) {
                return 0;
            }
            const int st = entry(route, start, 0);
            if (!is_junction(st)) {
                const std::uint8_t b1 = entry(route, start, 1);
                const int h = hour_of(entry_time(route, start) + off);
                const int nib = nibble(st);
                int dep = 0;
                int flags = 0;
                if (nib == 14) {
                    dep = (h % 24 + 1) % 24;
                    flags = kRowHour;
                } else if (nib == 15) {
                    flags = 0;
                    dep = 15;
                } else {
                    dep = (pm_bit(st) * 12 + nib) % 24;
                    flags = kRowTimed;
                    off = 0;
                }
                if (turn_bit(st) != 0) {
                    if (flags == 0) {
                        flags = kRowHour;
                    }
                    flags |= kRowTurn;
                }
                if (start_st != -1 && k == 0) {
                    flags |= kRowStart;
                }
                const int r = append_row(st, b1 >> 4, flags, h % 24, dep, b1 & 15);
                last = start;
                if (r == -1) {
                    error_ = 2;
                    return -2;
                }
            }
            ++start;
            if (start >= count(route) && start_st != -1) {
                if (last == -1) {
                    return 0;
                }
                start = 0;
                for (;;) {
                    if (start == last) {
                        return 0;
                    }
                    if (entry(route, start, 0) == entry(route, last, 0) &&
                        entry(route, start, 1) == entry(route, last, 1)) {
                        break;
                    }
                    ++start;
                    ++k;
                    if (count(route) < k) {
                        return 0;
                    }
                }
                off = entry_time(route, last) - entry_time(route, start);
                ++start;
            }
            ++k;
        }
    }

    // --- the router (34c3) -----------------------------------------------------------------------------------
    // 34c3:1910: copies entries [from, to) of route src to the end of route dst, and src's vehicle snapshot.
    int copy_route(int src, int dst, int from, int to) {
        if (count(dst) - (from & 0xFF) + (to & 0xFF) >= 0x40) {
            error_ = 2;
            return -2;
        }
        int d = count(dst);
        for (int i = from & 0xFF; i < (to & 0xFF); ++i, ++d) {
            for (int b = 0; b < 4; ++b) {
                entry(dst, d, b) = entry(src, i, b);
            }
            choice(dst, d) = choice(src, i);
        }
        count(dst) = static_cast<std::uint8_t>(count(dst) + ((to - from) & 0xFF));
        live(dst) = 0;
        snaps_[static_cast<std::size_t>(dst & 0x3F)] = snaps_[static_cast<std::size_t>(src & 0x3F)];
        return 0;
    }
    // 34c3:16ec
    void clear_marks() {
        for (int r = 0; r < kRoutes; ++r) {
            for (int i = 0; i < count(r); ++i) {
                entry(r, i, 2) = 0;
            }
        }
    }
    // 34c3:1f40: the first and last stop of a routed part (AD2E..AD30, counter AD31). Only the first write advances
    // the counter, so the last stop of one part is overwritten by the first stop of the next (quirk).
    void note_ends(int route, int from, int to) {
        ends_[static_cast<std::size_t>(ends_[3] & 3)] = entry(route, from, 0);
        ends_[3] = static_cast<std::uint8_t>(ends_[3] + 1);
        if (to != from) {
            ends_[static_cast<std::size_t>(ends_[3] & 3)] = entry(route, to - 1, 0);
        }
    }
    [[nodiscard]] int first_free_route(bool need_live) {
        for (int b = 0; b < 0x3F; ++b) {
            if (count(b) == 0 && (!need_live || live(b) != kDead)) {
                return b;
            }
        }
        return -1;
    }

    // 34c3:0ab2: the search reaches stop `st`; 0x80 + route when it is the target, 1 when seen before.
    int reach_stop(int route, int st, int dir, int pl) {
        int found = 0;
        bool seen = false;
        hit_ = 0;
        for (int b = 0; b < 0x3F && found == 0; ++b) {
            for (int i = 0; i < count(b); ++i) {
                if (entry(b, i, 0) == (st & 0xFF) && (entry(b, i, 1) >> 4) == (pl & 0xFF)) {
                    if (entry(b, i, 2) == 1) {
                        found = 1;
                        break;
                    }
                    seen = true;
                    entry(b, i, 2) = 1;
                }
            }
        }
        const int idx = count(route);
        entry(route, idx, 0) = static_cast<std::uint8_t>(st);
        const int t = turn_bit(st);
        if (t == 0 || (st & 0xFF) == 0xFF) {
            choice(route, idx) = static_cast<std::uint8_t>(t);
            store_snap(route);
        } else {
            reverse();
            store_snap(route);
            dir = (dir + 4) % 8;
            choice(route, idx) = static_cast<std::uint8_t>(t);
        }
        entry(route, idx, 1) = static_cast<std::uint8_t>(pl * 16 + dir);
        entry(route, idx, 2) = 1;
        ++count(route);
        if (count(route) >= 0x40) {
            error_ = 2;
            return 2;
        }
        const bool target = (st & 0xFF) == target_st_ && ((pl & 0xFF) == target_pl_ || target_pl_ == 0xFF) &&
                            ((dir & 0xFF) == target_dir_ || target_dir_ == 0xFF || look_ == 0);
        if (target) {
            return route + 0x80;
        }
        if (found == 1) {
            return 1;
        }
        if (seen || (st & 0xFF) == 0xFF) {
            return found;
        }
        const int free = first_free_route(true);
        if (free < 0) {
            error_ = 2;
            return 2;
        }
        if (copy_route(route, free, 0, count(route)) == -2) {
            return 2;
        }
        load_snap(route);
        reverse();
        store_snap(free);
        snap(free, kAtCountdown) = static_cast<std::uint8_t>(snap(free, kAtCountdown) + 2);
        const int last = count(free) - 1;
        entry(free, last, 1) = static_cast<std::uint8_t>(((dir + 4) % 8) + pl * 16);
        choice(free, last) = static_cast<std::uint8_t>(choice(route, count(route) - 1) ^ 1);
        if (target_dir_ == 0xFF) {
            if ((st & 0xFF) == target_st_ && (pl & 0xFF) == target_pl_) {
                return route + 0x80;
            }
        } else if ((st & 0xFF) == target_st_ && (pl & 0xFF) == target_pl_ &&
                   ((dir & 0xFF) == target_dir_ || look_ == 0)) {
            return route + 0x80;
        }
        return found;
    }

    // 34c3:0f20: a train route passes junction j; the other branch becomes a new route.
    int train_junction(int route, int j, int main_dir, int alt_dir) {
        int found = 0;
        const int base = junction_base();
        junction_ = 0;
        for (int b = 0; b < 0x3F && found == 0; ++b) {
            for (int i = 0; i < count(b); ++i) {
                const int e = entry(b, i, 1);
                if (((entry(b, i, 0) - base) & 0xFF) == (j & 0xFF) &&
                    (e == (main_dir & 0xFF) || e == (alt_dir & 0xFF))) {
                    if (entry(b, i, 2) == 1) {
                        found = 1;
                        break;
                    }
                    entry(b, i, 2) = 1;
                    alt_dir = -1;
                }
            }
        }
        const int idx = count(route);
        entry(route, idx, 0) = static_cast<std::uint8_t>(base + j);
        entry(route, idx, 1) = static_cast<std::uint8_t>(main_dir);
        entry(route, idx, 2) = 1;
        choice(route, idx) = static_cast<std::uint8_t>(junction_choice(j, 0));
        if (s8(alt_dir) == -1) {
            choice(route, idx) = static_cast<std::uint8_t>(choice(route, idx) | 0x80);
        }
        store_snap(route);
        ++count(route);
        if (count(route) >= 0x40) {
            error_ = 2;
            return 2;
        }
        if (found == 1) {
            return 1;
        }
        if (s8(alt_dir) == -1) {
            return found;
        }
        const int free = first_free_route(true);
        if (free < 0) {
            error_ = 2;
            return 2;
        }
        if (copy_route(route, free, 0, count(route)) == -2) {
            return 2;
        }
        snap(free, kAtCountdown) = static_cast<std::uint8_t>(snap(free, kAtCountdown) + 2);
        snap(free, kAtDir) = static_cast<std::uint8_t>(alt_dir);
        const int last = count(free) - 1;
        entry(free, last, 1) = static_cast<std::uint8_t>(alt_dir);
        choice(free, last) = static_cast<std::uint8_t>(choice(route, count(route) - 1) ^ 1);
        return found;
    }

    // 34c3:1554: prunes a bus branch that is clearly farther from the target than the best open route.
    int bus_prune() {
        int free = 0;
        for (int b = 0; b < 0x3F; ++b) {
            if (count(b) == 0) {
                ++free;
            }
        }
        if (free == 0) {
            error_ = 2;
            return -1;
        }
        if (free < 0x31) {
            int best = 9999;
            const int tx = net_.bus_stops.x(static_cast<std::size_t>(target_st_) % kBusStopCount);
            const int ty = net_.bus_stops.y(static_cast<std::size_t>(target_st_) % kBusStopCount);
            for (int b = 0; b < 0x3F; ++b) {
                if (count(b) == 0) {
                    continue;
                }
                const int st = entry(b, count(b) - 1, 0);
                if (st > 0x27) {
                    const auto o = static_cast<std::size_t>(st - 0x28) * kPbBytes;
                    if (o + 1 < net_.pb.size()) {
                        const int dist = std::abs(ty - net_.pb[o + 1]) + std::abs(tx - net_.pb[o]);
                        best = std::min(best, dist);
                    }
                }
            }
            const int head = std::abs(tx - at_[kAtX]) + std::abs(ty - at_[kAtY]);
            if (best + 2 < head) {
                return 1;
            }
        }
        return 0;
    }

    // 34c3:1228: a bus route passes road junction j; the other enterable directions become new routes.
    int bus_junction(int route, int j, int in_dir, const std::array<int, 3>& dirs, const std::array<int, 3>& idxs,
                     int pref) {
        int found = 0;
        bool seen = false;
        const int base = junction_base();
        junction_ = 0;
        const int h = bus_prune();
        if (h == -1) {
            return 2;
        }
        if (h == 0) {
            for (int b = 0; b < 0x3F && found == 0; ++b) {
                for (int i = 0; i < count(b); ++i) {
                    if (((entry(b, i, 0) - base) & 0xFF) == (j & 0xFF) && entry(b, i, 1) == (in_dir & 0xFF)) {
                        if (entry(b, i, 2) == 1) {
                            found = 1;
                            seen = true;
                            break;
                        }
                        entry(b, i, 2) = 1;
                        seen = true;
                    }
                }
            }
        } else {
            seen = true;
            found = 1;
        }
        const int idx = count(route);
        entry(route, idx, 0) = static_cast<std::uint8_t>(base + j);
        entry(route, idx, 1) = static_cast<std::uint8_t>(in_dir);
        entry(route, idx, 2) = 1;
        store_snap(route);
        if (seen) {
            choice(route, idx) = static_cast<std::uint8_t>(pref);
            snap(route, kAtDir) = static_cast<std::uint8_t>(choices3_[static_cast<std::size_t>(pref % 3)]);
        } else {
            choice(route, idx) = static_cast<std::uint8_t>(idxs[0]);
            snap(route, kAtDir) = static_cast<std::uint8_t>(dirs[0]);
        }
        ++count(route);
        if (count(route) >= 0x40) {
            error_ = 2;
            return 2;
        }
        if (found == 1) {
            return 1;
        }
        for (std::size_t k = 1; k < 3; ++k) {
            if (dirs[k] == 0xFF || seen) {
                break;
            }
            const int free = first_free_route(false);
            if (free < 0) {
                error_ = 2;
                return 2;
            }
            if (copy_route(route, free, 0, count(route)) == -2) {
                return 2;
            }
            snap(free, kAtCountdown) = static_cast<std::uint8_t>(snap(free, kAtCountdown) + 2);
            snap(free, kAtDir) = static_cast<std::uint8_t>(dirs[k]);
            choice(free, count(free) - 1) = static_cast<std::uint8_t>(idxs[k]);
        }
        return found;
    }

    // 34c3:07f6: a search route reaches a junction piece.
    int search_junction(int route) {
        if (!train_) {
            const int j = pb_index(at_[kAtX], at_[kAtY], at_[kAtLevel]);
            std::array<int, 3> dirs{0xFF, 0xFF, 0xFF};
            std::array<int, 3> idxs{0xFF, 0xFF, 0xFF};
            int n = 0;
            int c = 0;
            for (int k = 0; k < 3; ++k) {
                if (choices3_[static_cast<std::size_t>(c)] != -1) {
                    dirs[static_cast<std::size_t>(n)] = choices3_[static_cast<std::size_t>(c)];
                    idxs[static_cast<std::size_t>(n)] = c;
                    ++n;
                }
                c = (c + 2) % 3;
            }
            const int in_dir = at_[kAtDir];
            int pref = junction_choice(j, in_dir);
            int k = 0;
            while (pref > 2 || choices3_[static_cast<std::size_t>(pref)] == -1) {
                ++k;
                pref = (pref + 1) % 3;
                if (k > 2) {
                    error_ = 3;
                    return 2;
                }
            }
            at_[kAtDir] = static_cast<std::uint8_t>(choices3_[static_cast<std::size_t>(pref)]);
            if (n > 1) {
                return bus_junction(route, j, in_dir, dirs, idxs, pref);
            }
            store_snap(route);
            return 0;
        }
        if (choices3_[0] == -1) {
            choices3_[0] = at_[kAtDir];
        }
        const int j = ap_index(at_[kAtX], at_[kAtY], at_[kAtLevel]);
        if (choices3_[1] != -1) {
            const int b = junction_choice(j, 0);
            const bool keep = b == 0 ? at_[kAtDir] == (choices3_[0] & 0xFF) : at_[kAtDir] != (choices3_[0] & 0xFF);
            if (!keep) {
                std::swap(choices3_[0], choices3_[1]);
            }
        }
        at_[kAtDir] = static_cast<std::uint8_t>(choices3_[0]);
        return train_junction(route, j, s8(choices3_[0]), s8(choices3_[1]));
    }

    // 34c3:0660: one breadth-first sweep after another over the open routes until one reaches the target.
    int search() {
        for (;;) {
            if (++time_ > 999) {
                error_ = 1;
                return -2;
            }
            bool any = false;
            for (int r = 0; r < 0x3F; ++r) {
                if (count(r) == 0 || live(r) == kDead) {
                    continue;
                }
                any = true;
                load_snap(r);
                step();
                store_snap(r);
                int c = 0;
                if (junction_ != 0) {
                    c = search_junction(r);
                    if (c == 1) {
                        live(r) = kDead;
                        continue;
                    }
                    if (c == 2) {
                        return -2;
                    }
                }
                if (hit_ != -1) {
                    c = reach_stop(r, hit_, at_[kAtDir], train_ ? plat_ : 0);
                    if (c == 1) {
                        live(r) = kDead;
                        continue;
                    }
                    if (c == 2) {
                        return -2;
                    }
                    if (c >= 0x80) {
                        return c - 0x80;
                    }
                }
            }
            if (!any) {
                return -1;
            }
        }
    }

    // 34c3:1744: writes the found route: junction choices and the TURN / pass state of the stations on the way.
    void apply_route(int route, int from, int to) {
        const int base = junction_base();
        for (int k = from; k < s8(to - 1); ++k) {
            const int st = entry(route, k, 0);
            const int ch = choice(route, k);
            OA4_LOG_TRACE("transport", "router: apply entry {} st {} b1 {} choice {}", k, st, entry(route, k, 1), ch);
            if (!is_junction(st)) {
                if (st == ends_[0] || st == ends_[1] || st == ends_[2]) {
                    set_turn(st, ch);
                } else if (ch == 0) {
                    if (at_[kAtStart] != st && st != 0xFF) {
                        set_turn(st, 0);
                        set_pass(st);
                    }
                } else {
                    set_turn(st, ch);
                }
            } else if (st != 0xFF && (ch & 0x80) == 0) {
                set_junction_choice(st - base, ch, train_ ? 0 : entry(route, k, 1));
            }
        }
    }

    // 34c3:1ab0: the next platform of station st with track, upwards or downwards; -1 when there is none.
    int next_platform(int st, int& pl, bool down) const {
        static constexpr std::array<unsigned, 5> kMask{1, 4, 0x40, 0x100, 0x1000};
        const auto s = static_cast<std::size_t>(st & 0xFF) % kStationCount;
        const unsigned m = static_cast<unsigned>(net_.stations.byte(s, kStationTrack + 1)) * 256U +
                           net_.stations.byte(s, kStationTrack);
        for (;;) {
            const auto p = static_cast<std::size_t>(pl & 0xFF);
            // Platform 5 reads the word after the mask table (0 in the oracle); a 0 decremented to 0xFF reads stack
            // data far behind it, which the oracle found non-zero, so the retry accepts any platform (quirk; the
            // stack content is a hypothesis).
            if (p > kMask.size() || (p < kMask.size() && (m & kMask[p]) != 0)) {
                pl &= 0xFF;
                return 0;
            }
            if (!down) {
                if ((pl & 0xFF) > 3) {
                    return -1;
                }
                ++pl;
            } else {
                if ((pl & 0xFF) == 0) {
                    return -1;
                }
                --pl;
            }
        }
    }

    // 34c3:1b3a: routes the vehicle (standing at the previous stop, route 63) to stop (st, pl, dir).
    int route_to(int st, int pl, int dir, int mode) {
        int tries = 0;
        if (mode == 0 && pl != 0xFF) {
            pl = 0;
        }
        bool bus_reset = !train_;
        for (;;) {
            if (bus_reset) {
                pl = 0;
                dir = 0xFF;
                bus_reset = false;
            }
            if (++tries > 12) {
                error_ = 4;
                return -2;
            }
            for (int r = 0; r < 0x3F; ++r) {
                live(r) = 0;
                count(r) = 0;
            }
            if (copy_route(kTraceRoute, 0, 0, count(kTraceRoute)) == -2) {
                return -2;
            }
            clear_marks();
            --count(0);
            const int start = count(0);
            std::uint8_t b1 = entry(0, start, 1);
            target_st_ = st & 0xFF;
            target_pl_ = pl & 0xFF;
            target_dir_ = dir & 0xFF;
            int c = 0;
            if (entry(0, start, 0) < 0x3C) {
                int w = stop_test();
                if (train_ && w == -1) {
                    reverse();
                    w = stop_test();
                    reverse();
                }
                if (w != -1 && turn_bit(hit_) == 1) {
                    reverse();
                    store_snap(0);
                    b1 = static_cast<std::uint8_t>((b1 & 0xF0) | at_[kAtDir]);
                }
                c = reach_stop(0, entry(0, start, 0), b1 & 15, train_ ? b1 >> 4 : 0);
                if (c == 2) {
                    return -2;
                }
            } else {
                ++count(0);
                if (count(0) >= 0x40) {
                    error_ = 3;
                    return -2;
                }
            }
            if (c != 0 && c < 0x80) {
                error_ = 3;
                return -2;
            }
            int res = c != 0 ? (c & 0x7F) : search();
            if (res == -2) {
                res = -1;
            }
            if (res != -1) {
                const int end = count(res);
                note_ends(res, start, end);
                count(kTraceRoute) = 0;
                if (copy_route(res, kTraceRoute, 0, count(res)) == -2) {
                    return -2;
                }
                OA4_LOG_TRACE("transport",
                              "router: stop {} pl {} dir {} found in route {} entries {}..{} ends {} {} {} n {}", st,
                              pl, dir, res, start, end, ends_[0], ends_[1], ends_[2], ends_[3]);
                apply_route(res, start, end);
                return res;
            }
            switch (mode) {
                case 0:
                    if (train_ && pl != 0xFF) {
                        ++pl;
                        if (next_platform(st, pl, false) != -1 && pl <= 4) {
                            continue;
                        }
                        if (dir == 0xFF) {
                            return -1;
                        }
                        bus_reset = true;  // 1b60: platform 0, any direction
                        continue;
                    }
                    if (dir == 0xFF) {
                        error_ = 4;
                        return -2;
                    }
                    dir = 0xFF;
                    continue;
                case 1:
                    ++pl;
                    if (next_platform(st, pl, false) == -1) {
                        return -1;
                    }
                    continue;
                case 2:
                    --pl;
                    if (next_platform(st, pl, true) == -1) {
                        return -1;
                    }
                    continue;
                default:
                    continue;
            }
        }
    }

    // 34c3:0230: the vehicle is driven (route 0) to the previous stop of the list, row c.
    int drive_to_row(int c) {
        for (int r = 0; r < 0x3F; ++r) {
            live(r) = 0;
            count(r) = 0;
        }
        time_ = 0;
        const StopRow& row = list_[static_cast<std::size_t>(c)];
        target_st_ = row.station;
        target_pl_ = row.platform;
        target_dir_ = row.dir;
        reset_hits();
        if (run_trace(0) != -2 && count(0) != 0) {
            count(kTraceRoute) = 0;
            if (copy_route(0, kTraceRoute, count(0) - 1, count(0)) != -2) {
                return 0;
            }
        }
        return -2;
    }

    // 34c3:0434
    int route_row(int row, int mode) {
        const StopRow& r = list_[static_cast<std::size_t>(row)];
        const int st = r.station;
        int pl = 0xFF;
        int dir = 0xFF;
        if (mode != 0) {
            pl = r.platform;
            dir = r.dir;
        }
        int c = row;
        for (;;) {
            --c;
            if (c < 0) {
                break;
            }
            const StopRow& p = list_[static_cast<std::size_t>(c)];
            if (p.empty()) {
                continue;
            }
            if (p.station != r.station) {
                break;
            }
            if (p.platform != r.platform) {
                pl = r.platform;
                break;
            }
        }
        if (c < 0) {
            if (reach_stop(kTraceRoute, 0xFF, 0, 0) == 2) {
                return -2;
            }
        } else if (drive_to_row(c) == -2) {
            error_ = 4;
            return -2;
        }
        if (route_to(st, pl, dir, mode) == -2) {
            return -2;
        }
        int n = row;
        int next = -1;
        for (;;) {
            ++n;
            if (n >= static_cast<int>(kStopRows)) {
                break;
            }
            const StopRow& p = list_[static_cast<std::size_t>(n)];
            if (!p.empty() && p.station != r.station) {
                next = p.station;
                break;
            }
        }
        if (next == -1) {
            return 0;
        }
        const StopRow& p = list_[static_cast<std::size_t>(n)];
        return route_to(next, p.platform, p.dir, 0) == -2 ? -2 : 0;
    }

    const Network& net_;
    Network* out_;
    unsigned slot_;
    bool train_;
    bool extra_;  // bus 21..30 (#377): per-bus fields in ExtraBuses
    At at_{};
    At scratch_{};  // 61c0: the record saved around the trace and the router
    int hour_ = 0;
    int sub_ = 0;
    std::int16_t base_ = 0;                                                                 // 6a1a:A22E
    std::uint16_t time_ = 0;                                                                // 5c31:D77C
    int error_ = 0;                                                                         // DS:0x1E78
    std::int16_t hit_ = -1;                                                                 // 6a1a:76E6
    std::int16_t plat_ = -1;                                                                // 6a1a:7776
    std::int16_t stop_len_ = 0;                                                             // 6a1a:76E0
    int junction_ = 0;                                                                      // 6a1a:7768
    int look_ = 0;                                                                          // 6a1a:7772
    std::array<std::int16_t, 3> choices3_{-1, -1, -1};                                      // 6a1a:A122..A126
    int target_st_ = 0xFF;                                                                  // 4B18
    int target_pl_ = 0xFF;                                                                  // 6448
    int target_dir_ = 0xFF;                                                                 // 1ADC
    std::array<std::uint8_t, 4> ends_{0xFF, 0xFF, 0xFF, 0};                                 // AD2E..AD31
    std::array<std::uint8_t, static_cast<std::size_t>(kRoutes * kEntries * 4)> entries_{};  // D72C
    std::array<std::uint8_t, kRoutes> counts_{};                                            // D748
    std::array<std::uint16_t, kRoutes> live_{};                                             // D744
    std::array<std::uint8_t, static_cast<std::size_t>(kRoutes* kEntries)> choices_{};       // D740
    std::array<std::array<std::uint8_t, kSnapBytes>, kRoutes> snaps_{};                     // D772
    std::array<StopRow, kStopRows> list_{};                                                 // 5c31:DDBE
    int list_n_ = 0;                                                                        // 6a1a:4B36
};

StopList make_list(Machine& m, int result) {
    StopList out;
    out.rows = m.rows();
    out.count = m.list_count();
    out.result = result;
    out.error = m.error();
    return out;
}

// 36bd:33ca / 3508 / 35ae and 34c3:000c through the schedule bits of one station.
void write_schedule(Network& net, unsigned slot, int st, int turn, int nibble, int pm) {
    if (st < 0 || !set_stop_fields(net, slot, static_cast<std::size_t>(st), turn, nibble, pm)) {
        OA4_LOG_WARN("transport", "schedule: station {} outside the table", st);
    }
}

// 36bd:318a: writes the schedule bits of row `row` after an action or time button.
void write_row(Network& net, unsigned slot, const StopRow& r, bool time_chosen) {
    const int st = r.station;
    const int t = r.departure;
    const int index = r.flags + (time_chosen ? 64 : 0);
    switch (index) {
        case 0:
            write_schedule(net, slot, st, 0, 15, -1);
            break;
        case 1:
        case 3:
            write_schedule(net, slot, st, 0, 0, 0);  // 34c3:000c(.., 0), then 33ca with time 0
            break;
        case 2:
        case 7:
        case 10:
        case 11:
            write_schedule(net, slot, st, -1, 14, -1);
            break;
        case 5:
            write_schedule(net, slot, st, 1, t % 12, t / 12);
            break;
        case 6:
            write_schedule(net, slot, st, 1, 14, -1);
            break;
        default:  // 4, 8, 9, other: 33ca with the row's time
            write_schedule(net, slot, st, -1, t % 12, t / 12);
            break;
    }
}

}  // namespace

StopList stop_list(const Network& net, unsigned slot, int hour, int sub_tick) {
    if (!is_train_slot(slot) && !is_bus_slot(slot)) {
        StopList out;
        out.result = -2;
        out.error = 6;
        return out;
    }
    Machine m(net, nullptr, slot, hour, sub_tick);
    const int r = m.trace();
    StopList out = make_list(m, r);
    out.start_lost = m.start() == 0xFF && net.vehicles[slot].diagram_id != 0xFF;
    return out;
}

int stop_list_last(const StopList& list) {
    int last = static_cast<int>(kStopRows) - 1;
    while (last >= 0 && list.rows[static_cast<std::size_t>(last)].empty()) {
        --last;
    }
    return std::max(last, 8);
}

bool stop_list_extend(StopList& list, int row) {
    if (row < 0 || row >= static_cast<int>(kStopRows)) {
        return false;
    }
    const int last = stop_list_last(list);
    if (last >= 0x1B || list.rows[static_cast<std::size_t>(row)].empty()) {
        return false;
    }
    for (int i = last; i >= row; --i) {
        list.rows[static_cast<std::size_t>(i + 1)] = list.rows[static_cast<std::size_t>(i)];
    }
    list.rows[static_cast<std::size_t>(row)].station = 0xFF;
    return true;
}

StopEditResult stop_edit(Network& net, const StopEditRequest& req) {
    StopEditResult out;
    if ((!is_train_slot(req.slot) && !is_bus_slot(req.slot)) || net.vehicles[req.slot].model == 0) {
        return out;
    }
    const bool bus = is_bus_slot(req.slot);
    const std::uint8_t speaker = bus ? 0x1A : 0x17;
    // The list as the window shows it (36bd:3272 -> 3a59:02ea); a lost AB station is cleared in the record.
    StopList list = stop_list(net, req.slot, req.hour, req.sub_tick);
    if (list.start_lost) {
        net.vehicles[req.slot].diagram_id = 0xFF;
    }
    auto& rows = list.rows;
    for (unsigned k = 0; k < 4; ++k) {
        (void)stop_list_extend(list, static_cast<int>((req.extend >> (8 * k)) & 0xFFU));
    }
    if (req.row < 0 || req.row >= static_cast<int>(kStopRows)) {
        out.list = list;
        return out;
    }
    const auto ri = static_cast<std::size_t>(req.row);
    int routed = 0;
    const auto run_router = [&](int mode) {
        Machine m(net, &net, req.slot, req.hour, req.sub_tick);
        m.rows() = rows;
        routed = m.route(req.row, mode);
        if (routed == -2) {
            out.refused = true;
            out.message_a = speaker;
            out.message_b = static_cast<std::uint8_t>(0x7F + m.error());
        }
    };
    switch (req.edit) {
        case StopEdit::action: {
            // 36bd:301a then 36bd:318a(slot, row, 0); empty rows and other values do nothing.
            StopRow& r = rows[ri];
            if (r.empty() || req.value < 0 || req.value > 4) {
                break;
            }
            Vehicle& v = net.vehicles[req.slot];
            if (r.flags == 0 && req.value != 0) {
                r.flags = kRowHour;
            }
            switch (req.value) {
                case 0:
                    if (v.diagram_id == r.station) {
                        v.diagram_id = 0xFF;
                    }
                    r.flags = 0;
                    break;
                case 1:
                    if (v.diagram_id == r.station) {
                        v.diagram_id = 0xFF;
                    }
                    r.flags = static_cast<std::uint8_t>((r.flags & kRowHour) | kRowTimed);
                    break;
                case 2:
                    r.flags = static_cast<std::uint8_t>(r.flags | kRowTurn);
                    break;
                case 3:
                    for (StopRow& o : rows) {  // 36bd:3666
                        o.flags = static_cast<std::uint8_t>(o.flags & ~kRowStart);
                    }
                    r.flags = static_cast<std::uint8_t>(r.flags | kRowStart);
                    v.diagram_id = r.station;
                    v.diagram_link = r.dir;
                    break;
                default:
                    r.flags = static_cast<std::uint8_t>((r.flags & (kRowTurn | kRowStart)) | kRowHour);
                    break;
            }
            write_row(net, req.slot, r, false);
            out.done = true;
            break;
        }
        case StopEdit::time: {
            StopRow& r = rows[ri];
            if (r.empty() || req.value < 0 || req.value > 23) {
                break;
            }
            r.departure = static_cast<std::uint8_t>(req.value);
            r.flags = static_cast<std::uint8_t>((r.flags & ~kRowHour) | kRowTimed);
            write_row(net, req.slot, r, true);
            out.done = true;
            break;
        }
        case StopEdit::time_all: {
            if (req.value < 0 || req.value > 23) {
                break;
            }
            for (std::size_t i = ri; i < kStopRows && !rows[i].empty(); ++i) {
                rows[i].departure = static_cast<std::uint8_t>(req.value);
                rows[i].flags = static_cast<std::uint8_t>((rows[i].flags & ~kRowHour) | kRowTimed);
                write_row(net, req.slot, rows[i], true);
                out.done = true;
            }
            break;
        }
        case StopEdit::remove: {
            // 0x3ED: no check of the row; the rows below move up and the router runs for the row (mode 0).
            int last = stop_list_last(list);
            for (int i = req.row; i < last; ++i) {
                rows[static_cast<std::size_t>(i)] = rows[static_cast<std::size_t>(i + 1)];
            }
            if (last >= 0 && last < static_cast<int>(kStopRows)) {
                rows[static_cast<std::size_t>(last)].station = 0xFF;
            }
            run_router(0);
            out.done = routed != -2;
            break;
        }
        case StopEdit::platform_up:
        case StopEdit::platform_down: {
            StopRow& r = rows[ri];
            if (bus || r.empty()) {
                break;
            }
            const bool up = req.edit == StopEdit::platform_up;
            if (up ? r.platform >= 4 : r.platform == 0) {
                break;
            }
            int pl = r.platform + (up ? 1 : -1);
            // 34c3:1ab0 on the station's platform mask.
            static constexpr std::array<unsigned, 5> kMask{1, 4, 0x40, 0x100, 0x1000};
            const auto s = static_cast<std::size_t>(r.station) % kStationCount;
            const unsigned m = static_cast<unsigned>(net.stations.byte(s, kStationTrack + 1)) * 256U +
                               net.stations.byte(s, kStationTrack);
            bool ok = false;
            for (;;) {
                if (pl >= 0 && pl < 5 && (m & kMask[static_cast<std::size_t>(pl)]) != 0) {
                    ok = true;
                    break;
                }
                if (up ? pl > 3 : pl == 0) {
                    break;
                }
                pl += up ? 1 : -1;
            }
            if (!ok) {
                break;
            }
            r.platform = static_cast<std::uint8_t>(pl);
            run_router(up ? 1 : 2);
            out.done = routed != -2;
            break;
        }
        case StopEdit::station: {
            const StopTable& t = bus ? net.bus_stops : net.stations;
            if (req.value < 0 || static_cast<std::size_t>(req.value) >= t.count() ||
                !t.active(static_cast<std::size_t>(req.value)) || rows[ri].station == req.value) {
                break;
            }
            const int old = rows[ri].station;
            rows[ri].station = static_cast<std::uint8_t>(req.value);
            run_router(0);
            if (routed == 0) {
                Vehicle& v = net.vehicles[req.slot];
                if (v.diagram_id == old) {  // the AB mark moves with the row (36bd:2c32)
                    v.diagram_id = rows[ri].station;
                    v.diagram_link = rows[ri].dir;
                }
                out.done = true;
            }
            break;
        }
    }
    // The redraw (36bd:3272 with the check): a refused rebuild or an empty list shows a message.
    out.list = stop_list(net, req.slot, req.hour, req.sub_tick);
    if (!out.refused) {
        if (out.list.result == -2) {
            out.refused = true;
            out.message_a = speaker;
            out.message_b = static_cast<std::uint8_t>(0x7F + out.list.error);
        } else if (out.list.count == 0) {
            out.refused = true;
            out.message_a = speaker;
            out.message_b = 0x84;
        }
    }
    return out;
}

}  // namespace oa4::sim::transport
