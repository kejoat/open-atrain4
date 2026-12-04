// sim run --days N [--cash X] [--income X] [--loan X --term Y] [--trace]: runs the economy core from a synthetic
// start state (no map, no vehicles) and prints a daily summary. Proves the sim module end to end; the economy is
// only driven by what the options book (transport income comes with M6).
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>

#include "args.hpp"
#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/bank.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/simulation.hpp"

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

int run(const oa4::cli::Context& ctx) {
    constexpr std::string_view kUsage =
        "usage: sim run --days N [--cash X] [--income X] [--loan X --term 1..3] [--trace]";
    std::string error;
    constexpr std::array<std::string_view, 5> kValues{"--days", "--cash", "--income", "--loan", "--term"};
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
     .arguments = "run --days N [--cash X] [--income X] [--loan X --term 1..3] [--trace]",
     .summary = "run the economy simulation from a synthetic start and print a daily summary",
     .run = &run}};

}  // namespace
