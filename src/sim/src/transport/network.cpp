#include "oa4/sim/transport/network.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"

namespace oa4::sim::transport {
namespace {

bool check_size(const char* name, std::size_t actual, std::size_t expected) {
    if (actual != expected) {
        OA4_LOG_ERROR("transport", "Network: {} has {} bytes, expected {}", name, actual, expected);
        return false;
    }
    return true;
}

std::uint16_t le16(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8U));
}

std::uint16_t be16(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint16_t>((b[at] << 8U) | b[at + 1]);
}

void put16(std::span<std::uint8_t> b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<std::uint8_t>(v & 0xFFU);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8U);
}

void put16be(std::span<std::uint8_t> b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<std::uint8_t>(v >> 8U);
    b[at + 1] = static_cast<std::uint8_t>(v & 0xFFU);
}

}  // namespace

Vehicle Vehicle::from_bytes(std::span<const std::uint8_t, kVehicleBytes> b) {
    Vehicle v;
    v.flags = b[0x00];
    v.model = b[0x01];
    for (std::size_t j = 0; j < kCarsMax; ++j) {
        v.cars[j] = {.x = b[0x02 + 3 * j], .y = b[0x03 + 3 * j], .level = b[0x04 + 3 * j]};
    }
    std::copy_n(b.begin() + 0x11, v.dirs.size(), v.dirs.begin());
    v.cars_n = b[0x17];
    v.load = b[0x18];
    v.countdown = b[0x19];
    v.last_x = b[0x1A];
    v.last_y = b[0x1B];
    v.state = b[0x1C];
    v.speed_delay = b[0x1D];
    v.speed_countdown = b[0x1E];
    v.income_today = be16(b, 0x1F);  // day counters are big-endian (4.1)
    v.cost_today = be16(b, 0x21);
    v.month_mask = le16(b, 0x23);
    v.diagram_link = b[0x25];
    v.diagram_id = b[0x26];
    std::copy_n(b.begin() + 0x27, kCarsMax, v.sprite_codes.begin());
    v.station = b[0x2C];
    v.run_counter = b[0x2D];
    std::copy_n(b.begin() + 0x2E, v.name.size(), v.name.begin());
    return v;
}

std::array<std::uint8_t, kVehicleBytes> Vehicle::to_bytes() const {
    std::array<std::uint8_t, kVehicleBytes> b{};
    b[0x00] = flags;
    b[0x01] = model;
    for (std::size_t j = 0; j < kCarsMax; ++j) {
        b[0x02 + 3 * j] = cars[j].x;
        b[0x03 + 3 * j] = cars[j].y;
        b[0x04 + 3 * j] = cars[j].level;
    }
    std::ranges::copy(dirs, b.begin() + 0x11);
    b[0x17] = cars_n;
    b[0x18] = load;
    b[0x19] = countdown;
    b[0x1A] = last_x;
    b[0x1B] = last_y;
    b[0x1C] = state;
    b[0x1D] = speed_delay;
    b[0x1E] = speed_countdown;
    put16be(b, 0x1F, income_today);
    put16be(b, 0x21, cost_today);
    put16(b, 0x23, month_mask);
    b[0x25] = diagram_link;
    b[0x26] = diagram_id;
    std::ranges::copy(sprite_codes, b.begin() + 0x27);
    b[0x2C] = station;
    b[0x2D] = run_counter;
    std::ranges::copy(name, b.begin() + 0x2E);
    return b;
}

unsigned Vehicle::n() const noexcept {
    return std::clamp<unsigned>(cars_n, 1U, kCarsMax);
}

std::uint8_t StopTable::byte(std::size_t i, std::size_t off) const {
    return bytes_.at(i * stride_ + off);
}

void StopTable::set_byte(std::size_t i, std::size_t off, std::uint8_t v) {
    bytes_.at(i * stride_ + off) = v;
}

std::uint16_t StopTable::stat(std::size_t i, std::size_t k) const {
    return static_cast<std::uint16_t>((byte(i, k) << 8U) | byte(i, k + 1));
}

