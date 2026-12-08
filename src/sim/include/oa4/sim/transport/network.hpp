#pragma once
// The transport network state: vehicles (AT.DAT, 52 x 64 bytes), railway stations (AS.DAT, 60 x 60), bus stops
// (SB.DAT, 40 x 52), junction choices (AP.DAT 100 x 7, PB.DAT 150 x 23), the map layers they run on and the city
// inputs of demand (docs/spec/transport.md 2, 3.5, 4.1, 4.8; formats/saves.md 5-7).
//
// Vehicles are typed records with an exact byte round trip; stations, stops and junction lists stay raw bytes with
// named offsets because the original reads some fields across record boundaries (quirks of slots 50/51), which
// far_byte() reproduces with the original's buffer layout in the far data segment 5c31.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/map_layers.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::sim::transport {

inline constexpr unsigned kSlots = 52;  // the original's AT records: trains 0..29, buses 30..49, Super Projects 50/51
inline constexpr unsigned kFirstBusSlot = 30;
inline constexpr unsigned kFirstProjectSlot = 50;
// Remake, Modern rule switch tweak.more_buses (#377, transport.md 3.8.5j): ten bus slots beyond the original's twenty.
// They follow the AT table (52..61), so every original slot keeps its number and its tick; AT.DAT holds slots 0..51,
// the save sidecar the rest ("extra_buses"). Bus k (1..30) is slot 29 + k for k <= 20, else 31 + k.
inline constexpr unsigned kExtraBusSlots = 10;
inline constexpr unsigned kFirstExtraBusSlot = kSlots;
inline constexpr unsigned kAllSlots = kSlots + kExtraBusSlots;
inline constexpr unsigned kOriginalBuses = kFirstProjectSlot - kFirstBusSlot;
inline constexpr unsigned kMaxBuses = kOriginalBuses + kExtraBusSlots;
static_assert(kExtraBusSlots == kExtraBusRecords && kSlots == kVehicleSlots);
inline constexpr unsigned kCarsMax = 5;
inline constexpr std::size_t kVehicleBytes = 64;
inline constexpr std::size_t kStationCount = 60;
inline constexpr std::size_t kStationBytes = 60;
inline constexpr std::size_t kBusStopCount = 40;
inline constexpr std::size_t kBusStopBytes = 52;
inline constexpr std::size_t kApRecords = 100;
inline constexpr std::size_t kApBytes = 7;
inline constexpr std::size_t kPbRecords = 150;
inline constexpr std::size_t kPbBytes = 23;

// Slot classes: every test of "train, bus or Super Project train" goes through these (never a plain range).
[[nodiscard]] constexpr bool is_train_slot(unsigned slot) noexcept {
    return slot < kFirstBusSlot;
}
[[nodiscard]] constexpr bool is_extra_bus_slot(unsigned slot) noexcept {
    return slot >= kFirstExtraBusSlot && slot < kAllSlots;
}
[[nodiscard]] constexpr bool is_bus_slot(unsigned slot) noexcept {
    return (slot >= kFirstBusSlot && slot < kFirstProjectSlot) || is_extra_bus_slot(slot);
}
[[nodiscard]] constexpr bool is_project_slot(unsigned slot) noexcept {
    return slot >= kFirstProjectSlot && slot < kSlots;
}
// Bus number - 1 (0..29) of a bus slot; it is also the bus's index into the per-bus fields of SB / PB records (0..19)
// and of ExtraBuses (20..29, minus 20).
[[nodiscard]] constexpr unsigned bus_index(unsigned slot) noexcept {
    return is_extra_bus_slot(slot) ? kOriginalBuses + (slot - kFirstExtraBusSlot) : slot - kFirstBusSlot;
}
[[nodiscard]] constexpr unsigned bus_slot(unsigned index) noexcept {
    return index < kOriginalBuses ? kFirstBusSlot + index : kFirstExtraBusSlot + (index - kOriginalBuses);
}
// Buses the game may hold: 30 with tweak.more_buses, else the original's 20.
[[nodiscard]] constexpr unsigned bus_count(const RuleOptions& rules) noexcept {
    return rules.tweak.more_buses ? kMaxBuses : kOriginalBuses;
}

