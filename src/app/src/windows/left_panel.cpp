// Left panel sub-menus (MENUC1B / MENUC3B / MENUC4B; ui.md 9). Package G1. The quick panel MENUQK (SYMBOLLEISTE EIN)
// is no window: like the original's table DS:0x3140 it belongs to the map screen (ui::left_panel_hits, GameApp).
//
// The original draws the panels as pictures with grid hit tables; a click on a cell reports 0x100 + k, the event of
// tool k, which opens the tool window over the (still open) sub-menu. The sub-menus are non-modal windows: their tables
// are polled together with the map screen's, and 0x80 / 0x82 / 0x83 toggle them. Modern only (#81): the BAUEN
// sub-menu gets an eleventh row, ABREISSEN / DEMOLISH (tool 27, event 0x11B), when its lengthened panel has room.
#include <algorithm>
#include <memory>
#include <string>

#include "factories.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/map_frame.hpp"
#include "oa4/ui/map_layout.hpp"

namespace oa4::app::factory {
namespace {

using ui::HitEntry;
using ui::HitTable;

constexpr std::uint16_t kEventTrains = 0x80;
constexpr std::uint16_t kEventBuild = 0x82;
constexpr std::uint16_t kEventProject = 0x83;
constexpr std::uint16_t kToolFirst = 0x100;
constexpr std::uint16_t kToolLast = ui::kDemolishToolEvent;
constexpr std::uint16_t kHoverInvert = 11;  // bars and panels: index inversion (ui.md 2.6 style 0)

// DS:0x30AC / 0x30C2 / 0x30D8: one column of 101 x 18 cells, `kind` + 246 is the first event.
HitEntry tool_grid(std::int32_t kind, std::int32_t y, std::int32_t rows, std::int32_t gap) {
    HitEntry e;
    e.kind = kind;
    e.columns = 1;
    e.cell_w = 101;
    e.rows = rows;
    e.cell_h = 18;
    e.gap_y = gap;
    e.x0 = 21;
    e.y0 = y;
    e.flags = ui::kFlagHoverGrey;
    return e;
}

// 0x80..0x83 buttons of the left panel (DS:0x3102); the lower panel is lengthened on taller canvases.
HitEntry toggle_box(std::uint16_t event, std::int32_t y1, std::int32_t y2, bool full_edge) {
    return ui::make_box(ui::kHitAbsolute, event, full_edge ? 0 : 2, y1, 15, y2, kHoverInvert);
}

class LeftPanelWindow final : public GameWindow {
public:
    LeftPanelWindow(const WindowEntry& entry, bool upper)
        : entry_(&entry), upper_(upper), lower_event_(entry.event == kEventProject ? kEventProject : kEventBuild) {}

    Step open(WindowContext& ctx) override {
        demolish_ = ctx.demolish_tool();
        layout_ = layout(ctx);
        build_tables(ctx);
        paint(ctx);
        OA4_LOG_DEBUG("app", "left panel '{}' open", entry_->name);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        if (code >= kToolFirst && code <= kToolLast) {
            // The tool window lies over the sub-menu, which stays open (ui.md 9).
            const WindowEntry* tool = find_window(Trigger::tool, code);
            if (tool == nullptr) {
                OA4_LOG_WARN("app", "left panel '{}': tool event {:#x} is not registered", entry_->name, code);
                return Step::keep;
            }
            OA4_LOG_DEBUG("app", "left panel '{}': cell -> tool event {:#x} ({})", entry_->name, code, tool->name);
            ctx.open_window(tool->name);
            return Step::keep;
        }
        if (upper_ && code == kEventTrains) {
            return Step::close;
        }
        if (!upper_ && (code == kEventBuild || code == kEventProject)) {
            if (code == lower_event_) {
                return Step::close;  // the same button again: toggle off
            }
            // The other lower button replaces the panel (DS:0x0EEE flips, the other flag clears; ui.md 9).
            lower_event_ = code;
            layout_ = layout(ctx);
            build_tables(ctx);
            paint(ctx);
            ctx.redraw_map();
        }
        return Step::keep;
    }

    void on_map_redrawn(WindowContext& ctx) override { paint(ctx); }

