#include "oa4/sim/game_state.hpp"

#include <format>

namespace oa4::sim {

unsigned days_in_month(unsigned year, unsigned month) noexcept {
    static constexpr std::array<unsigned, 12> kDays{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 31;  // callers validate; keeps the function total
    }
    if (month == 2 && (year & 3U) == 0) {
        return 29;
    }
    return kDays[month - 1];
}

std::optional<std::string> GameState::validate() const {
    if (year < 1 || year > 999) {
        return std::format("year {} outside 1..999", year);
    }
    if (month < 1 || month > 12) {
        return std::format("month {} outside 1..12", month);
    }
    if (day < 1 || day > days_in_month(year, month)) {
        return std::format("day {} outside 1..{} (year {} month {})", day, days_in_month(year, month), year, month);
    }
    if (hour > 23 || sub_tick >= kTicksPerHour || weekday > 6 || season > 3) {
        return std::format("time out of range: hour {} sub_tick {} weekday {} season {}", hour, sub_tick, weekday,
                           season);
    }
    if (vehicle_slot >= kVehicleSlots) {
        return std::format("vehicle slot {} outside 0..51", vehicle_slot);
    }
    if (ships.current < 0 || ships.current >= static_cast<int>(kShipRecords)) {
        return std::format("ship record index {} outside 0..4", ships.current);  // the original reads past the table
    }
    return std::nullopt;
}

}  // namespace oa4::sim