void StopTable::set_stat(std::size_t i, std::size_t k, std::uint16_t v) {
    set_byte(i, k, static_cast<std::uint8_t>(v >> 8U));
    set_byte(i, k + 1, static_cast<std::uint8_t>(v & 0xFFU));
}

void StopTable::add_stat(std::size_t i, std::size_t k, std::uint32_t v, bool exact_cap) {
    if (exact_cap) {
        const auto s = static_cast<std::uint16_t>(std::min<std::uint32_t>(stat(i, k) + v, kStatMax));
        set_byte(i, k, static_cast<std::uint8_t>(s >> 8U));
        set_byte(i, k + 1, static_cast<std::uint8_t>(s & 0xFFU));
        return;
    }
    // 4390:000c, 16-bit with a signed cap (transport.md 4.6): sums that jump past 32,767 escape the cap, and values
    // >= 32,768 gain 1 in the high byte per update when the low byte is not 0 (signed /256 and %256).
    auto s = static_cast<std::uint16_t>(stat(i, k) + v);
    if (s > kStatMax && s < 0x8000U) {
        s = kStatMax;
    }
    const auto high = static_cast<std::uint8_t>((s >= 0x8000U ? static_cast<std::uint16_t>(s + 255U) : s) >> 8U);
    set_byte(i, k, high);
    set_byte(i, k + 1, static_cast<std::uint8_t>(s & 0xFFU));
}

bool FreightStops::empty() const noexcept {
    return *this == FreightStops{};
}

void FreightStops::clear_slot(std::size_t slot) noexcept {
    if (slot < blocked.size()) {
        blocked[slot].fill(0);
        origin[slot] = {};
    }
}

void FreightStops::station_created(std::size_t i) noexcept {
    if (i < kStationCount) {
        for (auto& row : blocked) {
            row[i] = 0;
        }
    }
}

void FreightStops::station_deleted(std::size_t i) noexcept {
    if (i >= kStationCount) {
        return;
    }
    for (auto& row : blocked) {
        std::copy(row.begin() + static_cast<std::ptrdiff_t>(i) + 1, row.end(),
                  row.begin() + static_cast<std::ptrdiff_t>(i));
        row.back() = 0;
    }
}

bool ExtraBuses::fresh() const noexcept {
    return *this == ExtraBuses{};
}

void ExtraBuses::stop_created(std::size_t i) noexcept {
    if (i < kBusStopCount) {
        turn[i].fill(0);
        pm[i].fill(0);
        nibble[i].fill(kFreshNibble);
    }
}

void ExtraBuses::stop_deleted(std::size_t i, std::size_t last) noexcept {
    if (i >= kBusStopCount || last >= kBusStopCount || last < i) {
        return;
    }
    for (auto* rows : {&turn, &pm, &nibble}) {
        std::copy(rows->begin() + static_cast<std::ptrdiff_t>(i) + 1,
                  rows->begin() + static_cast<std::ptrdiff_t>(last) + 1,
                  rows->begin() + static_cast<std::ptrdiff_t>(i));
    }
    stop_created(last);
}

void ExtraBuses::junction_created(std::size_t i) noexcept {
    if (i < kPbRecords) {
        pb[i].fill(0);
    }
}

void ExtraBuses::junction_deleted(std::size_t i, std::size_t last) noexcept {
    if (i >= kPbRecords || last >= kPbRecords || last < i) {
        return;
    }
    std::copy(pb.begin() + static_cast<std::ptrdiff_t>(i) + 1, pb.begin() + static_cast<std::ptrdiff_t>(last) + 1,
              pb.begin() + static_cast<std::ptrdiff_t>(i));
    pb[last].fill(0);
}

