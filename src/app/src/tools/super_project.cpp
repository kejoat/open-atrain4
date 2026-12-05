// Super Projects HGV / Schwebebahn: tools 25 / 26, A4.FMT windows 55 / 56 at (16, 16) (docs/spec/super-projects.md 4,
// ui.md 16.5; handlers 5051:003c / 5051:0918). The window manager issues super_project_open (news of the HGV window)
// before open(). State 0: the direction buttons 1000 / 1001, the reduced map at (25, 70) with the hover line (XOR
// 0x90) and the pick (line 0xB7 on a redrawn map, then super_project_pick), ANNEHMEN 0x3EA (super_project_start).
// States 1 / 2: the labels GEPLANTE / FERTIGE STRECKE and DERZEIT IN BAU / PROJEKT FERTIG; input is ignored.
#include "oa4/sim/transport/super_project.hpp"

#include <exception>
#include <memory>
#include <optional>
#include <string>

#include "../windows/factories.hpp"
#include "oa4/app/session.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/satellite.hpp"
#include "oa4/ui/input.hpp"
#include "oa4/ui/number_print.hpp"
#include "oa4/world/game_tables.hpp"
#include "vehicle_ui.hpp"

namespace oa4::app::factory {
namespace {

namespace tr = sim::transport;

constexpr render::Point kWindowAt{16, 16};
constexpr render::Point kMapAt{tr::kReducedMapX, tr::kReducedMapY};
constexpr std::uint16_t kDirLeft = 1000;  // flag 0, d = 3
constexpr std::uint16_t kDirRight = 1001;
constexpr std::uint16_t kAccept = 0x3EA;
constexpr std::uint8_t kHoverXor = 0x90;  // 2965:3c49 mode 8 (hypothesis: XOR with the colour)
constexpr std::uint8_t kPickColour = 0xB7;
// Cost lines (5051:03d8): number_print 28ad:00a0 with the last cell at x 264, 13 cells, rows 219 + 19 k; total at 315.
constexpr std::int32_t kNumberX = 264;
constexpr std::int32_t kNumberY = 219;
constexpr std::int32_t kNumberPitch = 19;
constexpr std::int32_t kTotalY = 315;
constexpr std::int32_t kNumberCells = 13;
// State labels (5051:0580): boxes (24, 49)-(279, 68) and (24, 331)-(279, 350), fill 0xBF, frame 0x0B, the text centred
// at x = (32 - length) x 4 + 24 on y 51 / 333.
constexpr render::Rect kLabelTop{24, 49, 256, 20};
constexpr render::Rect kLabelBottom{24, 331, 256, 20};
constexpr std::uint8_t kLabelFill = 0xBF;
constexpr std::uint8_t kLabelFrame = 0x0B;

class SuperProjectWindow final : public GameWindow {
public:
    explicit SuperProjectWindow(const WindowEntry& entry) : entry_(&entry), project_(entry.fmt_id == 56 ? 1 : 0) {}

    Step open(WindowContext& ctx) override {
        if (ctx.session() == nullptr) {
            OA4_LOG_WARN("app", "window '{}': no game running", entry_->name);
            return Step::close;
        }
        const sim::SuperProject& r = record(ctx);
        OA4_LOG_SCOPE("SuperProjectWindow::open", "project={} state={} flag={} L={} P=({}, {}) H=({}, {})", project_,
                      r.state, r.flag, r.level, r.px, r.py, r.hx, r.hy);
        try {
            drawn_ = draw_fmt(ctx, static_cast<std::uint32_t>(entry_->fmt_id), kWindowAt);
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "window '{}' (A4.FMT {}) cannot be drawn: {}", entry_->name, entry_->fmt_id, e.what());
            return Step::close;
        }
        draw_content(ctx);
        draw_map_and_pick(ctx, 2 * r.px, r.py);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        if (record(ctx).state != 0) {
            return Step::keep;  // the handler ignores all input in states 1 and 2
        }
        if (code == kDirLeft || code == kDirRight) {
            const sim::cmd::Result r =
                ctx.issue(sim::cmd::SuperProjectPick{.project = project_, .flag = code - kDirLeft, .x = -1, .y = 0});
            if (r.ok()) {
                mark_direction(ctx);
            }
        } else if (code == kAccept) {
            const sim::cmd::Result r = ctx.issue(sim::cmd::SuperProjectStart{.project = project_});
            OA4_LOG_INFO("app", "super project {}: ACCEPT -> {} (amount {})", project_, sim::cmd::reason_name(r.reason),
                         r.amount);
            show_message(ctx, r);
            if (r.ok()) {
                draw_content(ctx);
            }
        }
        return Step::keep;
    }

