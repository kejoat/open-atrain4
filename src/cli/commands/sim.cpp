// sim run --days N [--cash X] [--income X] [--loan X --term Y] [--trace]: runs the economy core from a synthetic
// start state (no map, no vehicles) and prints a daily summary.
// sim run --days N --map <folder> --exe <_.EXE> [--trace]: new game on a map or save folder with its own vehicles,
// stations and junctions (AT/AS/SB/AP/PB) and the transport model of M6; prints moves, arrivals, boardings and the
// day's transport bookings per day (for comparison with emulator runs of the original).
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "args.hpp"
#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/bank.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/transport_world.hpp"
#include "oa4/world/exe_tables.hpp"
#include "oa4/world/map_data.hpp"

namespace {

using oa4::sim::Outcome;

// Land worth a fixed total spread over the 128 rows, so the day-20 valuation reproduces the start value.
class SyntheticWorld final : public oa4::sim::World {
public:
    explicit SyntheticWorld(std::int32_t land_total) : land_total_(land_total) {}
    std::int32_t land_row_value(unsigned row) override {
        const std::int32_t base = land_total_ / static_cast<std::int32_t>(oa4::sim::kLandRows);
        return row == 0 ? base + land_total_ % static_cast<std::int32_t>(oa4::sim::kLandRows) : base;
    }

private:
    std::int32_t land_total_;
};

std::optional<std::int64_t> parse_int(const std::optional<std::string>& text) {
    if (!text) {
        return std::nullopt;
    }
    std::int64_t v = 0;
    const auto [end, ec] = std::from_chars(text->data(), text->data() + text->size(), v);
    if (ec != std::errc{} || end != text->data() + text->size()) {
        return std::nullopt;
    }
    return v;
}

std::uint16_t av16(const std::vector<std::uint8_t>& av, std::size_t at) {
    return static_cast<std::uint16_t>(av[at] | (av[at + 1] << 8U));
}
std::int32_t av32(const std::vector<std::uint8_t>& av, std::size_t at) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(av16(av, at)) |
                                     (static_cast<std::uint32_t>(av16(av, at + 2)) << 16U));
}

