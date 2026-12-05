// sim run --days N [--cash X] [--income X] [--loan X --term Y] [--trace]: runs the economy core from a synthetic
// start state (no map, no vehicles) and prints a daily summary. --loan issues a loan_take command at the first
// opening of the bank.
// Both forms take --commands <file> (a JSON player command list, oa4/save/command_json.hpp, applied at step 6 of each
// command's tick; one line per executed command) and --journal <file> (writes the executed commands, a replay).
// Both forms take --option <id>[=value] (repeatable; rule options of sim/rules.hpp, e.g. fix.city.growth_period or
// tweak.monthly_payment.amount=100000); --no-tax is short for --option tweak.no_tax.
// sim run (--days N | --years N) --map <folder> --exe <_.EXE> [--data <game folder>] [--no-tax] [--trace]: new game
// on a map or save folder with its own vehicles, stations and junctions (AT/AS/SB/AP/PB), the transport model of M6 and
// the city / market / news model of M7; --days prints the day's transport figures, --years one line per game year
// (stock prices, trend, growth). The game folder (default: the map folder's parent) supplies PLT1..3.COL, DIP.DAT and
// BASE.DAT.
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "args.hpp"
#include "command.hpp"
#include "mod_rules.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/save/catalogue_ext.hpp"
#include "oa4/save/command_json.hpp"
#include "oa4/save/new_game.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/bank.hpp"
#include "oa4/sim/city/city_world.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/clock.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/rule_set.hpp"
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

// Reads a file of the game folder (palettes, BASE.DAT, DIP.DAT); empty if it is missing.
std::vector<std::uint8_t> read_optional(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        return {};
    }
    const oa4::formats::FileSource src(path);
    return src.read_vector(0, static_cast<std::size_t>(src.size()));
}

// Inputs of the stock base prices (city-and-market.md 4.2) from the player's game folder: the first 68 bytes of
// every bank of PLT1..3.COL, the day/night option of DIP.DAT and BASE.DAT for the fixed-bases rule option.
void load_base_prices(oa4::sim::city::BasePriceSource& bases, const std::filesystem::path& game) {
    for (std::size_t file = 0; file < 3; ++file) {
        const auto bytes = read_optional(game / std::format("PLT{}.COL", file + 1));
        if (bytes.size() != 6144) {
            OA4_LOG_WARN("cli", "sim run: {} missing or not 6144 bytes; its palette words stay 0",
                         oa4::log::path_str(game / std::format("PLT{}.COL", file + 1)));
            continue;
        }
        for (std::size_t bank = 0; bank < 8; ++bank) {
            std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(bank * 768), 68, bases.palette[file][bank].begin());
        }
    }
    const auto dip = read_optional(game / "DIP.DAT");
    bases.day_night = dip.size() >= 0x10 ? (dip[0x0E] | (dip[0x0F] << 8U)) != 0 : true;  // no file: default 1
    const auto base = read_optional(game / "BASE.DAT");
    for (std::size_t i = 0; i < oa4::sim::kCompanyCount && 2 * i + 1 < base.size(); ++i) {
        bases.base_dat[i] = static_cast<std::uint16_t>(base[2 * i] | (base[2 * i + 1] << 8U));
    }
}