StopFields stop_fields(const Network& net, unsigned slot, std::size_t stop) {
    const bool bus = is_bus_slot(slot);
    const StopTable& t = bus ? net.bus_stops : net.stations;
    if (stop >= t.count() || slot >= kAllSlots) {
        return {};
    }
    if (is_extra_bus_slot(slot)) {
        const std::size_t e = slot - kFirstExtraBusSlot;
        const ExtraBuses& x = net.extra_buses;
        return {.turn = x.turn[stop][e], .pm = x.pm[stop][e], .nibble = x.nibble[stop][e]};
    }
    const unsigned i = bus ? bus_index(slot) : slot;
    const unsigned nib = t.byte(stop, kStopNibbles + i / 2);
    return {.turn = (t.byte(stop, kStopTurn + i / 8) >> (i % 8)) & 1U,
            .pm = (t.byte(stop, kStopPm + i / 8) >> (i % 8)) & 1U,
            .nibble = (i % 2 == 0) ? (nib & 15U) : (nib >> 4U)};
}

bool set_stop_fields(Network& net, unsigned slot, std::size_t stop, int turn, int nibble, int pm) {
    const bool bus = is_bus_slot(slot);
    StopTable& t = bus ? net.bus_stops : net.stations;
    if (stop >= t.count() || slot >= kAllSlots) {
        return false;
    }
    if (is_extra_bus_slot(slot)) {
        const std::size_t e = slot - kFirstExtraBusSlot;
        ExtraBuses& x = net.extra_buses;
        if (turn >= 0) {
            x.turn[stop][e] = turn != 0 ? 1 : 0;
        }
        if (pm >= 0) {
            x.pm[stop][e] = pm != 0 ? 1 : 0;
        }
        if (nibble >= 0) {
            x.nibble[stop][e] = static_cast<std::uint8_t>(nibble & 15);
        }
        return true;
    }
    // Slots 50 / 51 index past the 30 train bits like the original's writes (they land in other bytes of the record).
    const unsigned i = bus ? bus_index(slot) : slot;
    const auto bit = static_cast<std::uint8_t>(1U << (i % 8));
    if (turn >= 0) {
        const std::uint8_t b = t.byte(stop, kStopTurn + i / 8);
        t.set_byte(stop, kStopTurn + i / 8, static_cast<std::uint8_t>(turn != 0 ? (b | bit) : (b & ~bit)));
    }
    if (pm >= 0) {
        const std::uint8_t b = t.byte(stop, kStopPm + i / 8);
        t.set_byte(stop, kStopPm + i / 8, static_cast<std::uint8_t>(pm != 0 ? (b | bit) : (b & ~bit)));
    }
    if (nibble >= 0) {
        const std::size_t off = kStopNibbles + i / 2;
        const unsigned sh = (i % 2) * 4;
        const std::uint8_t b = t.byte(stop, off);
        t.set_byte(stop, off,
                   static_cast<std::uint8_t>((b & ~(15U << sh)) | ((static_cast<unsigned>(nibble) & 15U) << sh)));
    }
    return true;
}

std::uint8_t pb_field_byte(const Network& net, std::size_t record, unsigned slot) {
    if (record >= kPbRecords || !is_bus_slot(slot)) {
        return 0;
    }
    if (is_extra_bus_slot(slot)) {
        return net.extra_buses.pb[record][slot - kFirstExtraBusSlot];
    }
    return net.pb[record * kPbBytes + 3 + bus_index(slot)];
}

void set_pb_field_byte(Network& net, std::size_t record, unsigned slot, std::uint8_t value) {
    if (record >= kPbRecords || !is_bus_slot(slot)) {
        OA4_LOG_WARN("transport", "PB field of slot {} in record {} not written (no bus or outside the table)", slot,
                     record);
        return;
    }
    if (is_extra_bus_slot(slot)) {
        net.extra_buses.pb[record][slot - kFirstExtraBusSlot] = value;
    } else {
        net.pb[record * kPbBytes + 3 + bus_index(slot)] = value;
    }
}

bool Network::extra_buses_used() const noexcept {
    return std::any_of(vehicles.begin() + kFirstExtraBusSlot, vehicles.end(),
                       [](const Vehicle& v) { return v.model != 0; });
}

