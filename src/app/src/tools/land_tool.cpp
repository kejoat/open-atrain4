// Land tool 19, window 49 BAULAND (ui.md 16.2, transport.md 3.8.5f). Package G2c.
//
// KAUF / VERK work on a rectangle: the press fixes the start cell, the rectangle follows the mouse (outline of its
// border cells, price of the rectangle) and ends where the button is released - or, when it was released on the start
// cell, at the next click - like the straight drags of the track tools. The commands are land_buy / land_sell; the
// four counts of the legend (EIGEN, OFFEN, HUEGEL, AGRAR) come from sim::city::land_overview.
#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <optional>
#include <vector>

#include "building_tools.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/number_print.hpp"

namespace oa4::app::tools {
namespace {

constexpr std::int32_t kCountX = 0x70;    // last cell of the legend numbers (2282:1916)
constexpr std::int32_t kCountY = 0x37;    // first row; the rows are 19 apart
constexpr std::int32_t kCountWidth = 6;   // cells of the count field
constexpr std::int32_t kPlaneYShift = 6;  // screen cell (x, ys) = map cell (x, ys + 6) at the picking plane (level 3)

// Diagonal coordinates of a screen cell (3.8.5f): u = x + y - y / 2, v = y - u.
std::pair<int, int> diag(ScreenCell c) noexcept {
    const int y = c.ys + kPlaneYShift;
    const int u = c.x + y - y / 2;
    return {u, y - u};
}

// The cells on the border of the rectangle between `a` and `b` (the outline shown while dragging).
std::vector<ScreenCell> rectangle_border(ScreenCell a, ScreenCell b) {
    const auto [ua, va] = diag(a);
    const auto [ub, vb] = diag(b);
    const int u0 = std::min(ua, ub);
    const int u1 = std::max(ua, ub);
    const int v0 = std::min(va, vb);
    const int v1 = std::max(va, vb);
    std::vector<ScreenCell> cells;
    for (int u = u0; u <= u1; ++u) {
        for (int v = v0; v <= v1; ++v) {
            if (u != u0 && u != u1 && v != v0 && v != v1) {
                continue;
            }
            const int y = u + v;
            cells.push_back({.x = u - (y - y / 2), .ys = y - kPlaneYShift});
        }
    }
    return cells;
}

// The four corners of the rectangle between `a` and `b` (2282:2b6a: start, end and the cells (u_a, v_b), (u_b, v_a)).
std::array<ScreenCell, 4> rectangle_corners(ScreenCell a, ScreenCell b) {
    const auto [ua, va] = diag(a);
    const auto [ub, vb] = diag(b);
    const auto cell = [](int u, int v) {
        const int y = u + v;
        return ScreenCell{.x = u - (y - y / 2), .ys = y - kPlaneYShift};
    };
    return {a, b, cell(ua, vb), cell(ub, va)};
}

class LandToolWindow final : public BuildToolWindow {
public:
    explicit LandToolWindow(const WindowEntry& entry) : BuildToolWindow(entry) { set_cell_dy(2); }

protected:
    [[nodiscard]] bool placeable() const noexcept override { return true; }
    // Modern (#324): a held Ctrl is the sell mode (VERK) for as long as it is down; the stored mode byte stays.
    [[nodiscard]] bool ctrl_switches_mode() const noexcept override { return true; }

    void draw_state(WindowContext& ctx) override {
        locate_price_box(ctx);
        mark_buttons(ctx, mode_button(), 0, 1);
        draw_counts(ctx);
        show_price_or_dash(ctx, std::nullopt);
    }

    void on_button(WindowContext& /*ctx*/, std::uint16_t id) override {
        OA4_LOG_TRACE("app", "land tool: button {:#x} ignored", id);
    }

    void on_mode(WindowContext& ctx) override {
        cancel(ctx);
        on_cursor(ctx, cursor_cell());
    }
    // #198: a level key drops the rectangle in progress, like a mode change.
    void on_level(WindowContext& ctx) override { cancel(ctx); }

    void on_press(WindowContext& ctx, ScreenCell cell) override {
        if (!start_) {
            start_ = cell;
            released_ = false;
            preview(ctx, cell);
        } else if (released_) {
            commit(ctx, cell);
        }
    }

    void on_release(WindowContext& ctx, std::optional<ScreenCell> cell) override {
        if (!start_ || released_) {
            return;
        }
        if (cell && *cell != *start_) {
            commit(ctx, *cell);  // a drag: the release ends the rectangle
        } else {
            released_ = true;  // a click: the rectangle follows the mouse until the next click
        }
    }