// The city/market state of the map's AV.DAT (saves.md 4.2) as a new game reads it (economy.md 12 step 1): the
// events reset first, then the AV values, which overwrite its phase and A-IV price; the clock as the loader leaves it
// (the next full hour, saves.md 4.4) with the stored weekday.
void load_city_av(oa4::sim::city::City& city, oa4::sim::GameState& s, const std::vector<std::uint8_t>& av,
                  unsigned scenario) {
    oa4::sim::city::news_reset(city, s);
    oa4::sim::city::CityState& c = city.state;
    c.scenario = static_cast<std::uint16_t>(scenario);
    c.scan_index = av16(av, 0x0060);
    c.stage_index = av16(av, 0x00B0);
    c.factory_phase = av16(av, 0x0126);
    for (std::size_t i = 0; i < oa4::sim::city::kSubsidiaries; ++i) {
        c.subs.counter[i] = av16(av, 0x0194 + 2 * i);
        c.subs.last[i] = av16(av, 0x0594 + 2 * i);
        c.subs.y[i] = av[0x0994 + 2 * i];
        c.subs.x[i] = av[0x0995 + 2 * i];
    }
    for (std::size_t k = 0; k < oa4::sim::city::kCategories; ++k) {
        c.subs.count[k] = av16(av, 0x0E14 + 2 * k);
    }
    c.market.trend = av16(av, 0x0EA4);
    c.market.ref_index = static_cast<std::int16_t>(av16(av, 0x0EA6));
    for (std::size_t i = 0; i < oa4::sim::kCompanyCount; ++i) {
        const std::size_t rec = 0x0EA8 + 0x1A * i;
        s.share_price[i] = av16(av, rec);
        s.share_price2[i] = av16(av, rec + 2);
        for (std::size_t k = 0; k < 11; ++k) {
            s.share_history[i][k] = av16(av, rec + 4 + 2 * k);
        }
        s.shares_held[i] = av16(av, 0x1250 + 2 * i);
    }
    s.milestone2_level = av16(av, 0x0038);
    s.economy_phase = static_cast<std::uint8_t>(av16(av, 0x0012));
    c.market.outside_holder = av16(av, 0x0016);
    c.stats.airport = av16(av, 0x0E82);  // DS:0x16A0, AV 0x0E7E + 4
    c.stats.ports = av16(av, 0x0E84);    // DS:0x16A2
    s.year = av16(av, 0x0006);
    s.month = av16(av, 0x0008);
    s.day = av16(av, 0x000A);
    s.hour = static_cast<std::uint16_t>(av16(av, 0x000C) + 1U);
    s.sub_tick = 0;
    s.weekday = static_cast<std::uint16_t>(av16(av, 0x0010) % 7U);
    if (s.hour >= 24) {
        // The loader's clock step rolls the day; only the weekday survives the new game's date reset.
        s.hour = 0;
        s.weekday = static_cast<std::uint16_t>((s.weekday + 1U) % 7U);
    }
    s.day_type = oa4::sim::clock::calendar_day_type(s);
}

// Rule patches of the mods (--mods-dir) over the vanilla RuleSet; reports the effective rules hash. `rules.params`
// receives the spec keys; the EXE keys are written into the tables by the caller (set.apply_to).
void report_rules(const oa4::cli::ParsedArgs& args, oa4::sim::RuleSet& set, oa4::sim::RuleOptions& rules) {
    const oa4::sim::RuleSet vanilla = set;
    const oa4::mods::RulePatchReport patches = oa4::cli::patch_rules_from_mods(args, set);
    rules.params = set.params();
    const auto changed = set.changed_keys(vanilla);
    if (args.value("--mods-dir")) {
        OA4_LOG_INFO("cli", "sim run: {}, {} key(s) differ from vanilla", oa4::cli::rule_patch_summary(patches),
                     changed.size());
    }
    oa4::cli::out(std::format("rules hash {} ({} key(s) patched by mods)\n", set.hash(rules), changed.size()));
}

// Player commands of --commands and the journal of --journal.
struct CommandFiles {
    std::vector<oa4::sim::cmd::Issued> commands;
    std::filesystem::path journal;
};

// Reads a command list; false (error logged with the file name) when it cannot be read or parsed.
bool read_commands(const std::filesystem::path& path, std::vector<oa4::sim::cmd::Issued>& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        OA4_LOG_ERROR("cli", "sim run: cannot open the command list {}", oa4::log::path_str(path));
        return false;
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    try {
        out = oa4::save::parse_commands(text);
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("cli", "sim run: command list {}: {}", oa4::log::path_str(path), e.what());
        return false;
    }
    OA4_LOG_INFO("cli", "sim run: {} commands from {}", out.size(), oa4::log::path_str(path));
    return true;
}

bool schedule_commands(oa4::sim::Simulation& sim, const CommandFiles& files) {
    for (const oa4::sim::cmd::Issued& c : files.commands) {
        if (!sim.schedule(c)) {
            return false;
        }
    }
    return true;
}