// AT byte 0 flags (4.1).
inline constexpr std::uint8_t kFlagOnMap = 0x01;
inline constexpr std::uint8_t kFlagSlotBit = 0x04;
inline constexpr std::uint8_t kFlagOutside = 0x08;  // waiting outside the map after a portal
inline constexpr std::uint8_t kFlagReversed = 0x10;
inline constexpr std::uint8_t kFlagFreight = 0x20;

// AT byte 0x1C.
enum class VehicleState : std::uint8_t {
    none = 0,    // Super Project trains until their first stop
    bought = 1,  // bought or removed from the map
    running = 2,
    stop_short = 3,  // stopping, < 7 turns
    stop_long = 4,   // stopping, >= 7 turns
    blocked = 6,
};

struct Car {
    std::uint8_t x = 0;
    std::uint8_t y = 0;
    std::uint8_t level = 0;  // bits 0-3 level, bits 4-7 slope sub-step
    bool operator==(const Car&) const = default;
};

// One AT record (transport.md 4.1).
struct Vehicle {
    std::uint8_t flags = 0;                             // 0x00
    std::uint8_t model = 0;                             // 0x01, 0 = empty slot
    std::array<Car, kCarsMax> cars{};                   // 0x02 + 3j, car 0 = head
    std::array<std::uint8_t, 6> dirs{};                 // 0x11: direction history d[0..5]
    std::uint8_t cars_n = 0;                            // 0x17
    std::uint8_t load = 0;                              // 0x18: passengers / 10 or material units
    std::uint8_t countdown = 0;                         // 0x19: stop countdown (turns)
    std::uint8_t last_x = 0;                            // 0x1A: last stopping place
    std::uint8_t last_y = 0;                            // 0x1B
    std::uint8_t state = 0;                             // 0x1C (VehicleState)
    std::uint8_t speed_delay = 0;                       // 0x1D
    std::uint8_t speed_countdown = 0;                   // 0x1E
    std::uint16_t income_today = 0;                     // 0x1F (u16, big-endian in the record)
    std::uint16_t cost_today = 0;                       // 0x21 (same)
    std::uint16_t month_mask = 0;                       // 0x23: no run in month m if bit m-1 is set
    std::uint8_t diagram_link = 0;                      // 0x25 (schedule-diagram UI)
    std::uint8_t diagram_id = 0;                        // 0x26 (0xFF = none)
    std::array<std::uint8_t, kCarsMax> sprite_codes{};  // 0x27: car sprite 0x140 + code
    std::uint8_t station = 0;                           // 0x2C: current AS or SB index
    std::uint8_t run_counter = 0;                       // 0x2D: running-cost turn counter 0..9
    std::array<std::uint8_t, 18> name{};                // 0x2E: NUL-terminated

    [[nodiscard]] static Vehicle from_bytes(std::span<const std::uint8_t, kVehicleBytes> b);
    [[nodiscard]] std::array<std::uint8_t, kVehicleBytes> to_bytes() const;

    [[nodiscard]] bool on_map() const noexcept { return (flags & kFlagOnMap) != 0; }
    // Number of cars 1..5 (a corrupt record is clamped so arrays are never overrun).
    [[nodiscard]] unsigned n() const noexcept;
    bool operator==(const Vehicle&) const = default;
};

// Byte offsets shared by AS and SB records (4.8).
inline constexpr std::size_t kStopX = 0x00;
inline constexpr std::size_t kStopY = 0x01;
inline constexpr std::size_t kStopLevel = 0x02;
inline constexpr std::size_t kStopKind = 0x03;  // bits 0-2 orientation, bits 4-6 size class
inline constexpr std::size_t kStatGrowth = 0x04;
inline constexpr std::size_t kStatPassengers = 0x06;
inline constexpr std::size_t kStatRevenue = 0x08;
inline constexpr std::size_t kStatFreight = 0x0A;
inline constexpr std::size_t kStopLastHour = 0x21;
inline constexpr std::size_t kStopTurn = 0x22;
inline constexpr std::size_t kStopPm = 0x26;
inline constexpr std::size_t kStopNibbles = 0x2A;
inline constexpr std::size_t kStationTrack = 0x3A;  // AS only: 2-bit fields of the 7 track cells
inline constexpr std::uint16_t kStatMax = 30'000;

