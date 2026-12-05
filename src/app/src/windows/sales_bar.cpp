// Umsatz: the sales bar, A4.FMT windows 70-72, non-modal (ui.md 11). Package G4.
//
// UMSATZ steps the stage 0 -> 1 -> 2 -> 3 -> 0 (window 70 / 71 / 72 at the bottom of the map view). The window is
// drawn from A4.FMT; its content (cash row, category rows, totals, bar graph) is drawn on top by this file, as the
// original's window hooks do (ui.md 2.8), and redrawn once per game day. All values are read from the economy state.
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>

#include "factories.hpp"
#include "oa4/app/session.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/ui/map_layout.hpp"
#include "oa4/ui/number_print.hpp"

namespace oa4::app {
namespace {

constexpr std::uint32_t kFirstWindow = 70;  // stage s draws window 69 + s
constexpr std::int32_t kWindowHeight[3] = {32, 96, 144};
constexpr std::int32_t kChartRows[3] = {4, 20, 28};  // series table DS:0x1E32 rows 0..2 (height in 4-px units)
constexpr std::int32_t kChartBars = 12;
constexpr std::int32_t kChartMajor = 6;
constexpr std::int32_t kNumberWidth = 14;
constexpr std::int32_t kTaxWidth = 13;
constexpr int kMaxSeries[3] = {0, 9, 12};  // last button index a stage accepts
constexpr int kPeriodButton = 13;          // buttons 1013..1015: day, month, year (stage 3)
constexpr std::uint8_t kBlack = 0x0B;
constexpr std::uint8_t kMarkedFill = 0xCB;
constexpr std::uint8_t kText = 0xBB;
constexpr std::uint8_t kMarkedText = 0xBF;

// --- bar chart (ui.md 2.11, `1822:26e0`) --------------------------------------------------------------------------

struct Scale {
    std::int64_t step = 1;
    std::int32_t phase = 1;
    std::int32_t negative_cells = 0;  // c
};

Scale chart_scale(const std::array<std::int32_t, kChartBars>& values, std::int32_t height) {
    std::int64_t max_value = 0;
    std::int64_t min_value = 0;
    for (const std::int32_t v : values) {
        max_value = std::max<std::int64_t>(max_value, v);
        min_value = std::min<std::int64_t>(min_value, v);
    }
    const std::int64_t m = -min_value;
    std::int64_t step = 1;
    std::int64_t base = 1;
    std::int32_t phase = 1;
    for (int guard = 0; guard < 40; ++guard) {
        std::int64_t c = ((m / step) + 4) / 5 * 5;
        if (m > 0 && c == 0 && height > 6) {
            c = 5;
        }
        if ((max_value + 1) / step + c < height) {
            return {.step = step, .phase = phase, .negative_cells = static_cast<std::int32_t>(c)};
        }
        if (phase == 1) {
            step = 2 * base;
            phase = 2;
        } else {
            base *= 10;
            step = base;
            phase = 1;
        }
    }
    return {.step = step, .phase = phase, .negative_cells = 0};  // unreachable for 32-bit values
}

// Backdrop, grid, bars and labels of one chart; (x, y) = top-left of the grid, `row` = series table row 0..2.
void draw_chart(ui::Canvas& canvas, const formats::BitmapFont* label_font, std::int32_t x, std::int32_t y, int row,
                const std::array<std::int32_t, kChartBars>& values) {
    const std::int32_t n = kChartBars;
    const std::int32_t h = kChartRows[row];
    const std::int32_t yb = y + 4 * h;
    const Scale sc = chart_scale(values, h);
    const std::int32_t z = yb - 4 * sc.negative_cells;

    canvas.box(x - 15, y - 3, x + 4 * n, yb + 3, 0x0F);  // backdrop (label mode 1)
    // Grid: minor verticals, horizontals (every fifth in 0xCB), then the major verticals.
    for (std::int32_t i = 0; i <= n; ++i) {
        if (i % kChartMajor != 0) {
            canvas.line(x + 4 * i, y, x + 4 * i, yb, kBlack);
        }
    }
    for (std::int32_t j = 0; j <= h; ++j) {
        canvas.line(x, yb - 4 * j, x + 4 * n, yb - 4 * j, j % 5 == 0 ? kMarkedFill : kBlack);
    }
    for (std::int32_t i = 0; i <= n; ++i) {
        if (i % kChartMajor == 0 || i == n) {
            canvas.line(x + 4 * i, y, x + 4 * i, yb, kMarkedFill);
        }
    }
    // Bars: index 0 is the rightmost; hollow 3-pixel columns.
    for (std::int32_t i = 0; i < n; ++i) {
        const std::int32_t xi = x + 4 * (n - 1 - i);
        const std::int64_t bar = (values[static_cast<std::size_t>(i)] / sc.step) * 4;
        if (values[static_cast<std::size_t>(i)] >= 0) {
            const std::int32_t top = (z - bar < 0 || z - bar > 640) ? yb : static_cast<std::int32_t>(z - bar);
            canvas.outline(xi + 1, top, xi + 3, z, kText);
        } else {
            const std::int32_t bottom = z - bar > 640 ? yb : static_cast<std::int32_t>(z - bar);
            canvas.line(xi + 1, z, xi + 3, z, kText);
            canvas.outline(xi + 1, z, xi + 3, bottom, 0xCC);
        }
    }
    // Labels: the mantissa of every fifth grid line, two characters, plus a tick.
    for (std::int32_t j = 0; j <= h; j += 5) {
        std::int32_t v = (j - sc.negative_cells) * sc.phase;
        if (sc.phase == 2) {
            v /= 10;
        }
        const std::int32_t mag = v < 0 ? -v : v;
        const std::string label{static_cast<char>('0' + (mag / 10) % 10), static_cast<char>('0' + mag % 10)};
        if (label_font != nullptr) {
            ui::draw_text8(canvas, *label_font, label, x - 12, yb - 4 * j - 2, v < 0 ? 0xCC : kText);
        }
        canvas.line(x - 2, yb - 4 * j, x - 1, yb - 4 * j, kText);
    }
}

// --- values -------------------------------------------------------------------------------------------------------

std::int32_t saturate(std::int64_t v) {
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(v, INT32_MIN, INT32_MAX));
}

// The 12 ages of the chosen period for series button `series` (0 BAR, 1..3 trains, 4..6 buses, 7..9 subsidiaries,
// 10..12 totals; income / expenses / result).
std::array<std::int32_t, kChartBars> graph_values(const sim::GameState& s, int series, int period) {
    std::array<std::int32_t, kChartBars> out{};
    const auto p = static_cast<std::size_t>(period);
    if (series <= 0) {
        return s.cash_hist[p];
    }
    const int group = (series - 1) / 3;
    const int kind = (series - 1) % 3;
    for (std::size_t age = 0; age < out.size(); ++age) {
        std::int64_t income = 0;
        std::int64_t expense = 0;
        for (std::size_t cat = 0; cat < 3; ++cat) {
            if (group == 3 || static_cast<int>(cat) == group) {
                income += s.income[cat][p][age];
                expense += s.expense[cat][p][age];
            }
        }
        out[age] = saturate(kind == 0 ? income : (kind == 1 ? expense : income - expense));
    }
    return out;
}

// --- the window ---------------------------------------------------------------------------------------------------

class SalesBar final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        if (ctx.session() == nullptr) {
            return Step::close;  // no game, nothing to show
        }
        stage_ = 1;
        ctx.play_sound("TURNPAGE.VOC");
        return draw_all(ctx) ? Step::keep : Step::close;
    }

    Step retrigger(WindowContext& ctx) override {
        ctx.play_sound("TURNPAGE.VOC");
        if (stage_ == 3) {
            return Step::close;  // stage 0: close() restores the map
        }
        undraw(ctx);
        ++stage_;
        series_ = std::min(series_, kMaxSeries[stage_ - 1]);
        return draw_all(ctx) ? Step::keep : Step::close;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        const int index = static_cast<int>(code) - 1000;
        if (stage_ == 0 || index < 0) {
            return Step::keep;
        }
        if (index <= kMaxSeries[stage_ - 1]) {
            set_mark(ctx, series_, false);
            series_ = index;
            set_mark(ctx, series_, true);
        } else if (stage_ == 3 && index >= kPeriodButton && index < kPeriodButton + 3) {
            set_mark(ctx, kPeriodButton + period_, false);
            period_ = index - kPeriodButton;
            set_mark(ctx, kPeriodButton + period_, true);
        } else {
            return Step::keep;
        }
        OA4_LOG_DEBUG("app", "sales bar: series {} period {}", series_, period_);
        draw_content(ctx);
        return Step::keep;
    }

    void on_day(WindowContext& ctx) override {
        if (stage_ != 0 && drawn_) {
            draw_content(ctx);
        }
    }

    void on_map_redrawn(WindowContext& ctx) override {
        if (stage_ == 0 || !drawn_) {
            return;
        }
        ctx.desktop().stack().discard(static_cast<std::int32_t>(window_id()));  // the saved pixels are stale
        drawn_ = false;
        draw_all(ctx);
    }

    void close(WindowContext& ctx) override {
        undraw(ctx);
        stage_ = 0;
    }

    [[nodiscard]] bool modal() const noexcept override { return false; }
    [[nodiscard]] bool shrinks_map_view() const noexcept override { return true; }

