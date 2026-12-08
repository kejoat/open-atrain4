#include "oa4/app/insights.hpp"

#include <algorithm>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::app {
namespace {

namespace tr = sim::transport;

constexpr std::int64_t kMoneyLimit = std::int64_t{1} << 52;  // bounds for values read from a save (JSON doubles)

std::int64_t clamp_money(std::int64_t v) noexcept {
    return std::clamp(v, -kMoneyLimit, kMoneyLimit);
}

std::uint32_t date_key(const sim::GameState& s) noexcept {
    return (static_cast<std::uint32_t>(s.year) << 9U) | (static_cast<std::uint32_t>(s.month) << 5U) | s.day;
}

// Maximum load value of a vehicle: boarding stores P / 10 with P <= capacity x cars x 2 (transport.md 4.6).
std::int64_t max_load(const tr::Network& net, const tr::Vehicle& v) {
    return std::max<std::int64_t>(1, static_cast<std::int64_t>(net.tables.capacity(v.model)) * v.n() * 2 / 10);
}

bool counts_load(const tr::Network& net, const tr::Vehicle& v) {
    if (v.model >= tr::kModelCount || (v.flags & tr::kFlagFreight) != 0 || !v.on_map()) {
        return false;
    }
    const auto state = static_cast<tr::VehicleState>(v.state);
    const bool under_way = state == tr::VehicleState::running || state == tr::VehicleState::stop_short ||
                           state == tr::VehicleState::stop_long || state == tr::VehicleState::blocked;
    return under_way && net.tables.capacity(v.model) != 0;
}

std::string record_name(const tr::StopTable& table, std::size_t i) {
    constexpr std::size_t kNameOffset = 0x10;
    constexpr std::size_t kNameMax = 17;
    std::string name;
    for (std::size_t k = 0; k < kNameMax && kNameOffset + k < table.stride(); ++k) {
        const std::uint8_t c = table.byte(i, kNameOffset + k);
        if (c < 0x20) {
            break;
        }
        name.push_back(static_cast<char>(c));
    }
    return name;
}

std::string vehicle_name(const tr::Vehicle& v) {
    std::string name;
    for (const std::uint8_t c : v.name) {
        if (c < 0x20) {
            break;
        }
        name.push_back(static_cast<char>(c));
    }
    return name;
}

template <typename Row, typename Less>
void stable_sort_rows(std::vector<Row>& rows, bool descending, Less less) {
    std::ranges::stable_sort(rows, [&](const Row& a, const Row& b) {
        if (less(a, b)) {
            return !descending;
        }
        if (less(b, a)) {
            return descending;
        }
        return false;
    });
}

}  // namespace

bool Insights::empty() const noexcept {
    return samples_.empty() && std::ranges::none_of(ledgers_, [](const VehicleLedger& l) { return l.used; });
}