// A dense table of fixed-size records (AS or SB); a record is in use while byte 0 != 0.
class StopTable {
public:
    StopTable(std::size_t count, std::size_t stride) : count_(count), stride_(stride), bytes_(count * stride, 0) {}

    [[nodiscard]] std::size_t count() const noexcept { return count_; }
    [[nodiscard]] std::size_t stride() const noexcept { return stride_; }
    [[nodiscard]] std::span<std::uint8_t> raw() noexcept { return bytes_; }
    [[nodiscard]] std::span<const std::uint8_t> raw() const noexcept { return bytes_; }

    [[nodiscard]] std::uint8_t byte(std::size_t i, std::size_t off) const;
    void set_byte(std::size_t i, std::size_t off, std::uint8_t v);
    [[nodiscard]] bool active(std::size_t i) const { return byte(i, kStopX) != 0; }
    [[nodiscard]] int x(std::size_t i) const { return byte(i, kStopX); }
    [[nodiscard]] int y(std::size_t i) const { return byte(i, kStopY); }
    [[nodiscard]] std::uint8_t level(std::size_t i) const { return byte(i, kStopLevel); }
    [[nodiscard]] int orientation(std::size_t i) const { return byte(i, kStopKind) & 7; }
    [[nodiscard]] unsigned size_class(std::size_t i) const { return (byte(i, kStopKind) >> 4U) & 7U; }
    // Statistic k (4, 6, 8, 10): big-endian u16; add_stat is the 16-bit update of 4390:000c with its signed cap at
    // 30,000 and the creep above 32,767 (transport.md 4.6).
    [[nodiscard]] std::uint16_t stat(std::size_t i, std::size_t k) const;
    void set_stat(std::size_t i, std::size_t k, std::uint16_t v);
    // exact_cap (fix.transport.station_stat_cap): the sum saturates at 30,000.
    void add_stat(std::size_t i, std::size_t k, std::uint32_t v, bool exact_cap = false);

private:
    std::size_t count_;
    std::size_t stride_;
    std::vector<std::uint8_t> bytes_;
};

// Totals for tests, logs and the CLI (not part of the original state).
struct Counters {
    std::uint64_t moves = 0;
    std::uint64_t arrivals = 0;   // station stops (PASS excluded)
    std::uint64_t boardings = 0;  // countdown-3 boardings
    std::uint64_t reversals = 0;
    std::uint64_t blocked_turns = 0;
    std::uint64_t portal_arrivals = 0;
    std::uint64_t freight_transfers = 0;
};

// Remake, Modern rule switch tweak.freight_stop_control (#200, transport.md 4.6a): per train and station whether a
// freight train may load or unload there, and where its present load was picked up (the revenue base). All zero = the
// original's automatic rule. Not in the original's files: the save sidecar keeps it ("freight_stops"); it is kept but
// ignored while the switch is off.
struct FreightStops {
    static constexpr std::uint8_t kNoLoad = 0x01;    // the train never picks up material at this station
    static constexpr std::uint8_t kNoUnload = 0x02;  // the train never delivers material at this station
    static constexpr std::uint8_t kMask = kNoLoad | kNoUnload;
    struct Origin {
        std::uint8_t x = 0;
        std::uint8_t y = 0;
        bool set = false;
        bool operator==(const Origin&) const = default;
    };
    std::array<std::array<std::uint8_t, kStationCount>, kFirstBusSlot> blocked{};  // [train slot][AS record]
    std::array<Origin, kFirstBusSlot> origin{};  // map cell of the station (or portal) the load came from

    [[nodiscard]] bool empty() const noexcept;
    // A train bought or sold: back to the automatic rule, no pick-up place.
    void clear_slot(std::size_t slot) noexcept;
    // AS record `i` created (no train has a setting there yet) or deleted (the later records move down by one).
    void station_created(std::size_t i) noexcept;
    void station_deleted(std::size_t i) noexcept;
    bool operator==(const FreightStops&) const = default;
};

