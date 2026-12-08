#pragma once
// The schedule diagram (KURSBUCH) of one vehicle (docs/spec/transport.md 4.11, docs/spec/ui.md 17.3): the original
// runs a copy of the vehicle along its route on its own simplified movement rules, ignoring every other vehicle, and
// lists the stops it reaches with their arrival hour, departure hour and platform. Pure function of the network and
// the clock; the network is not changed. It is the stop list of the schedule windows (schedule.hpp, the same routine
// 3a59:02ea) in another shape.
//
//   const Diagram d = schedule_diagram(net, state.hour, state.sub_tick, slot);
//   for (const DiagramRow& r : d.rows) { ... r.station, r.arrive, r.depart ... }

#include <cstdint>
#include <vector>

#include "oa4/sim/transport/network.hpp"
#include "oa4/sim/transport/schedule.hpp"

namespace oa4::sim::transport {

inline constexpr std::size_t kDiagramRows = kStopRows;  // 5c31:DDBE holds 28 rows of 6 bytes

// Row flags (byte 1 of a row), those of the stop list.
inline constexpr std::uint8_t kDiagramFixedTime = kRowTimed;  // nibble < 12: departure at a fixed hour
inline constexpr std::uint8_t kDiagramOneHour = kRowHour;     // nibble 14: one-hour stop
inline constexpr std::uint8_t kDiagramTurn = kRowTurn;        // the TURN bit of the stop is set
inline constexpr std::uint8_t kDiagramFirst = kRowStart;      // first row of a list that starts at the vehicle's link

struct DiagramRow {
    int station = 0;         // AS index (trains) or SB index (buses)
    std::uint8_t flags = 0;  // 0 = passes through (nibble 15), else the kDiagram* bits
    int arrive = 0;          // hour 0..23
    int depart = 0;          // hour 0..23 (15 when the vehicle passes through)
    int platform = 0;        // platform index of the station (0 for buses)
    int direction = 0;       // direction of the head when it stopped (low nibble of the list entry)
    bool operator==(const DiagramRow&) const = default;
};

struct Diagram {
    std::vector<DiagramRow> rows;  // at most kDiagramRows
    // 0 = built; -1 = the vehicle came back to its start without reaching a stop; -2 = no diagram (empty slot, not
    // on the map, step limit, list full, no stop where it stands).
    int status = 0;
    // The original's error code DS:0x1E78: 1 step limit, 2 list full, 3 no stop / no route choice, 6 empty slot,
    // 7 not on the map; 0 = none.
    int error = 0;
};

// The diagram of vehicle `slot` (0..29 trains, 30..49 and 52..61 buses) at clock hour:sub_tick (sub_tick 0..311).
[[nodiscard]] Diagram schedule_diagram(const Network& net, int hour, int sub_tick, unsigned slot);

}  // namespace oa4::sim::transport