// One line per executed command: tick, date, command, result.
void print_results(oa4::sim::Simulation& sim) {
    for (const oa4::sim::Simulation::Executed& e : sim.take_results()) {
        const oa4::sim::GameState& s = sim.state();
        const oa4::sim::cmd::Result& r = e.result;
        oa4::cli::out(std::format(
            "cmd tick {} {:04}-{:02}-{:02} {:02}:{:03}  {}{} -> {} message ({:#x}, {:#x}) code {} "
            "amount {} index {}{}; cash {}\n",
            e.issued.tick, s.year, s.month, s.day, s.hour, s.sub_tick, oa4::sim::cmd::to_string(e.issued.command),
            e.issued.free ? " (free)" : "", oa4::sim::cmd::reason_name(r.reason), r.message_a, r.message_b, r.code,
            r.amount, r.index, r.news ? " news" : "", s.cash));
    }
}

bool write_journal(const oa4::sim::Simulation& sim, const CommandFiles& files) {
    if (files.journal.empty()) {
        return true;
    }
    std::ofstream out(files.journal, std::ios::binary | std::ios::trunc);
    out << oa4::save::commands_to_json(sim.journal()).dump();
    if (!out) {
        OA4_LOG_ERROR("cli", "sim run: cannot write the journal {}", oa4::log::path_str(files.journal));
        return false;
    }
    OA4_LOG_INFO("cli", "sim run: journal of {} commands written to {}", sim.journal().size(),
                 oa4::log::path_str(files.journal));
    return true;
}

struct YearLine {
    std::uint64_t growth = 0;
    std::uint64_t news = 0;
};

void print_year(const oa4::sim::GameState& s, const oa4::sim::city::City& city, const oa4::sim::transport::Network& net,
                YearLine& last) {
    const oa4::sim::city::Counters& c = city.state.counters;
    std::uint32_t sum = 0;
    for (const std::uint16_t p : s.share_price) {
        sum += p;
    }
    const std::uint64_t growth = c.growth_steps + c.towers_started + c.business + c.passages;
    oa4::cli::out(std::format(
        "{:04}-{:02}-{:02}  {:6}  {:6}  {:5}  {:5}  {:5}  {:5}  {:4}  {:4}  {:6}  {:6}  {:6}  {:5}  {:4}  {:11}\n",
        s.year, s.month, s.day, s.share_price[0], sum / oa4::sim::kCompanyCount, city.state.market.trend,
        s.economy_index, s.economy_phase, city.state.market.outside_holder, net.city.size_class,
        city.state.stats.population, growth - last.growth, c.storeys, c.declines, s.track_length, c.news - last.news,
        s.cash));
    last.growth = growth;
    last.news = c.news;
}