// The per-bus fields of buses 21..30 (#377, slots 52..61) that the original keeps in fixed fields of 20 buses: in each
// SB record the TURN / PM bits and the departure nibble (0x22.., 0x26.., 0x2A..), in each PB record the junction field
// byte (3 + bus). Index [record][slot - 52]; they move with their records like the SB / PB bytes. Not in the original's
// files: the save sidecar keeps the values that differ from a fresh record ("extra_buses").
struct ExtraBuses {
    static constexpr std::uint8_t kFreshNibble = 14;  // a new stop: one hour (the 0xEE of 1f6e:1802)
    using StopRow = std::array<std::uint8_t, kExtraBusSlots>;
    std::array<StopRow, kBusStopCount> turn{};
    std::array<StopRow, kBusStopCount> pm{};
    std::array<StopRow, kBusStopCount> nibble = fresh_nibbles();
    std::array<StopRow, kPbRecords> pb{};
    // The bus 21..30 (slot 52..61) picked in the Spielinfo timetable, 0 = none (#383; the original's AV word cannot
    // name it, so it is kept here and in the sidecar).
    std::uint8_t diagram_vehicle = 0;

    // Every field as in fresh records (nothing to save).
    [[nodiscard]] bool fresh() const noexcept;
    // SB record i created (fresh fields) or deleted (the later records up to `last` move down, `last` becomes fresh).
    void stop_created(std::size_t i) noexcept;
    void stop_deleted(std::size_t i, std::size_t last) noexcept;
    // PB record i created (zero) or deleted (the later records up to `last` move down).
    void junction_created(std::size_t i) noexcept;
    void junction_deleted(std::size_t i, std::size_t last) noexcept;
    bool operator==(const ExtraBuses&) const = default;

private:
    static std::array<StopRow, kBusStopCount> fresh_nibbles() noexcept {
        std::array<StopRow, kBusStopCount> a{};
        for (StopRow& r : a) {
            r.fill(kFreshNibble);
        }
        return a;
    }
};

// The schedule fields of vehicle `slot` at record `stop` of its stop table (AS for trains, SB for buses; transport.md
// 4.8): TURN bit, PM bit and departure nibble at index i (trains: the slot, buses: bus_index). Plain record reads; the
// reads of slots 50 / 51 past their AS record (quirk 3) stay with their callers (far_byte). Extra buses read
// ExtraBuses. A stop outside the table reads 0.
struct StopFields {
    unsigned turn = 0;
    unsigned pm = 0;
    unsigned nibble = 0;
};
struct Network;
[[nodiscard]] StopFields stop_fields(const Network& net, unsigned slot, std::size_t stop);
// Writes them (a negative value leaves its field as it is). False (nothing written) for a stop outside the table.
bool set_stop_fields(Network& net, unsigned slot, std::size_t stop, int turn, int nibble, int pm);
// The PB field byte of bus `slot` in junction record `record` (3.5); 0 outside the table or for a non-bus slot.
[[nodiscard]] std::uint8_t pb_field_byte(const Network& net, std::size_t record, unsigned slot);
void set_pb_field_byte(Network& net, std::size_t record, unsigned slot, std::uint8_t value);

// The switch of FreightStops (tweak.freight_stop_control; Classic runs keep the original rules, so it is off there).
[[nodiscard]] inline bool freight_stops_on(const RuleOptions& rules) noexcept {
    return rules.tweak.freight_stop_control;
}