// New game on a real map with the transport model (saves.md 11: date, cash and the AV values of the map).
int run_map(std::int64_t days, const std::filesystem::path& folder, const std::filesystem::path& exe_path) {
    namespace tr = oa4::sim::transport;
    OA4_LOG_SCOPE("SimRunMap", "days={} map={} exe={}", days, oa4::log::path_str(folder), oa4::log::path_str(exe_path));
    const oa4::world::MapData map = oa4::world::MapData::load(folder);
    const oa4::world::GameTables exe = oa4::world::read_exe_tables(oa4::formats::FileSource(exe_path));
    const oa4::world::MapFiles& f = map.files();
    const auto read_file = [&](const char* name) {
        const oa4::formats::FileSource src(folder / name);
        return src.read_vector(0, static_cast<std::size_t>(src.size()));
    };
    auto network = std::make_unique<tr::Network>();
    tr::Network& net = *network;
    for (const oa4::world::DgroupWindow& w : exe.transport.windows) {
        net.tables.load(w.ds, w.bytes);
    }
    if (!net.tables.fully_loaded()) {
        OA4_LOG_ERROR("cli", "sim run: the EXE reader did not cover all transport table ranges");
        return oa4::cli::kExitError;
    }
    if (!exe.transport.train_name_template.empty()) {
        net.tables.train_name_template = exe.transport.train_name_template;
    }
    if (!net.map.load_raw(f.mb, f.mr, f.mh, f.ma, f.db, f.dr, f.dc) ||
        !net.load_records(f.at.empty() ? read_file("AT.DAT") : f.at, read_file("AS.DAT"), read_file("SB.DAT"),
                          read_file("AP.DAT"), read_file("PB.DAT"))) {
        OA4_LOG_ERROR("cli", "sim run: {} is not a complete map/save folder (see the errors above)",
                      oa4::log::path_str(folder));
        return oa4::cli::kExitError;
    }
    net.city = tr::rebuild_city_blocks(net.map, net.tables);
    const std::uint16_t stored_size = av16(f.av, 0x0E7A);
    oa4::cli::out(std::format("map {}: city size class stored {} / rebuilt {}; economy index {}\n", map.info().name,
                              stored_size, net.city.size_class, static_cast<std::int16_t>(av16(f.av, 0x12A6))));
    net.city.size_class = stored_size;

    tr::TransportWorld world{net};
    oa4::sim::GameState state;
    state.economy_index = static_cast<std::int16_t>(av16(f.av, 0x12A6));
    state.vehicle_slot = static_cast<std::uint8_t>(av16(f.av, 0x0002) % oa4::sim::kVehicleSlots);
    state.land_sum = av32(f.av, 0x13BC);
    tr::sync_economy(net, state);
    oa4::sim::Events start_events;
    oa4::sim::economy::start_new_game(
        state, world, start_events,
        {.stammkapital = av32(f.av, 0x183C), .profit = av32(f.av, 0x1840), .loans = av32(f.av, 0x182C)});
    unsigned active = 0;
    for (const tr::Vehicle& v : net.vehicles) {
        active += v.on_map() && v.model != 0 ? 1U : 0U;
    }
    oa4::cli::out(std::format("vehicles on the map: {}; start cash {}\n", active, state.cash));
    oa4::sim::Simulation sim{state, world};

    oa4::cli::out("date        moves  arrivals  boardings  portals  blocked  income0  income1  cost0  cost1  cash\n");
    tr::Counters last = net.counters;
    std::int64_t day = 0;
    while (day < days && sim.outcome() == Outcome::running) {
        (void)sim.tick();
        const oa4::sim::GameState& s = sim.state();
        if (s.sub_tick != 0 || s.hour != 0) {
            continue;
        }
        ++day;
        const tr::Counters& c = net.counters;
        // After the 0:00 roll, age 1 of the day history is the finished day.
        oa4::cli::out(std::format("{:04}-{:02}-{:02}  {:5}  {:8}  {:9}  {:7}  {:7}  {:7}  {:7}  {:5}  {:5}  {}\n",
                                  s.year, s.month, s.day, c.moves - last.moves, c.arrivals - last.arrivals,
                                  c.boardings - last.boardings, c.portal_arrivals - last.portal_arrivals,
                                  c.blocked_turns - last.blocked_turns, s.income[0][0][1], s.income[1][0][1],
                                  s.expense[0][0][1], s.expense[1][0][1], s.cash));
        last = c;
    }
    const tr::Counters& c = net.counters;
    oa4::cli::out(
        std::format("total over {} day(s): moves {}, arrivals {}, boardings {}, portal arrivals {}, "
                    "reversals {}, blocked turns {}, freight transfers {}, news {}\n",
                    day, c.moves, c.arrivals, c.boardings, c.portal_arrivals, c.reversals, c.blocked_turns,
                    c.freight_transfers, net.news.size()));
    return sim.outcome() == Outcome::invalid_state ? oa4::cli::kExitError : oa4::cli::kExitOk;
}

