// Bericht: the report, A4.FMT windows 73-77 (docs/spec/ui.md 12), also the annual report on 1 April (same windows).
// The opening command report_open (balance_sheet_update mid-day, ui.md 8.4) is issued by the window manager before
// open(); this file only draws. Each window gets its content hook (52c6:0124 ... 04ac, ui.md 2.8): the 12-month chart
// over the grid of its P widget, the current total in the title box and the rows. Closed only by Esc or a right
// click (the original waits for event 0x1B, other clicks do nothing).
#include <array>
#include <cstdint>
#include <exception>
#include <memory>
#include <span>

#include "factories.hpp"
#include "month_chart.hpp"
#include "oa4/app/session.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/ui/number_print.hpp"

namespace oa4::app::factory {
namespace {

// 64-bit: AKTIVA and KAPITAL hold cash (tweak.cash_64bit, #152).
using Column = std::array<std::int64_t, 12>;

constexpr std::int32_t kFieldWidth = 14;     // cells of every number field of the report
constexpr std::int32_t kValueX = 200;        // last cell of the totals and rows, window relative
constexpr std::int32_t kTotalY = 13;         // total in the title box (white-box printer)
constexpr render::Point kChart{228, 20};     // month_bar_chart; the P widget's grid is at (220 + 8, 20)
constexpr render::Point kHitOrigin{32, 16};  // the original's event call offset (ui.md 12)

struct Row {
    std::int32_t y = 0;  // window relative; label y + 2, or the lower rule + 4 for a stepped row
    std::int64_t value = 0;
    bool sign = true;
};

struct Panel {
    std::uint32_t fmt_id = 0;
    render::Point at{};       // in the 640x480 screen
    std::int32_t series = 0;  // chart series 3..7
    bool total_sign = true;   // white-box printer of the title total: 28ad:0108 (sign) or 28ad:012e (no sign)
    Column column{};
    std::array<Row, 7> rows{};
    std::size_t row_count = 0;
};

// The running fiscal year of an income / expense history (ui.md 12: 0x148C = income[trains][2][0], ...).
template <class T>
Column column(const std::array<T, 12>& values) noexcept {
    Column out{};
    std::ranges::copy(values, out.begin());
    return out;
}

std::int32_t year_total(const sim::History& h) noexcept {
    return h[2][0];
}

// The five windows with the values of ui.md 12 (DGROUP addresses there). Signs (verified: oracle, #225): 73 and 76
// use the signed printers for the total and the rows, the last row of 74 too; the totals and the other rows of 74, 75
// and 77 use the unsigned ones (a negative value shows without its minus sign).
std::array<Panel, 5> panels(const sim::GameState& s) {
    using sim::Category;
    const auto inc = [&s](Category c) { return year_total(s.income.at(static_cast<std::size_t>(c))); };
    const auto exp = [&s](Category c) { return year_total(s.expense.at(static_cast<std::size_t>(c))); };
    return {{
        {.fmt_id = 73,
         .at = {32, 16},
         .series = 3,
         .column = column(s.aktiva),
         .rows = {{{35, s.cash, true},
                   {63, s.land, true},
                   {82, s.buildings, true},
                   {101, s.vehicles, true},
                   {148, s.subsidiaries, true},
                   {167, s.shares, true}}},
         .row_count = 6},
        {.fmt_id = 74,
         .at = {32, 216},
         .series = 4,
         .total_sign = false,
         .column = column(s.expenses_col),
         .rows = {{{35, exp(Category::trains), false},
                   {54, exp(Category::buses), false},
                   {73, exp(Category::subsidiaries), false},
                   {111, s.expense_misc, false},
                   {130, s.expense_fees, false},
                   {168, s.expense_loan_interest, false},
                   {206, s.ytd_profit, true}}},
         .row_count = 7},
        {.fmt_id = 75,
         .at = {312, 16},
         .series = 5,
         .total_sign = false,
         .column = column(s.liabilities),
         .rows = {{{35, s.loans, false}, {73, s.income_tax, false}, {111, s.wealth_tax, false}}},
         .row_count = 3},
        {.fmt_id = 76,
         .at = {312, 156},
         .series = 6,
         .column = column(s.capital),
         .rows = {{{54, s.stammkapital, true}, {73, s.profit, true}}},
         .row_count = 2},
        {.fmt_id = 77,
         .at = {312, 256},
         .series = 7,
         .total_sign = false,
         .column = column(s.revenue_col),
         .rows = {{{35, inc(Category::trains), false},
                   {54, inc(Category::buses), false},
                   {92, inc(Category::subsidiaries), false},
                   {130, s.sales_gain, false},
                   {168, s.interest_income, false}}},
         .row_count = 5},
    }};
}

class ReportWindow final : public GameWindow {
public:
    explicit ReportWindow(const WindowEntry& entry) : entry_(&entry) {}