struct Network {
    Tables tables{};
    // Rule options of the running game (rules.hpp); Simulation::attach copies its own here, the city reads them here.
    RuleOptions rules{};
    MapLayers map{};
    CityInputs city{};
    // Slots 0..51 are the AT records; 52..61 the extra buses of tweak.more_buses (#377), empty without the switch.
    std::array<Vehicle, kAllSlots> vehicles{};
    StopTable stations{kStationCount, kStationBytes};
    StopTable bus_stops{kBusStopCount, kBusStopBytes};
    std::vector<std::uint8_t> ap = std::vector<std::uint8_t>(kApRecords * kApBytes, 0);
    std::vector<std::uint8_t> pb = std::vector<std::uint8_t>(kPbRecords * kPbBytes, 0);
    Counters counters{};
    Events news{};  // news raised by vehicles (EventKind::transport_news), taken by the UI
    // News 3 (blocked vehicle at 8:00, 4.7): shown mark (bit 7 of DS:0x5605 + 3) and its weekly countdown
    // (DS:0x5731 + 3); the mark is cleared by the Monday 0:00 job when the countdown runs out (news_weekly()).
    bool news3_shown = false;
    std::uint8_t news3_countdown = 0;
    // Running cell count of the drag tools (5c31:DE86): 0 at the start of every drag that passes the start checks,
    // +1 per build-mode cell before its write; bridge pillars are left out where it is 2 mod 3 (transport.md 3.8.2b).
    // Not saved by the original.
    std::uint16_t drag_cells = 0;
    // Variant of the construction tool opened last (5c31:DE6A): the station / bus-stop type of tools 3 and 8, the
    // track variant (0 = straight drag, 1..4 slopes) of the track tools. The station window takes the orientation of
    // its EXPAND land area from it (quirk, transport.md 3.8.4). Not saved by the original.
    std::int16_t tool_variant = 0;
    // A player portal was built or removed in this game (remake, #133, portal.hpp): the save lists the remake extra
    // "player_portals" and is remake-only. Not in the original's files; a loaded game keeps its sidecar's list.
    bool player_portals_used = false;
    // An S-Bahn drag turned a station track other than platform 5 into S-Bahn track (remake, #199,
    // tweak.monorail_any_platform): the save lists the remake extra "monorail_station_track" and is remake-only (the
    // original's station rebuild would turn that track back). Not in the original's files.
    bool monorail_station_track_used = false;
    // Per-stop freight settings of tweak.freight_stop_control (#200); see FreightStops.
    FreightStops freight{};
    // Per-bus SB / PB fields of buses 21..30 (#377); see ExtraBuses.
    ExtraBuses extra_buses{};

    // True while a bus stands in one of the slots 52..61 (the game then needs tweak.more_buses).
    [[nodiscard]] bool extra_buses_used() const noexcept;

    // Fills the records from the raw files AT/AS/SB/AP/PB (sizes as saves.md 1); the extra bus slots and their fields
    // become empty / fresh. Returns false and logs the offending file if a size is wrong (nothing is changed then).
    bool load_records(std::span<const std::uint8_t> at, std::span<const std::uint8_t> as,
                      std::span<const std::uint8_t> sb, std::span<const std::uint8_t> ap_file,
                      std::span<const std::uint8_t> pb_file);
    [[nodiscard]] std::vector<std::uint8_t> at_bytes() const;

    // A byte of the far data segment 5c31 at offset `off`, as far as the transport buffers cover it (SB 0x04C4, PB
    // 0x0CE4, DB 0x1D46, DC 0x3D46, DR 0x4946, AP 0x794C, AS 0x7C08, AT 0x8A18 .. 0x9718); other offsets read 0
    // with a warning. Used for the reads that leave their record in the original.
    [[nodiscard]] std::uint8_t far_byte(std::uint32_t off) const;
    // Writes a byte of the AT buffer (0x8A18 .. 0x9717) at 5c31 offset `off` into its vehicle record (the stray map
    // writes of the city rules, city-and-market.md 1.12). False (nothing written) for any other offset.
    bool set_far_byte(std::uint32_t off, std::uint8_t value);
};

// 5c31 offsets of the buffers (saves.md 1).
inline constexpr std::uint32_t kFarSb = 0x04C4;
inline constexpr std::uint32_t kFarPb = 0x0CE4;
inline constexpr std::uint32_t kFarDb = 0x1D46;
inline constexpr std::uint32_t kFarDc = 0x3D46;
inline constexpr std::uint32_t kFarDr = 0x4946;
inline constexpr std::uint32_t kFarAp = 0x794C;
inline constexpr std::uint32_t kFarAs = 0x7C08;
inline constexpr std::uint32_t kFarAt = 0x8A18;

}  // namespace oa4::sim::transport
