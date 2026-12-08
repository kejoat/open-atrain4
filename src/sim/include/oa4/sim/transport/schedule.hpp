#pragma once
// The stop list of the schedule windows 34 / 39 and its edits (docs/spec/transport.md 4.10, ui.md 16.4).
//
// The original does not store a vehicle's stop list: every time the window shows it, a dry run of the vehicle
// (`3a59:02ea`, the "route trace") drives a copy of the vehicle through the network with the schedule rules until it
// comes back to its first stop, and the stations it stopped at become the list (6-byte rows at 5c31:DDBE). Editing a
// row's station, deleting a row or changing its platform runs the router (`34c3:02fc`): a breadth-first search over
// the junctions from the previous stop to the new one, which rewrites the vehicle's junction choices (AP / PB bits)
// and sets the stations it passes on the way to "pass". The action and time buttons write the station's departure
// nibble, PM and TURN bits like schedule_set.

#include <array>
#include <cstdint>

#include "oa4/sim/transport/network.hpp"

namespace oa4::sim::transport {

inline constexpr std::size_t kStopRows = 28;  // 5c31:DDBE, 28 rows of 6 bytes

// Row flags (byte +1, 36bd:301a / 3a59:0748).
inline constexpr std::uint8_t kRowTimed = 0x01;  // departure at a set hour (nibble 0..11 + PM)
inline constexpr std::uint8_t kRowHour = 0x02;   // default stop of one hour (nibble 14)
inline constexpr std::uint8_t kRowTurn = 0x04;   // TURN bit: reverse at this stop
inline constexpr std::uint8_t kRowStart = 0x08;  // AB mark: the list starts here (AT 0x26 / 0x25)

struct StopRow {
    std::uint8_t station = 0xFF;  // AS / SB record, 0xFF = empty row
    std::uint8_t flags = kRowHour;
    std::uint8_t hour = 0;       // arrival hour of the dry run
    std::uint8_t departure = 0;  // departure hour 0..23 (15 for "pass")
    std::uint8_t platform = 0;   // platform 0..4 (trains)
    std::uint8_t dir = 0;        // head direction at the stop
    [[nodiscard]] bool empty() const noexcept { return station == 0xFF; }
    bool operator==(const StopRow&) const = default;
};

struct StopList {
    std::array<StopRow, kStopRows> rows{};
    int count = 0;            // rows written by the trace (6a1a:4B36)
    int result = 0;           // 0 = list built, -1 = the vehicle passes no stop, -2 = refused (error)
    int error = 0;            // DS:0x1E78: 1 too many steps, 2 table full, 3 no stop / junction, 6 empty, 7 not placed
    bool start_lost = false;  // the AB station was not in the trace: the original sets AT 0x26 = 0xFF
    bool operator==(const StopList&) const = default;
};

// 3a59:02ea: the stop list of `slot` (trains 0..29, buses 30..49 and 52..61) at the time of day hour / sub_tick
// (0..311).
[[nodiscard]] StopList stop_list(const Network& net, unsigned slot, int hour, int sub_tick);

// The rows last index the window keeps (36bd:2fc4): the last non-empty row, at least 8.
[[nodiscard]] int stop_list_last(const StopList& list);

// VERLAENGERN (0x3EC) on `list` at `row`: inserts an empty row there when the last index is below 27 and the row is
// not empty (the inserted row keeps bytes 1..5 of the row it displaced, quirk). False when nothing was inserted.
bool stop_list_extend(StopList& list, int row);

// Edits of the schedule window. `extend` lists rows where VERLAENGERN inserted an empty row before the edit (packed
// bytes, applied from the low byte up, 0xFF = none): the original keeps them only in the window until the next
// redraw of the list.
enum class StopEdit : std::uint8_t {
    action = 0,    // DURCH / NACH / UMKEHR / AB / 1 STUNDE: value 0..4 (36bd:301a + 36bd:318a)
    time = 1,      // SETZEN: value = departure hour 0..23
    time_all = 2,  // ALLE SET: value = hour, from `row` (the first visible row) to the end of the list
    remove = 3,    // LOESCHEN
    platform_up = 4,
    platform_down = 5,
    station = 6,  // a station picked on the route map for the row: value = AS / SB record
};

struct StopEditRequest {
    unsigned slot = 0;
    StopEdit edit = StopEdit::action;
    int row = 0;
    int value = 0;
    std::uint32_t extend = 0xFFFFFFFFU;
    int hour = 0;
    int sub_tick = 0;
};

struct StopEditResult {
    bool done = false;           // the edit changed the schedule (false: the button had no effect)
    bool refused = false;        // the router or the list rebuild failed (the original shows message (a, b))
    std::uint8_t message_a = 0;  // 0x17 trains, 0x1A buses
    std::uint8_t message_b = 0;  // 0x7F + DS:0x1E78, or 0x84 when the rebuilt list is empty
    StopList list{};             // the list after the edit (the window's redraw)
};

// Applies one schedule-window edit like the original's window handlers (ui.md 16.4) and rebuilds the list.
StopEditResult stop_edit(Network& net, const StopEditRequest& req);

}  // namespace oa4::sim::transport