void Insights::observe(const sim::GameState& s, const tr::Network* net) {
    const std::uint32_t today = date_key(s);
    const bool new_day = today != last_day_;
    if (s.year == 0 || s.month < 1 || s.month > 12) {
        return;  // an invalid clock (only a broken state); nothing to record
    }
    // 1 April: the running fiscal year becomes "last year" (the original's year columns move the same day).
    if (last_month_ != 0 && (s.year != last_year_ || s.month != last_month_) && s.month == 4) {
        for (VehicleLedger& l : ledgers_) {
            l.income_last = l.income_year;
            l.cost_last = l.cost_year;
            l.income_year = 0;
            l.cost_year = 0;
        }
        OA4_LOG_DEBUG("app", "insights: fiscal year rolled over at {}/{}", s.year, s.month);
    }
    if ((samples_.empty() || samples_.back().year != s.year || samples_.back().month != s.month) &&
        samples_.size() < kMaxHistorySamples) {
        samples_.push_back({.year = s.year,
                            .month = static_cast<std::uint8_t>(s.month),
                            .cash = s.cash,
                            .profit = s.profit,
                            .population = s.population_history[0],
                            .share_price = s.share_price[0]});
        OA4_LOG_DEBUG("app", "insights: sample {} at {}/{}: cash {} profit {} population {} price {}", samples_.size(),
                      s.year, s.month, s.cash, s.profit, s.population_history[0], s.share_price[0]);
    }
    last_year_ = s.year;
    last_month_ = static_cast<std::uint8_t>(s.month);
    last_day_ = today;
    if (net == nullptr) {
        return;
    }
    for (std::size_t slot = 0; slot < tr::kSlots; ++slot) {
        const tr::Vehicle& v = net->vehicles[slot];
        VehicleLedger& l = ledgers_[slot];
        Seen& seen = seen_[slot];
        if (v.model == 0) {
            l = {};
            seen = {};
            continue;
        }
        if (!l.used || l.model != v.model) {  // bought (or a new model in a sold slot)
            l = {.used = true, .model = v.model, .born_year = s.year, .born_month = static_cast<std::uint8_t>(s.month)};
            seen = {};
        }
        // The day counters are reset at midnight, so a new day starts from zero; the first look only takes the
        // baseline.
        const std::uint16_t base_income = !seen.valid ? v.income_today : new_day ? 0 : seen.income;
        const std::uint16_t base_cost = !seen.valid ? v.cost_today : new_day ? 0 : seen.cost;
        l.income_year += static_cast<std::uint16_t>(v.income_today - base_income);
        l.cost_year += static_cast<std::uint16_t>(v.cost_today - base_cost);
        seen = {.valid = true, .income = v.income_today, .cost = v.cost_today};
        if (counts_load(*net, v)) {
            const std::int64_t permille = std::min<std::int64_t>(1000, v.load * 1000 / max_load(*net, v));
            l.load_sum += static_cast<std::uint64_t>(permille);
            ++l.load_samples;
        }
    }
}

save::Json Insights::to_json() const {
    save::Json out = save::Json::object();
    out.set("version", save::Json::number(1));
    save::Json samples = save::Json::array();
    for (const HistorySample& h : samples_) {
        save::Json row = save::Json::array();
        row.push_back(save::Json::number(h.year));
        row.push_back(save::Json::number(h.month));
        row.push_back(save::Json::number(h.cash));
        row.push_back(save::Json::number(h.profit));
        row.push_back(save::Json::number(h.population));
        row.push_back(save::Json::number(h.share_price));
        samples.push_back(std::move(row));
    }
    out.set("samples", std::move(samples));
    save::Json vehicles = save::Json::array();
    for (std::size_t slot = 0; slot < ledgers_.size(); ++slot) {
        const VehicleLedger& l = ledgers_[slot];
        if (!l.used) {
            continue;
        }
        save::Json row = save::Json::array();
        row.push_back(save::Json::number(static_cast<std::int64_t>(slot)));
        row.push_back(save::Json::number(l.model));
        row.push_back(save::Json::number(l.born_year));
        row.push_back(save::Json::number(l.born_month));
        row.push_back(save::Json::number(l.income_year));
        row.push_back(save::Json::number(l.cost_year));
        row.push_back(save::Json::number(l.income_last));
        row.push_back(save::Json::number(l.cost_last));
        row.push_back(save::Json::number(static_cast<std::int64_t>(l.load_sum)));
        row.push_back(save::Json::number(static_cast<std::int64_t>(l.load_samples)));
        vehicles.push_back(std::move(row));
    }
    out.set("vehicles", std::move(vehicles));
    return out;
}

