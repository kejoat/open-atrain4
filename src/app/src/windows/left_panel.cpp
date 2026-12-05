// Left panel sub-menus (MENUC1B / MENUC3B / MENUC4B, quick panel MENUQK; ui.md 9). Package G1.
//
// The original draws the panels as pictures with grid hit tables; a click on a cell reports 0x100 + k, the event of
// tool k, which opens the tool window over the (still open) sub-menu. The sub-menus are non-modal windows: their tables
// are polled together with the map screen's, and 0x80 / 0x82 / 0x83 toggle them.
#include <memory>
#include <string>

#include "factories.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/map_layout.hpp"

namespace oa4::app::factory {
namespace {

using ui::HitEntry;
using ui::HitTable;

constexpr std::uint16_t kEventTrains = 0x80;
constexpr std::uint16_t kEventBuild = 0x82;
constexpr std::uint16_t kEventProject = 0x83;
constexpr std::uint16_t kToolFirst = 0x100;
constexpr std::uint16_t kToolLast = 0x11A;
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

// DS:0x3140: cells of 15 / 14 x 17 px, gap 1 (the picture's separator lines), inverted hover.
HitEntry quick_grid(std::int32_t kind, std::int32_t x, std::int32_t width, std::int32_t y, std::int32_t rows) {
    HitEntry e;
    e.kind = kind;
    e.columns = 1;
    e.cell_w = width;
    e.rows = rows;
    e.cell_h = 17;
    e.gap_y = 1;
    e.x0 = x;
    e.y0 = y;
    e.flags = kHoverInvert;
    return e;
}

// 0x80..0x83 buttons of the left panel (DS:0x3102); the lower panel is lengthened on taller canvases.
HitEntry toggle_box(std::uint16_t event, std::int32_t y1, std::int32_t y2) {
    return ui::make_box(ui::kHitAbsolute, event, 2, y1, 15, y2, kHoverInvert);
}

class LeftPanelWindow final : public GameWindow {
public:
    enum class Kind : std::uint8_t { upper, lower, quick };

    LeftPanelWindow(const WindowEntry& entry, Kind kind)
        : entry_(&entry), kind_(kind), lower_event_(entry.event == kEventProject ? kEventProject : kEventBuild) {}

    Step open(WindowContext& ctx) override {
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
        if (kind_ == Kind::upper && code == kEventTrains) {
            return Step::close;
        }
        if (kind_ == Kind::lower && (code == kEventBuild || code == kEventProject)) {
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
        // Back to the closed look: the A pictures (the quick panel hands both halves back).
        layout_ = layout(ctx);
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        if (kind_ != Kind::lower) {
            draw(desk, "MENUC1A.256", {.at = layout_.upper_panel});
        }
        if (kind_ != Kind::upper) {
            draw(desk, lower_event_ == kEventProject ? "MENUC4A.256" : "MENUC3A.256", layout_.lower_panel);
        }
        desk.hover().resume(desk.canvas(), hovered);
        GameWindow::close(ctx);
    }

    [[nodiscard]] bool modal() const noexcept override { return false; }
    [[nodiscard]] bool shrinks_map_view() const noexcept override { return kind_ != Kind::quick; }

private:
    static ui::MapScreenLayout layout(WindowContext& ctx) {
        return ui::compute_map_screen_layout(ctx.desktop().canvas().framebuffer().size(), ctx.satellite_stage());
    }

    static void draw(ui::Desktop& desk, const char* name, const ui::Extension& ext) {
        const formats::IndexedImage* image =
            desk.resources().pictures != nullptr ? desk.resources().pictures->picture(name) : nullptr;
        if (image == nullptr) {
            OA4_LOG_ERROR("app", "left panel: picture {} is not available", name);
            return;
        }
        ui::draw_picture_extended(desk.canvas(), *image, ext);
    }

    void paint(WindowContext& ctx) const {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        switch (kind_) {
            case Kind::upper:
                draw(desk, "MENUC1B.256", {.at = layout_.upper_panel});
                break;
            case Kind::lower:
                draw(desk, lower_event_ == kEventProject ? "MENUC4B.256" : "MENUC3B.256", layout_.lower_panel);
                break;
            case Kind::quick:
                draw(desk, "MENUQK.256", layout_.quick_panel);
                break;
        }
        desk.hover().resume(desk.canvas(), hovered);
    }

    void build_tables(WindowContext& ctx) {
        close_fmt_windows(ctx);  // no A4.FMT window here: this only drops the tables of a previous variant
        HitTable table;
        const std::int32_t lower_bottom = ui::kLowerPanelY + ui::kPanelHeight + layout_.lower_panel.extra.h - 1;
        switch (kind_) {
            case Kind::upper:
                table.push_back(toggle_box(kEventTrains, 16, 230));
                table.push_back(tool_grid(10, 26, 10, 1));
                break;
            case Kind::lower:
                table.push_back(toggle_box(kEventBuild, 232, 335));
                table.push_back(toggle_box(kEventProject, 337, lower_bottom));
                if (lower_event_ == kEventBuild) {
                    table.push_back(tool_grid(20, 249, 10, 1));
                } else {
                    table.push_back(tool_grid(30, 249, 5, 3));
                    table.push_back(tool_grid(35, 376, 2, 3));
                }
                break;
            case Kind::quick:
                table.push_back(quick_grid(10, 1, 15, 73, 5));
                table.push_back(quick_grid(15, 16, 14, 77, 5));
                table.push_back(quick_grid(20, 1, 15, 178, 10));
                table.push_back(quick_grid(30, 16, 14, 183, 7));
                break;
        }
        table.push_back(HitEntry{});
        add_hit_table(std::move(table));
    }

    const WindowEntry* entry_;
    Kind kind_;
    std::uint16_t lower_event_;
    ui::MapScreenLayout layout_{};
};

}  // namespace

std::unique_ptr<GameWindow> left_panel(const WindowEntry& entry) {
    using Kind = LeftPanelWindow::Kind;
    Kind kind = Kind::quick;
    if (entry.event == kEventTrains) {
        kind = Kind::upper;
    } else if (entry.event == kEventBuild || entry.event == kEventProject) {
        kind = Kind::lower;
    }
    return std::make_unique<LeftPanelWindow>(entry, kind);
}

}  // namespace oa4::app::factory