// New game on a real map with the transport model (M6) and the city/market model (M7): saves.md 11 (date, cash and
// the AV values of the map). `days` > 0 prints a daily transport line; `years` > 0 a line per game year.
int run_map(std::int64_t days, std::int64_t years, const std::filesystem::path& folder,
            const std::filesystem::path& exe_path, const std::filesystem::path& game,
            const oa4::sim::RuleOptions& rules_in, const CommandFiles& files, const oa4::cli::ParsedArgs& args) {
    oa4::sim::RuleOptions rules = rules_in;
    namespace tr = oa4::sim::transport;
    namespace city = oa4::sim::city;
    OA4_LOG_SCOPE("SimRunMap", "days={} years={} map={} exe={}", days, years, oa4::log::path_str(folder),
                  oa4::log::path_str(exe_path));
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
    auto city_ptr = std::make_unique<city::City>(net);
    city::City& cty = *city_ptr;
    for (const oa4::world::DgroupWindow& w : exe.city_windows) {
        cty.tables.load(w.ds, w.bytes);
    }
    if (!net.tables.fully_loaded() || !cty.tables.fully_loaded()) {
        OA4_LOG_ERROR("cli", "sim run: the EXE reader did not cover all transport/city table ranges");
        return oa4::cli::kExitError;
    }
    {
        auto set = oa4::sim::RuleSet::vanilla(&net.tables, &cty.tables);
        report_rules(args, set, rules);
        set.apply_to(net.tables, cty.tables);
    }
    cty.init_from_tables();
    net.rules = rules;
    load_base_prices(cty.bases, game);
    if (!exe.transport.train_name_template.empty()) {
        net.tables.train_name_template = exe.transport.train_name_template;
    }
    if (!exe.transport.station_name_template.empty()) {
        net.tables.station_name_template = exe.transport.station_name_template;
    }
    if (!exe.transport.stop_name_template.empty()) {
        net.tables.stop_name_template = exe.transport.stop_name_template;
    }
    if (const auto ext = oa4::save::catalogue_extension(folder)) {
        // M9.16: sim run reads the original's files only; the rows beyond 512 are in OPENA4.JSON.
        OA4_LOG_ERROR("cli", "sim run: {}", oa4::save::unlimited_refusal(oa4::log::path_str(folder), *ext));
        return oa4::cli::kExitError;
    }
    if (!net.map.load_raw(f.mb, f.mr, f.mh, f.ma, f.db, f.dr, f.dc) ||
        !net.load_records(f.at.empty() ? read_file("AT.DAT") : f.at, read_file("AS.DAT"), read_file("SB.DAT"),
                          read_file("AP.DAT"), read_file("PB.DAT"))) {
        OA4_LOG_ERROR("cli", "sim run: {} is not a complete map/save folder (see the errors above)",
                      oa4::log::path_str(folder));
        return oa4::cli::kExitError;
    }
    unsigned scenario = oa4::save::scenario_from_folder_name(oa4::log::path_str(folder));
    if (scenario < 1 || scenario > 10) {
        OA4_LOG_WARN("cli", "sim run: no scenario number in the folder name {}; using 1", oa4::log::path_str(folder));
        scenario = 1;
    }

    tr::TransportWorld transport{net};
    city::CityWorld world{cty, transport};
    oa4::sim::GameState state;
    state.economy_index = static_cast<std::int16_t>(av16(f.av, 0x12A6));
    state.vehicle_slot = static_cast<std::uint8_t>(av16(f.av, 0x0002) % oa4::sim::kVehicleSlots);
    state.land_sum = av32(f.av, 0x13BC);
    load_city_av(cty, state, f.av, scenario);
    city::rebuild_on_load(cty, state);
    oa4::cli::out(
        std::format("map {} (scenario {}): city size {} population {} track length {}; economy index {}; "
                    "base prices B[1] {:#06x} B[2] {:#06x}\n",
                    map.info().name, scenario, net.city.size_class, cty.state.stats.population, state.track_length,
                    state.economy_index, cty.bases.pointer_segment, city::effective_bases(cty, state)[2]));
    tr::sync_economy(net, state);
    oa4::sim::Rng setup_rng;
    cty.rng = &setup_rng;
    world.bind_state(state);
    oa4::sim::Events start_events;
    oa4::sim::economy::start_new_game(state, world, start_events,
                                      {.stammkapital = av32(f.av, 0x183C),
                                       .profit = av32(f.av, 0x1840),
                                       .loans = av32(f.av, 0x182C),
                                       .scenario = scenario},
                                      rules);
    unsigned active = 0;
    for (const tr::Vehicle& v : net.vehicles) {
        active += v.on_map() && v.model != 0 ? 1U : 0U;
    }
    oa4::cli::out(std::format("vehicles on the map: {}; subsidiaries {} (value {}); start cash {}\n", active,
                              cty.state.subs.total(), state.subsidiaries, state.cash));
    oa4::sim::Simulation sim{state, world, setup_rng, rules};
    cty.rng = &sim.rng();
    sim.attach(&net, &cty);
    if (!schedule_commands(sim, files)) {
        return oa4::cli::kExitError;
    }

    if (years > 0) {
        oa4::cli::out(
            "date        A-IV    avg     trend  index phase holder size  pop   growth  storeys declines track  news "
            "cash\n");
        YearLine last;
        print_year(sim.state(), cty, net, last);
        std::int64_t done = 0;
        while (done < years && sim.outcome() == Outcome::running) {
            (void)sim.tick();
            print_results(sim);
            const oa4::sim::GameState& s = sim.state();
            if (s.sub_tick == 0 && s.hour == 0 && s.day == 1 && s.month == 4) {
                ++done;
                print_year(s, cty, net, last);
            }
            (void)cty.take_events();
        }
    } else {
        oa4::cli::out(
            "date        moves  arrivals  boardings  portals  blocked  income0  income1  cost0  cost1  cash\n");
        tr::Counters last = net.counters;
        std::int64_t day = 0;
        while (day < days && sim.outcome() == Outcome::running) {
            (void)sim.tick();
            print_results(sim);
            (void)cty.take_events();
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
    }
    const tr::Counters& c = net.counters;
    const city::Counters& g = cty.state.counters;
    oa4::cli::out(std::format(
        "totals: moves {}, arrivals {}, boardings {}, blocked turns {}; growth sites {}, steps {}, towers {}/{} "
        "(started/removed), storeys {}, business {}, passages {}, declines {}, material failures {}, factory units "
        "{}, news {}; outcome {}\n",
        c.moves, c.arrivals, c.boardings, c.blocked_turns, g.sites, g.growth_steps, g.towers_started, g.towers_removed,
        g.storeys, g.business, g.passages, g.declines, g.material_failures, g.factory_units, g.news,
        static_cast<int>(sim.outcome())));
    if (!write_journal(sim, files)) {
        return oa4::cli::kExitError;
    }
    return sim.outcome() == Outcome::invalid_state ? oa4::cli::kExitError : oa4::cli::kExitOk;
}

int run(const oa4::cli::Context& ctx) {
    constexpr std::string_view kUsage =
        "usage: sim run --days N [--cash X] [--income X] [--loan X --term 1..3] [--commands <file>] "
        "[--journal <file>] [--trace]\n"
        "       sim run (--days N | --years N) --map <folder> --exe <_.EXE> [--data <game folder>] [--no-tax] "
        "[--commands <file>] [--journal <file>] [--trace]\n"
        "       both: [--option <id>[=value]]... [--mods-dir <dir> [--enable <id>]... [--edition <id>]]";
    std::string error;
    constexpr std::array<std::string_view, 16> kValues{
        "--days", "--cash",     "--income",  "--loan",   "--term",     "--map",    "--exe",     "--years",
        "--data", "--commands", "--journal", "--option", "--mods-dir", "--enable", "--edition", "--editions"};
    constexpr std::array<std::string_view, 2> kFlags{"--trace", "--no-tax"};
    const auto args = oa4::cli::parse_args(ctx.args, kValues, kFlags, error);
    if (!args || args->positional.size() != 1 || args->positional[0] != "run") {
        OA4_LOG_ERROR("cli", "sim: {} ({})", error.empty() ? "expected the action 'run'" : error, kUsage);
        return oa4::cli::kExitUsage;
    }
    const auto years = args->value("--years") ? parse_int(args->value("--years")) : std::optional<std::int64_t>{0};
    const auto days = args->value("--days") || !args->value("--years") ? parse_int(args->value("--days"))
                                                                       : std::optional<std::int64_t>{0};
    if (!days || !years || *days < 0 || *days > 365 * 998 || *years < 0 || *years > 998 ||
        (*days == 0) == (*years == 0) || (*years > 0 && !args->value("--map"))) {
        OA4_LOG_ERROR("cli", "sim run: --days N (1..364270) or, with --map, --years N (1..998) is required ({})",
                      kUsage);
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
    oa4::sim::RuleOptions rules;
    rules.tweak.no_tax = args->has("--no-tax");
    for (const std::string& text : args->all("--option")) {
        std::string option_error;
        if (!oa4::sim::parse_option(rules, text, &option_error)) {
            OA4_LOG_ERROR("cli", "sim run: --option {}: {}", text, option_error);
            return oa4::cli::kExitUsage;
        }
    }
    for (const std::string& o : oa4::sim::active_options(rules)) {
        OA4_LOG_INFO("cli", "sim run: rule option {}", o);
    }
    CommandFiles files;
    if (const auto list = args->value("--commands")) {
        if (!read_commands(std::filesystem::path(*list), files.commands)) {
            return oa4::cli::kExitError;
        }
    }
    if (const auto journal = args->value("--journal")) {
        files.journal = std::filesystem::path(*journal);
    }
    if (args->value("--map") || args->value("--exe")) {
        if (!args->value("--map") || !args->value("--exe")) {
            OA4_LOG_ERROR("cli", "sim run: --map and --exe go together ({})", kUsage);
            return oa4::cli::kExitUsage;
        }
        const std::filesystem::path folder(*args->value("--map"));
        const std::filesystem::path game =
            args->value("--data") ? std::filesystem::path(*args->value("--data")) : folder.parent_path();
        return run_map(*days, *years, folder, std::filesystem::path(*args->value("--exe")), game, rules, files, *args);
    }
    OA4_LOG_SCOPE("SimRun", "days={} cash={} income={} loan={} term={}", *days, *cash, *income, *loan, *term);
    {
        auto set = oa4::sim::RuleSet::vanilla(nullptr, nullptr);  // no EXE here: only the spec keys can be patched
        report_rules(*args, set, rules);
    }

    constexpr std::int32_t kLand = 847'700;  // Berlin start values (economy.md section 5), synthetic here
    SyntheticWorld world{kLand};
    oa4::sim::GameState state;
    state.land_sum = kLand;
    oa4::sim::Events start_events;
    oa4::sim::economy::start_new_game(state, world, start_events, {.stammkapital = 4 * 25'961'991}, rules);
    state.cash = static_cast<std::int32_t>(*cash);
    oa4::sim::Simulation sim{state, world, oa4::sim::Rng{}, rules};
    if (!schedule_commands(sim, files)) {
        return oa4::cli::kExitError;
    }

    bool loan_pending = *loan > 0;
    std::int64_t day = 0;
    oa4::cli::out("date        weekday  cash         loans      aktiva       ytd_profit  income_tax  tax_due\n");
    while (day < *days && sim.outcome() == Outcome::running) {
        (void)sim.tick();
        print_results(sim);
        const oa4::sim::GameState& s = sim.state();
        if (s.sub_tick != 0) {
            continue;
        }
        if (s.hour == 12 && *income > 0) {
            oa4::sim::economy::book_income(sim.state(), oa4::sim::Category::trains, static_cast<std::int32_t>(*income));
        }
        if (loan_pending && s.hour == 9) {
            // The player's loan, as the bank window issues it (a closed bank: try again the next day).
            const oa4::sim::cmd::Result r = sim.execute_now(oa4::sim::cmd::LoanTake{
                .amount = static_cast<std::int32_t>(*loan), .term = static_cast<std::int32_t>(*term)});
            print_results(sim);
            OA4_LOG_INFO("cli", "sim run: loan of {} for {} year(s): {} interest {}", *loan, *term,
                         oa4::sim::cmd::reason_name(r.reason), r.amount);
            loan_pending = r.reason == oa4::sim::cmd::Reason::bank_closed;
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
    if (!write_journal(sim, files)) {
        return oa4::cli::kExitError;
    }
    return sim.outcome() == Outcome::invalid_state ? oa4::cli::kExitError : oa4::cli::kExitOk;
}

const oa4::cli::Registration kRegistration{
    {.name = "sim",
     .arguments = "run --days N [--cash X] [--income X] [--loan X --term 1..3] | (--days N | --years N) --map "
                  "<folder> --exe <_.EXE> [--data <game folder>] [--no-tax]; both: [--commands <file>] "
                  "[--journal <file>] [--option <id>[=value]]... [--mods-dir <dir> [--enable <id>]...] [--trace]",
     .summary = "run the simulation (synthetic economy, or a real map with vehicles, city growth, stock market and "
                "news) and print a daily or yearly summary",
     .run = &run}};

}  // namespace