Insights Insights::from_json(const save::Json& json, std::vector<std::string>* problems) {
    Insights out;
    const auto problem = [&](std::string text) {
        OA4_LOG_WARN("app", "sidecar '{}': {}", kInsightsKey, text);
        if (problems != nullptr) {
            problems->push_back(std::move(text));
        }
    };
    if (!json.is_object()) {
        problem("not an object; ignored");
        return out;
    }
    const auto row_numbers = [](const save::Json& row, std::size_t n, std::int64_t* values) {
        if (!row.is_array() || row.items().size() != n) {
            return false;
        }
        for (std::size_t i = 0; i < n; ++i) {
            if (row.items()[i].kind() != save::Json::Kind::number) {
                return false;
            }
            values[i] = row.items()[i].as_int(INT64_MIN);
            if (values[i] == INT64_MIN) {
                return false;
            }
        }
        return true;
    };
    if (const save::Json* samples = json.find("samples"); samples != nullptr && samples->is_array()) {
        std::size_t dropped = 0;
        for (const save::Json& row : samples->items()) {
            std::array<std::int64_t, 6> v{};
            const bool ok = row_numbers(row, v.size(), v.data()) && v[0] >= 1 && v[0] <= 999 && v[1] >= 1 &&
                            v[1] <= 12 && out.samples_.size() < kMaxHistorySamples;
            if (!ok) {
                ++dropped;
                continue;
            }
            out.samples_.push_back(
                {.year = static_cast<std::uint16_t>(v[0]),
                 .month = static_cast<std::uint8_t>(v[1]),
                 .cash = clamp_money(v[2]),
                 .profit = clamp_money(v[3]),
                 .population = static_cast<std::int32_t>(std::clamp<std::int64_t>(v[4], 0, 1 << 30)),
                 .share_price = static_cast<std::int32_t>(std::clamp<std::int64_t>(v[5], 0, 1 << 30))});
        }
        if (dropped != 0) {
            problem(std::format("{} sample(s) dropped (malformed or too many)", dropped));
        }
    }
    if (const save::Json* vehicles = json.find("vehicles"); vehicles != nullptr && vehicles->is_array()) {
        std::size_t dropped = 0;
        for (const save::Json& row : vehicles->items()) {
            std::array<std::int64_t, 10> v{};
            const bool ok = row_numbers(row, v.size(), v.data()) && v[0] >= 0 &&
                            v[0] < static_cast<std::int64_t>(tr::kSlots) && v[1] >= 1 &&
                            v[1] < static_cast<std::int64_t>(tr::kModelCount) && v[2] >= 0 && v[2] <= 999 &&
                            v[3] >= 0 && v[3] <= 12 && v[8] >= 0 && v[9] >= 0;
            if (!ok) {
                ++dropped;
                continue;
            }
            out.ledgers_[static_cast<std::size_t>(v[0])] = {.used = true,
                                                            .model = static_cast<std::uint8_t>(v[1]),
                                                            .born_year = static_cast<std::uint16_t>(v[2]),
                                                            .born_month = static_cast<std::uint8_t>(v[3]),
                                                            .income_year = clamp_money(v[4]),
                                                            .cost_year = clamp_money(v[5]),
                                                            .income_last = clamp_money(v[6]),
                                                            .cost_last = clamp_money(v[7]),
                                                            .load_sum = static_cast<std::uint64_t>(v[8]),
                                                            .load_samples = static_cast<std::uint64_t>(v[9])};
        }
        if (dropped != 0) {
            problem(std::format("{} vehicle record(s) dropped (malformed)", dropped));
        }
    }
    if (!out.samples_.empty()) {
        out.last_year_ = out.samples_.back().year;
        out.last_month_ = out.samples_.back().month;
    }
    return out;
}

// ---- Vehicle list --------------------------------------------------------------------------------------------------