    void close(WindowContext& ctx) override {
        // Back to the closed look: the A picture (MENUC4A after PROJEKT, DS:0x0EEE stays 1).
        layout_ = layout(ctx);
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        if (upper_) {
            draw(desk, "MENUC1A.256", {.at = layout_.upper_panel});
        } else {
            draw(desk, lower_event_ == kEventProject ? "MENUC4A.256" : "MENUC3A.256", layout_.lower_panel);
        }
        desk.hover().resume(desk.canvas(), hovered);
        GameWindow::close(ctx);
    }

    // The open sub-menu is a panel picture, not an A4.FMT window: its box is what the build ghost must stay out of
    // (#395).
    [[nodiscard]] std::vector<render::Rect> drawn_rects() const override { return {box_}; }

    [[nodiscard]] bool modal() const noexcept override { return false; }
    [[nodiscard]] bool shrinks_map_view() const noexcept override { return true; }

private:
    static ui::MapScreenLayout layout(WindowContext& ctx) {
        return ui::compute_map_screen_layout(ctx.desktop().canvas().framebuffer().size(), ctx.satellite_stage());
    }

    // Returns the box the picture covers (lengthened placement included), empty when the picture is missing.
    static render::Rect draw(ui::Desktop& desk, const char* name, const ui::Extension& ext) {
        const formats::IndexedImage* image =
            desk.resources().pictures != nullptr ? desk.resources().pictures->picture(name) : nullptr;
        if (image == nullptr) {
            OA4_LOG_ERROR("app", "left panel: picture {} is not available", name);
            return {};
        }
        ui::draw_picture_extended(desk.canvas(), *image, ext);
        return {ext.at.x, ext.at.y, static_cast<std::int32_t>(image->width) + std::max(ext.extra.w, 0),
                static_cast<std::int32_t>(image->height) + std::max(ext.extra.h, 0)};
    }

    void paint(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        if (upper_) {
            box_ = draw(desk, "MENUC1B.256", {.at = layout_.upper_panel});
        } else {
            box_ = draw(desk, lower_event_ == kEventProject ? "MENUC4B.256" : "MENUC3B.256", layout_.lower_panel);
            if (demolish_row()) {
                if (const formats::IndexedImage* menu = desk.resources().pictures != nullptr
                                                            ? desk.resources().pictures->picture("MENUC3B.256")
                                                            : nullptr) {
                    ui::draw_demolish_row(desk.canvas(), *menu, text_utf8(Text::demolish_row, ctx.language()));
                }
            }
        }
        desk.hover().resume(desk.canvas(), hovered);
    }

    // The BAUEN sub-menu shows the demolish row (Modern, a panel long enough for it).
    [[nodiscard]] bool demolish_row() const noexcept {
        return demolish_ && lower_event_ == kEventBuild && ui::demolish_row_fits(layout_);
    }

    void build_tables(WindowContext& ctx) {
        close_fmt_windows(ctx);  // no A4.FMT window here: this only drops the tables of a previous variant
        HitTable table;
        const bool edge = ctx.full_edge_hits();
        const std::int32_t lower_bottom = ui::kLowerPanelY + ui::kPanelHeight + layout_.lower_panel.extra.h - 1;
        if (upper_) {
            table.push_back(toggle_box(kEventTrains, 16, 230, edge));
            table.push_back(tool_grid(10, 26, 10, 1));
        } else {
            table.push_back(toggle_box(kEventBuild, 232, 335, edge));
            table.push_back(toggle_box(kEventProject, 337, lower_bottom, edge));
            if (lower_event_ == kEventBuild) {
                table.push_back(tool_grid(20, 249, 10, 1));
                if (demolish_row()) {
                    table.push_back(tool_grid(ui::kDemolishToolEvent - 246, ui::kDemolishRowY, 1, 1));
                }
            } else {
                table.push_back(tool_grid(30, 249, 5, 3));
                table.push_back(tool_grid(35, 376, 2, 3));
            }
        }
        table.push_back(HitEntry{});
        add_hit_table(std::move(table));
    }

    const WindowEntry* entry_;
    bool upper_;
    std::uint16_t lower_event_;
    bool demolish_ = false;  // WindowContext::demolish_tool() at the opening
    ui::MapScreenLayout layout_{};
    render::Rect box_{};
};

}  // namespace

std::unique_ptr<GameWindow> left_panel(const WindowEntry& entry) {
    return std::make_unique<LeftPanelWindow>(entry, entry.event == kEventTrains);
}

}  // namespace oa4::app::factory