int run(const oa4::cli::Context& ctx) {
    constexpr std::string_view kUsage =
        "usage: sim run --days N [--cash X] [--income X] [--loan X --term 1..3] [--trace]\n"
        "       sim run --days N --map <folder> --exe <_.EXE> [--trace]";
    std::string error;
    constexpr std::array<std::string_view, 7> kValues{"--days", "--cash", "--income", "--loan",
                                                      "--term", "--map",  "--exe"};
    constexpr std::array<std::string_view, 1> kFlags{"--trace"};
    const auto args = oa4::cli::parse_args(ctx.args, kValues, kFlags, error);
    if (!args || args->positional.size() != 1 || args->positional[0] != "run") {
        OA4_LOG_ERROR("cli", "sim: {} ({})", error.empty() ? "expected the action 'run'" : error, kUsage);
        return oa4::cli::kExitUsage;
    }
    const auto days = parse_int(args->value("--days"));
    if (!days || *days < 1 || *days > 365 * 998) {
        OA4_LOG_ERROR("cli", "sim run: --days N (1..364270) is required ({})", kUsage);
        return oa4::cli::kExitUsage;
    }
    const auto cash =
        args->value("--cash") ? parse_int(args->value("--cash")) : std::optional<std::int64_t>{12'500'000};
    const auto income = args->value("--income") ? parse_int(args->value("--income")) : std::optional<std::int64_t>{0};
    const auto loan = args->value("--loan") ? parse_int(args->value("--loan")) : std::optional<std::int64_t>{0};
    const auto term = args->value("--term") ? parse_int(args->value("--term")) : std::optional<std::int64_t>{1};
    if (!cash || !income || !loan || !term || *term < 1 || *term > 3 || *cash < oa4::sim::kCashMin ||
        *cash > oa4::sim::kCashMax || *loan < 0 || *loan > 999'999'999 || *income < 0 || *income > 1'000'000'000) {
        OA4_LOG_ERROR("cli", "sim run: invalid --cash/--income/--loan/--term value ({})", kUsage);
        return oa4::cli::kExitUsage;
    }
    if (args->has("--trace")) {
        std::string levels_error;
        if (!oa4::log::set_levels("sim=trace", &levels_error)) {
            OA4_LOG_WARN("cli", "sim run: cannot enable tracing: {}", levels_error);
        }
    }
    if (args->value("--map") || args->value("--exe")) {
        if (!args->value("--map") || !args->value("--exe")) {
            OA4_LOG_ERROR("cli", "sim run: --map and --exe go together ({})", kUsage);
            return oa4::cli::kExitUsage;
        }
        return run_map(*days, std::filesystem::path(*args->value("--map")),
                       std::filesystem::path(*args->value("--exe")));
    }
    OA4_LOG_SCOPE("SimRun", "days={} cash={} income={} loan={} term={}", *days, *cash, *income, *loan, *term);

    constexpr std::int32_t kLand = 847'700;  // Berlin start values (economy.md section 5), synthetic here
    SyntheticWorld world{kLand};
    oa4::sim::GameState state;
    state.land_sum = kLand;
    oa4::sim::Events start_events;
    oa4::sim::economy::start_new_game(state, world, start_events, {.stammkapital = 4 * 25'961'991});
    state.cash = static_cast<std::int32_t>(*cash);
    oa4::sim::Simulation sim{state, world};

    bool loan_pending = *loan > 0;
    std::int64_t day = 0;
    oa4::cli::out("date        weekday  cash         loans      aktiva       ytd_profit  income_tax  tax_due\n");
    while (day < *days && sim.outcome() == Outcome::running) {
        (void)sim.tick();
        const oa4::sim::GameState& s = sim.state();
        if (s.sub_tick != 0) {
            continue;
        }
        if (s.hour == 12 && *income > 0) {
            oa4::sim::economy::book_income(sim.state(), oa4::sim::Category::trains, static_cast<std::int32_t>(*income));
        }
        if (loan_pending && s.hour == 9) {
            const auto opening = oa4::sim::bank::open(sim.state(), sim.rules());
            if (opening.refusal == oa4::sim::bank::Refusal::none) {
                const auto out = oa4::sim::bank::take_loan(sim.state(), static_cast<std::int32_t>(*loan),
                                                           static_cast<unsigned>(*term));
                OA4_LOG_INFO("cli", "sim run: loan of {} for {} year(s) at {} %: result {} interest {}", *loan, *term,
                             opening.rate, static_cast<int>(out.result), out.interest);
                loan_pending = false;
            }
        }
        if (s.hour == 0) {
            ++day;
            const std::size_t col = oa4::sim::fiscal_column(s.month);
            oa4::cli::out(std::format("{:04}-{:02}-{:02}  {:7}  {:11}  {:9}  {:11}  {:10}  {:10}  {:8}\n", s.year,
                                      s.month, s.day, s.weekday, s.cash, s.loans, s.aktiva[col], s.ytd_profit,
                                      s.income_tax, s.tax_due));
        }
    }
    const oa4::sim::GameState& end = sim.state();
    const char* result = sim.outcome() == Outcome::won ? "won" : sim.outcome() == Outcome::lost ? "lost" : "running";
    oa4::cli::out(std::format("end: {:04}-{:02}-{:02} {:02}:00 cash {} units ({} DM), game {}\n", end.year, end.month,
                              end.day, end.hour, end.cash, static_cast<std::int64_t>(end.cash) * 10, result));
    return sim.outcome() == Outcome::invalid_state ? oa4::cli::kExitError : oa4::cli::kExitOk;
}

const oa4::cli::Registration kRegistration{
    {.name = "sim",
     .arguments = "run --days N [--cash X] [--income X] [--loan X --term 1..3] | [--map <folder> --exe <_.EXE>] "
                  "[--trace]",
     .summary = "run the simulation (synthetic economy, or a real map with its vehicles) and print a daily summary",
     .run = &run}};

}  // namespace