std::vector<VehicleRow> vehicle_rows(const Insights& insights, const sim::GameState& state, const tr::Network& net) {
    std::vector<VehicleRow> rows;
    const std::int32_t now = state.year * 12 + static_cast<std::int32_t>(state.month);
    for (std::size_t slot = 0; slot < tr::kSlots; ++slot) {
        const tr::Vehicle& v = net.vehicles[slot];
        if (v.model == 0) {
            continue;
        }
        const VehicleLedger& l = insights.ledger(slot);
        VehicleRow row;
        row.slot = slot;
        row.bus = slot >= tr::kFirstBusSlot && slot < tr::kFirstProjectSlot;
        row.name = vehicle_name(v);
        row.model = v.model;
        if (l.used && l.model == v.model) {
            row.age_months = std::max(0, now - (l.born_year * 12 + l.born_month));
            row.profit_year = l.income_year - l.cost_year;
            row.profit_last = l.income_last - l.cost_last;
            if (l.load_samples != 0) {
                row.load_permille = static_cast<std::int32_t>(l.load_sum / l.load_samples);
            }
        }
        row.state = static_cast<tr::VehicleState>(v.state);
        row.on_map = v.on_map();
        row.x = row.on_map ? v.cars[0].x : v.last_x;
        row.y = row.on_map ? v.cars[0].y : v.last_y;
        row.level = row.on_map ? (v.cars[0].level & 0x0F) : 0;
        rows.push_back(std::move(row));
    }
    return rows;
}

void sort_vehicle_rows(std::vector<VehicleRow>& rows, VehicleColumn column, bool descending) {
    // The slot is the tie break and always ascending: sort the column, then restore slot order among equals.
    std::ranges::sort(rows, {}, &VehicleRow::slot);
    switch (column) {
        case VehicleColumn::number:
            stable_sort_rows(rows, descending,
                             [](const VehicleRow& a, const VehicleRow& b) { return a.slot < b.slot; });
            break;
        case VehicleColumn::type:
            stable_sort_rows(rows, descending, [](const VehicleRow& a, const VehicleRow& b) { return a.bus < b.bus; });
            break;
        case VehicleColumn::age:
            stable_sort_rows(rows, descending,
                             [](const VehicleRow& a, const VehicleRow& b) { return a.age_months < b.age_months; });
            break;
        case VehicleColumn::profit_year:
            stable_sort_rows(rows, descending,
                             [](const VehicleRow& a, const VehicleRow& b) { return a.profit_year < b.profit_year; });
            break;
        case VehicleColumn::profit_last:
            stable_sort_rows(rows, descending,
                             [](const VehicleRow& a, const VehicleRow& b) { return a.profit_last < b.profit_last; });
            break;
        case VehicleColumn::load:
            stable_sort_rows(rows, descending, [](const VehicleRow& a, const VehicleRow& b) {
                return a.load_permille < b.load_permille;
            });
            break;
        case VehicleColumn::status:
            stable_sort_rows(rows, descending, [](const VehicleRow& a, const VehicleRow& b) {
                return static_cast<int>(a.state) < static_cast<int>(b.state);
            });
            break;
    }
}

std::string_view vehicle_status_text(const VehicleRow& row, bool german) noexcept {
    switch (row.state) {
        case tr::VehicleState::running:
            return german ? "FAEHRT" : "RUNNING";
        case tr::VehicleState::stop_short:
        case tr::VehicleState::stop_long:
            return german ? "HALT" : "STOPPED";
        case tr::VehicleState::blocked:
            return german ? "BLOCKIERT" : "BLOCKED";
        case tr::VehicleState::bought:
            return row.on_map ? (german ? "BEREIT" : "READY") : (german ? "IM DEPOT" : "IN DEPOT");
        case tr::VehicleState::none:
            break;
    }
    return "-";
}

// ---- Station list --------------------------------------------------------------------------------------------------

