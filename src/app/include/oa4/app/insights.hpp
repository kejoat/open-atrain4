#pragma once
// Vehicle and station lists and the long-term history (issue #264, Modern only). The original keeps no per-vehicle
// profit and only short histories (12 months / 18 years), so the remake keeps its own ledgers next to the game state:
//   - per vehicle slot: when it was bought, revenue and running costs of this and the last fiscal year (from the
//     vehicle's day counters income_today / cost_today), and its average load factor;
//   - one sample per game month of cash, retained profit, population and the player's share price, for the whole game.
// Insights only READS the simulation (const references): it never changes a state, so determinism, replays and the
// original-format files are unaffected. The ledgers and samples live in the sidecar's top-level "history" object
// (saves.md 14b); the original ignores them. The row builders and sorters feed the list windows
// (insight_window.hpp) and are tested without any UI.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/save/json.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::app {

inline constexpr std::string_view kInsightsKey = "history";  // the sidecar's top-level key
// One sample per month; far more than the 999 years the game can run.
inline constexpr std::size_t kMaxHistorySamples = 12 * 1000;

// One monthly sample (taken on the first tick of a game month). Money is in the game's units of 10 DM.
struct HistorySample {
    std::uint16_t year = 0;
    std::uint8_t month = 0;
    std::int64_t cash = 0;
    std::int64_t profit = 0;       // GameState::profit, the retained profit
    std::int32_t population = 0;   // GameState::population_history[0]
    std::int32_t share_price = 0;  // GameState::share_price[0], the player's own company
    friend bool operator==(const HistorySample&, const HistorySample&) = default;
};

// What the ledger knows of one vehicle slot (0..61; 52..61 = buses 21..30 of tweak.more_buses, #377).
struct VehicleLedger {
    bool used = false;
    std::uint8_t model = 0;
    std::uint16_t born_year = 0;  // game date of the purchase (the first tick the slot was seen in use)
    std::uint8_t born_month = 0;
    std::int64_t income_year = 0;  // fiscal year (April to March) so far, units of 10 DM
    std::int64_t cost_year = 0;
    std::int64_t income_last = 0;  // the fiscal year before
    std::int64_t cost_last = 0;
    std::uint64_t load_sum = 0;      // sum of per-mille load factors over the sampled ticks
    std::uint64_t load_samples = 0;  // ticks the vehicle was under way with a passenger capacity
    friend bool operator==(const VehicleLedger&, const VehicleLedger&) = default;
};

enum class HistoryRange : std::uint8_t { year_1, years_5, all };
enum class HistorySeries : std::uint8_t { cash, profit, population, share_price };
inline constexpr std::size_t kHistorySeriesCount = 4;

class Insights {
public:
    // Looks at the state after a tick: takes the monthly sample when a new game month began, shifts the fiscal-year
    // ledgers on 1 April, books the vehicles' day counters and load factors. `net` may be null (no transport model).
    // Does not change `state` or `net` and takes no random numbers.
    void observe(const sim::GameState& state, const sim::transport::Network* net);

    [[nodiscard]] const std::vector<HistorySample>& samples() const noexcept { return samples_; }
    [[nodiscard]] const VehicleLedger& ledger(std::size_t slot) const { return ledgers_.at(slot); }
    [[nodiscard]] bool empty() const noexcept;

    // The sidecar object ("history") and back. from_json keeps what is valid, skips the rest with a message in
    // `problems` (a save is untrusted input); a value that is not an object gives an empty Insights.
    [[nodiscard]] save::Json to_json() const;
    [[nodiscard]] static Insights from_json(const save::Json& json, std::vector<std::string>* problems = nullptr);

    friend bool operator==(const Insights& a, const Insights& b) noexcept {
        return a.samples_ == b.samples_ && a.ledgers_ == b.ledgers_;
    }

private:
    // What the last observe() saw (not saved): the vehicles' day counters and the date.
    struct Seen {
        bool valid = false;
        std::uint16_t income = 0;
        std::uint16_t cost = 0;
    };

    std::vector<HistorySample> samples_;
    std::array<VehicleLedger, sim::transport::kAllSlots> ledgers_{};
    std::array<Seen, sim::transport::kAllSlots> seen_{};
    std::uint32_t last_day_ = 0;   // (year << 9) | (month << 5) | day of the last observe(); 0 = none yet
    std::uint16_t last_year_ = 0;  // date of the last monthly sample or observe, for the fiscal rollover
    std::uint8_t last_month_ = 0;
};

// ---- Vehicle list ------------------------------------------------------------------------------------------------

enum class VehicleColumn : std::uint8_t { number, type, age, profit_year, profit_last, load, status };
inline constexpr std::size_t kVehicleColumnCount = 7;

struct VehicleRow {
    std::size_t slot = 0;  // 0..29 trains, 30..49 and 52..61 buses (50, 51 = Super Project trains)
    bool bus = false;
    std::string name;  // the record's name, game encoding
    std::uint8_t model = 0;
    std::int32_t age_months = 0;
    std::int64_t profit_year = 0;  // units of 10 DM
    std::int64_t profit_last = 0;
    std::int32_t load_permille = -1;  // average load factor; -1 = not known (freight, no samples yet)
    sim::transport::VehicleState state = sim::transport::VehicleState::none;
    bool on_map = false;
    // Where the vehicle's head is (map cell and level), for the jump.
    int x = 0;
    int y = 0;
    int level = 0;
};

// Every vehicle in use, in slot order.
[[nodiscard]] std::vector<VehicleRow> vehicle_rows(const Insights& insights, const sim::GameState& state,
                                                   const sim::transport::Network& net);
// Stable sort by `column` (ties by slot); `descending` reverses the column's order but not the tie break.
void sort_vehicle_rows(std::vector<VehicleRow>& rows, VehicleColumn column, bool descending);
// The state's text for the list ("RUNNING", "STOPPING", ...), in the game's upper case.
[[nodiscard]] std::string_view vehicle_status_text(const VehicleRow& row, bool german) noexcept;

// ---- Station list -------------------------------------------------------------------------------------------------

enum class StationColumn : std::uint8_t { name, type, passengers, freight, revenue, catchment };
inline constexpr std::size_t kStationColumnCount = 6;

struct StationRow {
    std::size_t index = 0;        // AS or SB record
    bool bus = false;             // a bus stop
    std::string name;             // game encoding
    std::int64_t passengers = 0;  // per month, as the station window shows it (stat 6 x 10)
    std::int64_t freight = 0;     // stat 0xA x 2; 0 for bus stops
    std::int64_t revenue = 0;     // stat 8 as a signed 16-bit value
    std::int64_t catchment = 0;   // passenger demand of the block under the station, now (transport.md 5.1)
    int x = 0;
    int y = 0;
    int level = 0;
};

[[nodiscard]] std::vector<StationRow> station_rows(const sim::GameState& state, const sim::transport::Network& net);
void sort_station_rows(std::vector<StationRow>& rows, StationColumn column, bool descending);

// ---- History -----------------------------------------------------------------------------------------------------

// The samples of `range`: the last 12 / 60 months (a sample per month, the newest included) or all of them.
[[nodiscard]] std::span<const HistorySample> history_window(const std::vector<HistorySample>& samples,
                                                            HistoryRange range) noexcept;
[[nodiscard]] std::int64_t history_value(const HistorySample& sample, HistorySeries series) noexcept;

// "1,2 MRD" style short form of a money or count value (value already in the unit shown), for axes and list cells.
[[nodiscard]] std::string short_number(std::int64_t value, bool german);

}  // namespace oa4::app