    void on_cursor(WindowContext& ctx, std::optional<ScreenCell> cell) override {
        if (!cell) {
            if (!start_) {
                hide_outline(ctx);
                show_price_or_dash(ctx, std::nullopt);
            }
            return;
        }
        preview(ctx, *cell);
    }

private:
    [[nodiscard]] sim::cmd::Command command(WindowContext& ctx, ScreenCell a, ScreenCell b) const {
        const std::int32_t level = view_level(ctx);
        if (remove_mode()) {
            return sim::cmd::LandSell{.x0 = a.x, .ys0 = a.ys, .x1 = b.x, .ys1 = b.ys, .view_level = level};
        }
        return sim::cmd::LandBuy{.x0 = a.x, .ys0 = a.ys, .x1 = b.x, .ys1 = b.ys, .view_level = level};
    }

    // Without a press the "rectangle" is the cursor cell itself.
    void preview(WindowContext& ctx, ScreenCell to) {
        const ScreenCell from = start_.value_or(to);
        const std::vector<ScreenCell> border = rectangle_border(from, to);
        if (start_) {
            // 2282:2f5e / 2b6a: the rectangle's four corners joined by XOR 0x0F lines (verified: COMO drag capture).
            show_outline(ctx, {});
            show_lines(ctx, rectangle_pixels(ctx, rectangle_corners(from, to)));
        } else {
            show_lines(ctx, {});
            show_outline(ctx, border);  // the 1 x 1 tool cursor (1e54:0818)
        }
        const sim::cmd::Command cmd = command(ctx, from, to);
        const sim::cmd::Result r = ctx.check(cmd);
        // Buying books -price, selling +price; a purchase the cash cannot pay carries no amount. No counted cell
        // (r.code = 0) shows "-" like a refusal (verified in the original, 2026-12-06).
        std::optional<std::int32_t> price;
        if (r.ok() && r.code > 0) {
            price = std::abs(r.amount);
        }
        if (!start_ && !ctx.modern_ui()) {
            // Classic hover without a press: the building tools' preview 2282:17a6, 4 x land_price of the cell. In KAUF
            // mode at the ground pick, "-" where the pick or the cell test fails (water, houses, roads); owned land and
            // fields show a price (verified: COMO, 35 cells; Berlin, #189). Modern (#189) keeps the price of the click
            // on this cell: what it books, "-" where it books nothing.
            const sim::city::City* city = ctx.city_model();
            if (!remove_mode() && city != nullptr) {
                price = sim::city::land_hover_price(*city, to.x, to.ys, view_level(ctx));
            } else if (price) {
                // From the click's sum (2 x land_price per cell, x 5/4): 12,000 where a click books 7,500.
                price = 2 * ((*price * 4 + 4) / 5);
            }
        }
        show_price_or_dash(ctx, price);
        show_ghost(ctx, cmd, remove_mode(), border);
    }

    void commit(WindowContext& ctx, ScreenCell to) {
        const ScreenCell from = *start_;
        start_.reset();
        released_ = false;
        const sim::cmd::Result r = build(ctx, command(ctx, from, to));
        if (r.ok()) {
            draw_counts(ctx);
        }
        on_cursor(ctx, cursor_cell());
    }

    void cancel(WindowContext& ctx) {
        start_.reset();
        released_ = false;
        hide_outline(ctx);
    }

    // 2282:1916: the four counts at x 0x70, y 0x37 + 19 i.
    void draw_counts(WindowContext& ctx) {
        const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
        const sim::city::City* city = ctx.city_model();
        if (font == nullptr || city == nullptr) {
            return;
        }
        const sim::city::LandOverview o = sim::city::land_overview(*city);
        const ui::CursorPause pause(ctx.desktop());
        const std::array<int, 4> counts{o.own, o.open, o.hills, o.farmland};
        for (std::size_t i = 0; i < counts.size(); ++i) {
            ui::draw_number(ctx.desktop().canvas(), *font, counts[i], kCountX + dx(),
                            kCountY + 19 * static_cast<std::int32_t>(i), kCountWidth, ui::number_format::count);
        }
    }

    std::optional<ScreenCell> start_{};
    bool released_ = false;
};

}  // namespace

std::unique_ptr<GameWindow> make_land_tool(const WindowEntry& entry) {
    return std::make_unique<LandToolWindow>(entry);
}

}  // namespace oa4::app::tools