std::vector<StationRow> station_rows(const sim::GameState& state, const tr::Network& net) {
    std::vector<StationRow> rows;
    const auto add = [&](const tr::StopTable& table, bool bus) {
        for (std::size_t i = 0; i < table.count() && table.active(i); ++i) {
            StationRow row;
            row.index = i;
            row.bus = bus;
            row.name = record_name(table, i);
            row.passengers = static_cast<std::int64_t>(table.stat(i, tr::kStatPassengers)) * 10;
            row.freight = bus ? 0 : static_cast<std::int64_t>(table.stat(i, tr::kStatFreight)) * 2;
            row.revenue = static_cast<std::int16_t>(table.stat(i, tr::kStatRevenue));
            row.x = table.x(i);
            row.y = table.y(i);
            row.level = table.level(i) & 0x0F;
            row.catchment = tr::demand(net, state, row.x, row.y);
            rows.push_back(std::move(row));
        }
    };
    add(net.stations, false);
    add(net.bus_stops, true);
    return rows;
}

void sort_station_rows(std::vector<StationRow>& rows, StationColumn column, bool descending) {
    std::ranges::sort(rows, [](const StationRow& a, const StationRow& b) {
        return a.bus != b.bus ? a.bus < b.bus : a.index < b.index;
    });
    switch (column) {
        case StationColumn::name:
            stable_sort_rows(rows, descending,
                             [](const StationRow& a, const StationRow& b) { return a.name < b.name; });
            break;
        case StationColumn::type:
            stable_sort_rows(rows, descending, [](const StationRow& a, const StationRow& b) { return a.bus < b.bus; });
            break;
        case StationColumn::passengers:
            stable_sort_rows(rows, descending,
                             [](const StationRow& a, const StationRow& b) { return a.passengers < b.passengers; });
            break;
        case StationColumn::freight:
            stable_sort_rows(rows, descending,
                             [](const StationRow& a, const StationRow& b) { return a.freight < b.freight; });
            break;
        case StationColumn::revenue:
            stable_sort_rows(rows, descending,
                             [](const StationRow& a, const StationRow& b) { return a.revenue < b.revenue; });
            break;
        case StationColumn::catchment:
            stable_sort_rows(rows, descending,
                             [](const StationRow& a, const StationRow& b) { return a.catchment < b.catchment; });
            break;
    }
}

// ---- History -------------------------------------------------------------------------------------------------------

std::span<const HistorySample> history_window(const std::vector<HistorySample>& samples, HistoryRange range) noexcept {
    std::size_t n = samples.size();
    if (range == HistoryRange::year_1) {
        n = std::min<std::size_t>(n, 12);
    } else if (range == HistoryRange::years_5) {
        n = std::min<std::size_t>(n, 60);
    }
    return std::span<const HistorySample>(samples).last(n);
}

std::int64_t history_value(const HistorySample& sample, HistorySeries series) noexcept {
    switch (series) {
        case HistorySeries::cash:
            return sample.cash;
        case HistorySeries::profit:
            return sample.profit;
        case HistorySeries::population:
            return sample.population;
        case HistorySeries::share_price:
            return sample.share_price;
    }
    return 0;
}

std::string short_number(std::int64_t value, bool german) {
    const bool negative = value < 0;
    const std::uint64_t mag = negative ? 0U - static_cast<std::uint64_t>(value) : static_cast<std::uint64_t>(value);
    struct Step {
        std::uint64_t scale;
        std::string_view de;
        std::string_view en;
    };
    constexpr std::array<Step, 4> steps{{{1'000'000'000'000ULL, "BIO", "TN"},
                                         {1'000'000'000ULL, "MRD", "BN"},
                                         {1'000'000ULL, "MIO", "M"},
                                         {10'000ULL, "T", "K"}}};
    std::string out = negative ? "-" : "";
    for (const Step& s : steps) {
        if (mag >= s.scale) {
            const std::uint64_t whole = mag / (s.scale == 10'000ULL ? 1'000ULL : s.scale);
            const std::uint64_t frac = s.scale == 10'000ULL ? 0 : mag % s.scale / (s.scale / 10);
            out += s.scale == 10'000ULL ? std::format("{}", whole)
                                        : std::format("{}{}{}", whole, german ? "," : ".", frac);
            out += german ? s.de : s.en;
            return out;
        }
    }
    return out + std::format("{}", mag);
}

}  // namespace oa4::app