    void on_poll(WindowContext& ctx) override {
        const ui::InputRouter& in = ctx.desktop().input();
        const bool down = in.left_down() || in.left_pressed_pending();
        const bool click = down && !was_down_;
        was_down_ = down;
        if (record(ctx).state != 0) {
            return;
        }
        const render::Point p = in.position();
        const int u = p.x - kMapAt.x;
        const int w = p.y - kMapAt.y;
        const std::optional<tr::ReducedLine> line = tr::reduced_line(record(ctx).flag, u, w);
        if (!line) {
            erase_hover(ctx);
            return;
        }
        if (click) {
            erase_hover(ctx);
            const tr::Cell pick{.x = line->sx / 2, .y = line->sy};
            draw_map_and_pick(ctx, u, w);
            const sim::cmd::Result r = ctx.issue(
                sim::cmd::SuperProjectPick{.project = project_, .flag = record(ctx).flag, .x = pick.x, .y = pick.y});
            OA4_LOG_INFO("app", "super project {}: pick P ({}, {}) -> {} (total {})", project_, pick.x, pick.y,
                         sim::cmd::reason_name(r.reason), r.amount);
            show_message(ctx, r);
            if (r.ok()) {
                draw_content(ctx);
            }
            return;
        }
        if (!hover_ || hover_->sx != line->sx || hover_->sy != line->sy) {
            erase_hover(ctx);
            hover_ = *line;
            xor_line(ctx, *hover_);
        }
    }

    void close(WindowContext& ctx) override {
        erase_hover(ctx);
        close_fmt_windows(ctx);
    }

private:
    [[nodiscard]] const sim::SuperProject& record(WindowContext& ctx) const {
        return ctx.session()->state().super_projects[static_cast<std::size_t>(project_)];
    }

    static void show_message(WindowContext& ctx, const sim::cmd::Result& r) {
        if (r.message_a != 0 || r.message_b != 0) {
            ctx.message(r.message_a, r.message_b);
        }
    }

    // A 45 degree line of the reduced map in screen pixels: from the start down one row per pixel.
    template <class F>
    static void for_line(const tr::ReducedLine& l, F&& f) {
        const int step = l.ex >= l.sx ? 1 : -1;
        for (int k = 0; k <= l.ey - l.sy; ++k) {
            f(render::Point{kMapAt.x + l.sx + step * k, kMapAt.y + l.sy + k});
        }
    }

    void xor_line(WindowContext& ctx, const tr::ReducedLine& l) const {
        const ui::CursorPause pause(ctx.desktop());
        render::Framebuffer8& fb = ctx.desktop().canvas().framebuffer();
        for_line(l, [&fb](render::Point p) { fb.put(p, static_cast<std::uint8_t>(fb.at(p) ^ kHoverXor)); });
    }

    void erase_hover(WindowContext& ctx) {
        if (hover_) {
            xor_line(ctx, *hover_);
            hover_.reset();
        }
    }