bool Network::load_records(std::span<const std::uint8_t> at, std::span<const std::uint8_t> as,
                           std::span<const std::uint8_t> sb, std::span<const std::uint8_t> ap_file,
                           std::span<const std::uint8_t> pb_file) {
    if (!check_size("AT", at.size(), kSlots * kVehicleBytes) || !check_size("AS", as.size(), stations.raw().size()) ||
        !check_size("SB", sb.size(), bus_stops.raw().size()) || !check_size("AP", ap_file.size(), ap.size()) ||
        !check_size("PB", pb_file.size(), pb.size())) {
        return false;
    }
    for (std::size_t s = 0; s < kSlots; ++s) {
        vehicles[s] = Vehicle::from_bytes(at.subspan(s * kVehicleBytes).first<kVehicleBytes>());
    }
    // The extra bus slots (#377) are not in AT.DAT: the save sidecar fills them after this.
    std::fill(vehicles.begin() + kFirstExtraBusSlot, vehicles.end(), Vehicle{});
    extra_buses = {};
    std::ranges::copy(as, stations.raw().begin());
    std::ranges::copy(sb, bus_stops.raw().begin());
    ap.assign(ap_file.begin(), ap_file.end());
    pb.assign(pb_file.begin(), pb_file.end());
    return true;
}

std::vector<std::uint8_t> Network::at_bytes() const {
    std::vector<std::uint8_t> out;
    out.reserve(kSlots * kVehicleBytes);
    for (std::size_t s = 0; s < kSlots; ++s) {  // AT.DAT: the extra bus slots (#377) go to the sidecar
        const auto b = vehicles[s].to_bytes();
        out.insert(out.end(), b.begin(), b.end());
    }
    return out;
}

std::uint8_t Network::far_byte(std::uint32_t off) const {
    const auto in = [off](std::uint32_t base, std::size_t size) { return off >= base && off - base < size; };
    if (in(kFarSb, bus_stops.raw().size())) {
        return bus_stops.raw()[off - kFarSb];
    }
    if (in(kFarPb, pb.size())) {
        return pb[off - kFarPb];
    }
    if (in(kFarDb, kCellTypes * kDbLevels)) {  // DB.DAT's 512 rows (the unlimited catalogue's are not in the frame)
        return map.db[off - kFarDb];
    }
    if (in(kFarDc, 2 * map.dc.size())) {
        const std::uint16_t w = map.dc[(off - kFarDc) / 2];
        return static_cast<std::uint8_t>(((off - kFarDc) % 2 == 0) ? (w & 0xFFU) : (w >> 8U));
    }
    if (in(kFarDr, map.dr.size())) {
        return map.dr[off - kFarDr];
    }
    if (in(kFarAp, ap.size())) {
        return ap[off - kFarAp];
    }
    if (in(kFarAs, stations.raw().size())) {
        return stations.raw()[off - kFarAs];
    }
    if (in(kFarAt, kSlots * kVehicleBytes)) {
        const std::uint32_t rel = off - kFarAt;
        return vehicles[rel / kVehicleBytes].to_bytes()[rel % kVehicleBytes];
    }
    OA4_LOG_WARN("transport", "far_byte: 5c31:{:04X} is not modelled (outside the transport buffers), reading 0", off);
    return 0;
}

bool Network::set_far_byte(std::uint32_t off, std::uint8_t value) {
    if (off < kFarAt || off - kFarAt >= kSlots * kVehicleBytes) {
        OA4_LOG_WARN("transport", "set_far_byte: 5c31:{:04X} is not in AT, write of {:#04x} skipped", off, value);
        return false;
    }
    const std::uint32_t rel = off - kFarAt;
    Vehicle& v = vehicles[rel / kVehicleBytes];
    auto bytes = v.to_bytes();
    bytes[rel % kVehicleBytes] = value;
    v = Vehicle::from_bytes(bytes);
    return true;
}

}  // namespace oa4::sim::transport