private:
    [[nodiscard]] std::uint32_t window_id() const noexcept {
        return kFirstWindow - 1 + static_cast<std::uint32_t>(stage_);
    }

    struct Geometry {
        std::int32_t x = 0;
        std::int32_t y = 0;
        ui::ClipRect clip;
    };

    // The bar sits right above the bottom bar at the original's x 32 of the (centred) bottom bar picture, so it keeps
    // its place relative to the UMSATZ button on a widescreen canvas (ui.md 11); clipped to the map view.
    [[nodiscard]] Geometry geometry(WindowContext& ctx) const {
        const render::Size size = ctx.desktop().canvas().framebuffer().size();
        const ui::MapScreenLayout layout = ui::compute_map_screen_layout(size, ctx.satellite_stage());
        const std::int32_t bottom = layout.bottom_row.y;
        const std::int32_t y = bottom - kWindowHeight[stage_ - 1];
        return {.x = layout.sales_bar_x,
                .y = y,
                .clip = {layout.map_view.x, y, layout.map_view.x + layout.map_view.w - 1, bottom - 1}};
    }

    // False when the A4.FMT file has no such window (logged); nothing is shown then.
    bool draw_all(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        geo_ = geometry(ctx);
        ui::FmtDrawOptions options = desk.window_defaults;
        options.satellite_stage = ctx.satellite_stage();
        options.hit_origin = render::Point{0, 0};  // non-modal: absolute boxes, polled with the map tables
        options.bar_clip = geo_.clip;
        options.bar_text_clip = std::pair{geo_.clip.x1, geo_.clip.x2};
        clear_hit_tables(ctx);
        ui::DrawnWindow drawn;
        try {
            drawn = desk.open_window(window_id(), geo_.x, geo_.y, options);
        } catch (const formats::FormatError& e) {
            OA4_LOG_ERROR("app", "sales bar: A4.FMT window {} cannot be drawn: {}", window_id(), e.what());
            return false;
        }
        hits_ = drawn.hits;
        add_hit_table(std::move(drawn.hits));
        drawn_ = true;
        set_mark(ctx, series_, true);
        if (stage_ == 3) {
            set_mark(ctx, kPeriodButton + period_, true);
        }
        draw_content(ctx);
        return true;
    }

    void undraw(WindowContext& ctx) {
        if (drawn_) {
            ctx.desktop().close_window(window_id(), geo_.x, geo_.y);
            drawn_ = false;
        }
        clear_hit_tables(ctx);
    }

    // close_fmt_windows only clears the tables here: this window draws without draw_fmt (its own clip and origin).
    void clear_hit_tables(WindowContext& ctx) { close_fmt_windows(ctx); }

    // Button mark (`1822:1362`): a selected button's fill 0x0B becomes 0xCB and its text 0xBB becomes 0xBF.
    void set_mark(WindowContext& ctx, int index, bool on) {
        for (const ui::HitEntry& e : hits_) {
            if (e.kind == ui::kHitEnd) {
                break;
            }
            if (e.id != 1000 + index || (e.kind != ui::kHitAbsolute && e.kind != ui::kHitOffset)) {
                continue;
            }
            ui::Canvas& canvas = ctx.desktop().canvas();
            const ui::CursorPause pause(ctx.desktop());
            canvas.set_clip(geo_.clip);
            for (std::int32_t py = e.y1; py <= e.y2; ++py) {
                for (std::int32_t px = std::max(e.x1, geo_.clip.x1); px <= std::min(e.x2, geo_.clip.x2); ++px) {
                    const std::uint8_t now = canvas.framebuffer().at({px, py});
                    if (on && now == kBlack) {
                        canvas.pixel(px, py, kMarkedFill);
                    } else if (on && now == kText) {
                        canvas.pixel(px, py, kMarkedText);
                    } else if (!on && now == kMarkedFill) {
                        canvas.pixel(px, py, kBlack);
                    } else if (!on && now == kMarkedText) {
                        canvas.pixel(px, py, kText);
                    }
                }
            }
            canvas.reset_clip();
            return;
        }
    }

    // The window hooks of ui.md 2.8: cash row, category rows, totals, graph.
    void draw_content(WindowContext& ctx) {
        GameSession* session = ctx.session();
        if (session == nullptr || stage_ == 0) {
            return;
        }
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        ui::Canvas& canvas = desk.canvas();
        canvas.set_clip(geo_.clip);
        canvas.set_text_clip(geo_.clip.x1, geo_.clip.x2);
        const sim::GameState& s = session->state();
        const auto p = static_cast<std::size_t>(period_);
        // The number printer's mode 0 font pointer 5c31:1B20 is ASC16L (ui.md 8.2), as in Bericht and Wachstum; the
        // bold ASC16S is the status clock's font only.
        const formats::BitmapFont* number_font = desk.resources().fonts.asc16l;
        const std::int32_t x = geo_.x;
        const std::int32_t y = geo_.y;
        const auto number = [&](std::int32_t value, std::int32_t at_x, std::int32_t at_y, std::int32_t width,
                                ui::NumberFormat format) {
            if (number_font != nullptr) {
                ui::draw_number(canvas, *number_font, value, at_x, at_y, width, format);
            }
        };
        using namespace ui::number_format;
        number(s.cash, x + 240, y + 14, kNumberWidth, grey_signed);
        number(s.loans, x + 392, y + 14, kNumberWidth, grey_signed);
        number(std::max(s.tax_due, 0), x + 544, y + 14, kTaxWidth, grey_signed);
        std::int64_t sum_income = 0;
        std::int64_t sum_expense = 0;
        for (std::size_t cat = 0; cat < 3 && stage_ >= 2; ++cat) {
            const std::int32_t income = s.income[cat][p][0];
            const std::int32_t expense = s.expense[cat][p][0];
            const std::int32_t row = y + 38 + 19 * static_cast<std::int32_t>(cat);
            number(income, x + 240, row, kNumberWidth, grey);
            number(expense, x + 392, row, kNumberWidth, grey);
            number(saturate(static_cast<std::int64_t>(income) - expense), x + 544, row, kNumberWidth, grey_signed);
            sum_income += income;
            sum_expense += expense;
        }
        if (stage_ == 3) {
            number(saturate(sum_income), x + 240, y + 95, kNumberWidth, grey);
            number(saturate(sum_expense), x + 392, y + 95, kNumberWidth, grey);
            number(saturate(sum_income - sum_expense), x + 544, y + 95, kNumberWidth, grey_signed);
        }
        draw_chart(canvas, desk.resources().fonts.asc08s, x + 18, y + 11, stage_ - 1,
                   graph_values(s, series_, period_));
        if (stage_ == 3) {
            draw_caption(ctx, canvas);
        }
        canvas.reset_clip();
        canvas.reset_text_clip();
    }

    // Period caption under the graph (stage 3); the box and colours follow the spec literally (no capture).
    void draw_caption(WindowContext& ctx, ui::Canvas& canvas) const {
        static constexpr std::array<std::array<const char*, 3>, 2> kCaption{
            {{"12 TAGE", "12 MONATE", "12 JAHRE"}, {"12 DAYS", "12 MONTHS", "12 YEARS"}}};
        static constexpr std::int32_t kOffset[3] = {18, 10, 14};
        canvas.box(geo_.x + 8, geo_.y + 129, geo_.x + 62, geo_.y + 134, 0xBF);
        if (const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc08s) {
            const auto lang = static_cast<std::size_t>(ctx.language());
            ui::draw_text8(canvas, *font, kCaption[lang][static_cast<std::size_t>(period_)], geo_.x + kOffset[period_],
                           geo_.y + 129, kText);
        }
    }

    int stage_ = 0;
    int series_ = 0;
    int period_ = 0;
    bool drawn_ = false;
    Geometry geo_;
    ui::HitTable hits_;
};

}  // namespace

namespace factory {

std::unique_ptr<GameWindow> sales_bar(const WindowEntry& /*entry*/) {
    return std::make_unique<SalesBar>();
}

}  // namespace factory
}  // namespace oa4::app