    // 06e8 with a click (or the opening's redraw): the whole reduced map again, then the line through (u, w) in 0xB7.
    void draw_map_and_pick(WindowContext& ctx, int u, int w) const {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        render::Framebuffer8& fb = desk.canvas().framebuffer();
        const world::GameTables* tables = ctx.game_tables();
        if (tables != nullptr) {
            try {
                const render::SatelliteMap sat(tables->satellite);
                sat.draw_route_map(fb, ctx.session()->map_data(), kMapAt);
            } catch (const std::exception& e) {
                OA4_LOG_WARN("app", "super project: reduced map not drawn ({})", e.what());
            }
        }
        if (const auto l = tr::reduced_line(record(ctx).flag, u, w)) {
            for_line(*l, [&fb](render::Point p) { fb.put(p, kPickColour); });
        }
    }

    void mark_direction(WindowContext& ctx) const {
        const int flag = record(ctx).flag;
        for (const ui::HitEntry& e : drawn_.hits) {
            if (e.id == kDirLeft || e.id == kDirRight) {
                tools::mark_box(ctx, {e.x1, e.y1, e.x2 - e.x1 + 1, e.y2 - e.y1 + 1}, false);
                if (e.id == kDirLeft + flag) {
                    tools::mark_box(ctx, {e.x1, e.y1, e.x2 - e.x1 + 1, e.y2 - e.y1 + 1}, true);
                }
            }
        }
    }

    void label(WindowContext& ctx, render::Rect box, const std::string& text) const {
        ui::Canvas& c = ctx.desktop().canvas();
        c.rect(box.x, box.y, box.x + box.w - 1, box.y + box.h - 1, kLabelFill, ui::DrawMode::box);
        c.rect(box.x, box.y, box.x + box.w - 1, box.y + box.h - 1, kLabelFrame, ui::DrawMode::outline);
        const ui::FmtFonts& fonts = ctx.desktop().resources().fonts;
        if (fonts.asc16l != nullptr) {
            const auto x = static_cast<std::int32_t>((32 - static_cast<std::int32_t>(text.size())) * 4 + 24);
            ui::draw_text16(c, *fonts.asc16l, text, x, box.y + 2 + 2, ui::colour::black);
        }
    }

    // 5051:03d8 / 0bbc: state labels or the direction mark, then the five lines (line x multiplier) and the total.
    void draw_content(WindowContext& ctx) const {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const sim::SuperProject& r = record(ctx);
        if (r.state == 1 || r.state == 2) {
            const bool done = r.state == 2;
            label(ctx, kLabelTop,
                  done ? tools::ui_text(ctx, "FERTIGE STRECKE", "FINISHED ROUTE")
                       : tools::ui_text(ctx, "GEPLANTE STRECKE", "PLANNED ROUTE"));
            label(ctx, kLabelBottom,
                  done ? tools::ui_text(ctx, "PROJEKT FERTIG", "PROJECT COMPLETE")
                       : tools::ui_text(ctx, "DERZEIT IN BAU", "UNDER CONSTRUCTION"));
        } else {
            mark_direction(ctx);
        }
        const ui::FmtFonts& fonts = desk.resources().fonts;
        if (fonts.asc16l == nullptr) {
            OA4_LOG_ERROR("app", "super project window: ASC16L missing, cost lines not drawn");
            return;
        }
        const std::int32_t mul = tr::kProjectMultiplier[static_cast<std::size_t>(project_)];
        for (std::size_t k = 0; k < r.lines.size(); ++k) {
            ui::draw_number(desk.canvas(), *fonts.asc16l, static_cast<std::int32_t>(r.lines[k]) * mul, kNumberX,
                            kNumberY + kNumberPitch * static_cast<std::int32_t>(k), kNumberCells,
                            ui::number_format::grey_signed);
        }
        ui::draw_number(desk.canvas(), *fonts.asc16l, tr::project_total(project_, r), kNumberX, kTotalY, kNumberCells,
                        ui::number_format::grey_signed);
    }

    const WindowEntry* entry_;
    int project_;
    ui::DrawnWindow drawn_{};
    std::optional<tr::ReducedLine> hover_;
    bool was_down_ = true;  // the click that opened the window does not pick
};

}  // namespace

std::unique_ptr<GameWindow> super_project(const WindowEntry& entry) {
    return std::make_unique<SuperProjectWindow>(entry);
}

}  // namespace oa4::app::factory