    Step open(WindowContext& ctx) override {
        const GameSession* session = ctx.session();
        if (session == nullptr) {
            OA4_LOG_WARN("app", "window '{}': no game running, nothing to report", entry_->name);
            return Step::close;
        }
        const sim::GameState& s = session->state();
        const unsigned col = sim::fiscal_column(s.month);
        OA4_LOG_SCOPE("ReportWindow::open", "name={} year={} month={} col={} cash={}", entry_->name, s.year, s.month,
                      col, s.cash);
        // The five windows fill the original's screen above the bottom bar: in widescreen they move with the centred
        // bottom bar (WindowContext::bottom_bar_origin), at 640x480 they stay at the original's positions.
        const render::Point o = ctx.bottom_bar_origin();
        set_hit_offset({kHitOrigin.x + o.x, kHitOrigin.y + o.y});
        try {
            for (Panel p : panels(s)) {
                p.at = {p.at.x + o.x, p.at.y + o.y};
                draw_fmt(ctx, p.fmt_id, p.at);
                draw_content(ctx, p, col);
            }
        } catch (const std::exception& e) {  // A4.FMT without the report windows: close() restores what was drawn
            OA4_LOG_ERROR("app", "window '{}' (A4.FMT 73-77) cannot be drawn: {}", entry_->name, e.what());
            return Step::close;
        }
        return Step::keep;
    }

    [[nodiscard]] bool shrinks_map_view() const noexcept override { return true; }  // DS:0x1142 = 1

private:
    // The window's content hook: grid (P 73..77), chart, total, rows.
    static void draw_content(WindowContext& ctx, const Panel& p, unsigned col) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        ui::Canvas& c = desk.canvas();
        const ui::FmtFonts& fonts = desk.resources().fonts;
        const std::int32_t cx = p.at.x + kChart.x;
        const std::int32_t cy = p.at.y + kChart.y;
        chart::draw_grid(c, cx, cy, p.series);
        const auto bars = chart::chart_values(p.column);
        chart::draw_chart(c, fonts.asc08s, cx, cy, p.series, std::span<const std::int32_t>(bars));
        if (fonts.asc16l == nullptr) {
            OA4_LOG_ERROR("app", "report window {}: ASC16L missing, numbers not drawn", p.fmt_id);
            return;
        }
        const std::int32_t x = p.at.x + kValueX;
        ui::draw_number(c, *fonts.asc16l, p.column.at(col), x, p.at.y + kTotalY, kFieldWidth,
                        p.total_sign ? ui::number_format::box_signed : ui::number_format::box);
        for (std::size_t i = 0; i < p.row_count; ++i) {
            const Row& r = p.rows.at(i);
            ui::draw_number(c, *fonts.asc16l, r.value, x, p.at.y + r.y, kFieldWidth,
                            r.sign ? ui::number_format::grey_signed : ui::number_format::grey);
        }
    }

    const WindowEntry* entry_;
};

}  // namespace

std::unique_ptr<GameWindow> report(const WindowEntry& entry) {
    return std::make_unique<ReportWindow>(entry);
}

}  // namespace oa4::app::factory
