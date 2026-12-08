// The remake's demolish tool 27 (issues #81, #119, Modern only; ui.md 16.7, transport.md 3.8.5h): one tool for every
// object. Its window is built by the remake in the style of the building tools' windows (title bar and the white price
// box at (16, 16)); the original has no such window. The cursor cell shows the outline of what a click would take away
// (sim::cmd::plan_demolish: a building, a station, a bus stop, a slope or one connection of a track piece), its price
// in the box ("-" where it refuses, the price also when the cash is short, like #78) and, with BAUVORSCHAU, the object
// tinted green (it goes) or red (refused). A click issues the object's own remove command (building_demolish for
// buildings: the player's own with its tool's ENTFERNEN rules, a town building bought out); refusals show the
// original's message of that tool.
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "building_tools.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/core/log.hpp"

namespace oa4::app::tools {
namespace {

// The window: 112 wide like the building tools' (their D records at x 6, 99 wide), title and price box only.
constexpr std::int32_t kWidth = 112;
constexpr std::int32_t kHeight = 62;
constexpr std::int32_t kPriceY = 33;  // window y of the price box (the empty D record)

formats::FmtRecord record(char type, std::vector<std::int32_t> numbers, std::string text = {}) {
    formats::FmtRecord r;
    r.type = type;
    r.kind = formats::fmt_kind_of(type);
    r.numbers = std::move(numbers);
    r.text = std::move(text);
    return r;
}

class DemolishToolWindow final : public BuildToolWindow {
public:
    explicit DemolishToolWindow(const WindowEntry& entry) : BuildToolWindow(entry), id_(entry.fmt_id) {
        set_green_removal(true);
    }

protected:
    ui::DrawnWindow draw_window(WindowContext& ctx) override {
        const formats::FmtWindow window{.id = static_cast<std::uint32_t>(id_),
                                        .width = static_cast<std::uint32_t>(kWidth),
                                        .height = static_cast<std::uint32_t>(kHeight),
                                        .offset = 0,
                                        .records = {record('D', {6, 9, 99, 20}, text(Text::demolish, ctx.language())),
                                                    record('D', {6, kPriceY, 99, 20}, "")}};
        set_price_box(kPriceY);
        return draw_fmt(ctx, window, origin());
    }
    [[nodiscard]] bool placeable() const noexcept override { return true; }
    [[nodiscard]] render::Size window_size(WindowContext& /*ctx*/) const override { return {kWidth, kHeight}; }

    void draw_state(WindowContext& ctx) override { show_price_or_dash(ctx, std::nullopt); }

    void on_button(WindowContext& /*ctx*/, std::uint16_t id) override {
        OA4_LOG_TRACE("app", "demolish tool: button {:#x} ignored", id);
    }

    // Modern (#365): a held Ctrl is the delete mode for material piles (no button; the stored mode byte stays).
    [[nodiscard]] bool ctrl_switches_mode() const noexcept override { return true; }
    void on_mode(WindowContext& ctx) override { on_cursor(ctx, cursor_cell()); }

    void on_press(WindowContext& ctx, ScreenCell cell) override {
        const sim::cmd::DemolishPlan plan = removal_plan(ctx, cell, sim::cmd::DemolishScope::everything);
        if (plan.kind == sim::cmd::DemolishKind::goods) {
            press_goods(ctx, plan, cell);
        } else if (plan.command) {
            build(ctx, *plan.command);
        } else {
            OA4_LOG_INFO("app", "demolish tool at ({}, {}): nothing to remove ({}; message {:#x}, {:#x})", cell.x,
                         cell.ys, sim::cmd::reason_name(plan.result.reason), plan.result.message_a,
                         plan.result.message_b);
            if (plan.result.message_a != 0 || plan.result.message_b != 0) {
                ctx.message(plan.result.message_a, plan.result.message_b);
            }
        }
        on_cursor(ctx, cursor_cell());
    }

    void on_cursor(WindowContext& ctx, std::optional<ScreenCell> cell) override {
        if (!cell) {
            hide_outline(ctx);
            show_price_or_dash(ctx, std::nullopt);
            return;
        }
        const sim::cmd::DemolishPlan plan = removal_plan(ctx, *cell, sim::cmd::DemolishScope::everything);
        std::vector<ScreenCell> cells = plan_cells(plan);
        if (cells.empty()) {
            cells.push_back(*cell);
        }
        if (plan.kind == sim::cmd::DemolishKind::goods) {
            hover_goods(ctx, plan, cells);
            return;
        }
        show_outline(ctx, cells);
        // The price also when the cash is short: the figure the player needs (as the build-over total, #78).
        const bool priced = plan.command &&
                            (plan.result.ok() || plan.result.reason == sim::cmd::Reason::cannot_afford) &&
                            (plan.result.ok() || plan.result.amount > 0);
        show_price_or_dash(ctx, priced ? std::optional<std::int32_t>{plan.result.amount} : std::nullopt);
        const sim::cmd::Command ghost = plan.command
                                            ? *plan.command
                                            : sim::cmd::Command{sim::cmd::BuildingDemolish{
                                                  .x = cell->x, .ys = cell->ys, .view_level = view_level(ctx)}};
        show_ghost(ctx, ghost, true, cells);
    }

private:
    // Material pile under the cursor (#365): free either way. Click = move to the nearest free cell (ghost there),
    // Ctrl + click = delete (no ghost).
    void hover_goods(WindowContext& ctx, const sim::cmd::DemolishPlan& plan, std::vector<ScreenCell> cells) {
        if (remove_mode()) {
            show_outline(ctx, cells);  // takes the ghost away
            show_price_or_dash(ctx, 0);
            return;
        }
        if (plan.goods_target && plan.command) {
            cells.push_back({.x = plan.goods_target->x, .ys = plan.goods_target->y - 2 * plan.level});
            show_outline(ctx, cells);
            show_price_or_dash(ctx, 0);
            show_ghost(ctx, *plan.command, false, cells);
            return;
        }
        // No free cell: dash and the red mark of a refused removal.
        show_outline(ctx, cells);
        show_price_or_dash(ctx, std::nullopt);
        show_ghost(
            ctx,
            sim::cmd::BuildingDemolish{.x = cells.front().x, .ys = cells.front().ys, .view_level = view_level(ctx)},
            true, cells);
    }

    void press_goods(WindowContext& ctx, const sim::cmd::DemolishPlan& plan, ScreenCell cell) {
        if (remove_mode() && plan.goods_delete) {
            build(ctx, *plan.goods_delete);
        } else if (plan.command) {
            build(ctx, *plan.command);
        } else {
            OA4_LOG_INFO("app", "demolish tool at ({}, {}): no free cell for the goods", cell.x, cell.ys);
            ctx.own_message(text(Text::goods_no_room, ctx.language()));
        }
    }

    std::int32_t id_;
};

}  // namespace

std::unique_ptr<GameWindow> make_demolish_tool(const WindowEntry& entry) {
    return std::make_unique<DemolishToolWindow>(entry);
}

}  // namespace oa4::app::tools
