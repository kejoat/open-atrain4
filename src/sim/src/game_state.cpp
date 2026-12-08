#include "oa4/sim/game_state.hpp"

#include <algorithm>
#include <format>
#include <utility>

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
    if (ships.records.size() < kShipRecords || planes.records.size() < kPlaneRecords ||
        planes.records.size() % 2 != 0) {
        return std::format("{} ship / {} plane records (at least 5 / 2, planes in pairs)", ships.records.size(),
                           planes.records.size());
    }
    if (ships.current < 0 || std::cmp_greater_equal(ships.current, ships.records.size())) {
        // the original reads past its table
        return std::format("ship record index {} outside 0..{}", ships.current, ships.records.size() - 1);
    }
    return std::nullopt;
}

bool GameState::money_fits_i32() const noexcept {
    const auto fits = [](std::int64_t v) { return v == clamp_i32(v); };
    bool ok = fits(cash) && fits(min_cash) && fits(profit) && std::ranges::all_of(aktiva, fits) &&
              std::ranges::all_of(capital, fits);
    for (const auto& row : cash_hist) {
        ok = ok && std::ranges::all_of(row, fits);
    }
    return ok;
}

}  // namespace oa4::sim
