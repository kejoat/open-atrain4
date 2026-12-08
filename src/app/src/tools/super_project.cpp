// Super Projects HGV / Schwebebahn: tools 25 / 26, A4.FMT windows 55 / 56 at (16, 16) (docs/spec/super-projects.md 4,
// ui.md 16.5; handlers 5051:003c / 5051:0918). The window manager issues super_project_open (news of the HGV window)
// before open(). State 0: the direction buttons 1000 / 1001, the reduced map at (25, 70) with the hover line (XOR
// 0x90) and the pick (line 0xB7 on a redrawn map, then super_project_pick), ANNEHMEN 0x3EA (super_project_start).
// States 1 / 2: the labels GEPLANTE / FERTIGE STRECKE and DERZEIT IN BAU / PROJEKT FERTIG; input is ignored.
//
// Remake extras (SP.4, docs/design/super-project.md 4; off in the vanilla reference, then nothing below them runs):
//  - ghost preview (Optionen BAUVORSCHAU, P2): in state 0 the stored pick keeps its full ghost until ACCEPT or cancel
//    (#80) and the hovered line is drawn beside it at a quarter strength (in full while no pick is stored), each on the
//    main map as it stands once finished (#32: project_finished_line on a copy of the network - elevated track,
//    guideway, supports, both portals), semi-transparent; refused picks red with the reason, cells that fail the level
//    rule red and cells where the build step would wait amber (both keep what stands there);
//  - pick on the main map (Optionen PROJEKT AUF KARTE): a cell of the main map outside the window picks the one line
//    through it (pick_through_cell; the cell on the plane of level 4), a click issues the same super_project_pick as
//    the reduced map, R turns the direction; while the cursor hovers a pickable main-map cell the window's own
//    KOSTENSCHAETZUNG lines and total show that pick's estimate (the dialog's number fields, fix option included);
//  - build over (Optionen PROJEKT ÜBERBAUEN, rule-changing, super-projects.md 12): pick and ACCEPT carry build_over,
//    a panel below the window shows the buy-out of the line's buildings, its land (#42) and the total with both (the
//    window's own figures stay the original's), and the ghost shows the line as after ACCEPT bought them.
#include "oa4/sim/transport/super_project.hpp"

#include <cctype>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../windows/factories.hpp"
#include "ghost.hpp"
#include "oa4/app/keymap.hpp"
#include "oa4/app/session.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/satellite.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/ui/input.hpp"
#include "oa4/ui/number_print.hpp"
#include "oa4/world/game_tables.hpp"
#include "tool_session.hpp"
#include "vehicle_ui.hpp"

namespace oa4::app::factory {
namespace {

namespace tr = sim::transport;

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
// SP.4: the main-map cursor picks on the plane of level 4 (the track level of the usual L = 3). Decided by Claude,
// pending owner review.
constexpr std::int32_t kMapPickLevel = 4;
// sp_build_over: the buy-out panel right below the window, as wide as it, in the state labels' colours; three rows
// (buildings, land, total with both) with the numbers in the cost lines' column. Decided by Claude, pending owner
// review.
constexpr std::int32_t kPanelRows = 3;
constexpr std::int32_t kPanelH = kPanelRows * kNumberPitch + 6;
constexpr std::int32_t kPanelSaveId = 0x5350;  // background of the panel ("SP")

// A line of the dialog: direction flag and pick point P.
struct LinePick {
    int flag = 0;
    tr::Cell p{};
    friend bool operator==(const LinePick&, const LinePick&) = default;
};

class SuperProjectWindow final : public GameWindow {
public:
    explicit SuperProjectWindow(const WindowEntry& entry) : entry_(&entry), project_(entry.fmt_id == 56 ? 1 : 0) {}

    // Better menus (#143): the window may stand beside the left menu, which then stays clickable.
    [[nodiscard]] bool passes_menu_clicks() const noexcept override { return dx_ > 0; }

    Step open(WindowContext& ctx) override {
        if (ctx.game_state() == nullptr) {
            OA4_LOG_WARN("app", "window '{}': no game running", entry_->name);
            return Step::close;
        }
        const sim::SuperProject& r = record(ctx);
        OA4_LOG_SCOPE("SuperProjectWindow::open", "project={} state={} flag={} L={} P=({}, {}) H=({}, {})", project_,
                      r.state, r.flag, r.level, r.px, r.py, r.hx, r.hy);
        try {
            // The buy-out panel below the window counts to its height.
            render::Size size = tools::fmt_window_size(ctx, static_cast<std::uint32_t>(entry_->fmt_id));
            if (ctx.super_project_build_over() && r.state == 0) {
                size.h += kPanelH;
            }
            const render::Point at = tools::window_origin(ctx, size);
            dx_ = at.x - tools::kToolWindowAt.x;
            drawn_ = draw_fmt(ctx, static_cast<std::uint32_t>(entry_->fmt_id), at);
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "window '{}' (A4.FMT {}) cannot be drawn: {}", entry_->name, entry_->fmt_id, e.what());
            return Step::close;
        }
        if (ctx.super_project_build_over() && r.state == 0) {
            open_panel(ctx);
        }
        draw_content(ctx);
        draw_map_and_pick(ctx, 2 * r.px, r.py);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        if (record(ctx).state != 0) {
            return Step::keep;  // the handler ignores all input in states 1 and 2
        }
        // SP.4 extra: R turns the direction like the other direction button.
        const auto turn = static_cast<std::uint16_t>(key_char(KeyAction::super_project_turn));
        const bool rotate =
            ctx.super_project_map() && (code == turn || code == static_cast<std::uint16_t>(std::toupper(turn)));
        if (code == kDirLeft || code == kDirRight || rotate) {
            const int flag = rotate ? 1 - record(ctx).flag : code - kDirLeft;
            const sim::cmd::Result r = ctx.issue(sim::cmd::SuperProjectPick{
                .project = project_, .flag = flag, .x = -1, .y = 0, .build_over = over(ctx)});
            if (r.ok()) {
                mark_direction(ctx);
            }
        } else if (code == kAccept) {
            const sim::cmd::Result r =
                ctx.issue(sim::cmd::SuperProjectStart{.project = project_, .build_over = over(ctx)});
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
            show_ghosts(ctx, std::nullopt, std::nullopt);
            return;
        }
        const int flag = record(ctx).flag;
        const render::Point p = in.position();
        int u = p.x - map_at().x;
        int w = p.y - map_at().y;
        std::optional<tr::ReducedLine> line = tr::reduced_line(flag, u, w);
        bool on_map = false;
        if (!line) {
            // SP.4 extra: the line through the main-map cell under the mouse, as if its start was hovered.
            if (const std::optional<tr::Cell> pick = map_pick(ctx, p)) {
                u = 2 * pick->x;
                w = pick->y;
                line = tr::reduced_line(flag, u, w);
                on_map = line.has_value();
            }
        }
        if (!line) {
            erase_hover(ctx);
            show_estimate(ctx, std::nullopt);
            show_ghosts(ctx, stored_pick(ctx), std::nullopt);
            return;
        }
        const tr::Cell pick{.x = line->sx / 2, .y = line->sy};
        if (click) {
            erase_hover(ctx);
            draw_map_and_pick(ctx, u, w);
            const sim::cmd::Result r = ctx.issue(sim::cmd::SuperProjectPick{
                .project = project_, .flag = flag, .x = pick.x, .y = pick.y, .build_over = over(ctx)});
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
        const LinePick hovered{.flag = flag, .p = pick};
        show_estimate(ctx, on_map ? std::optional<LinePick>{hovered} : std::nullopt);
        show_ghosts(ctx, stored_pick(ctx), hovered);
    }

    void close(WindowContext& ctx) override {
        erase_hover(ctx);
        show_ghosts(ctx, std::nullopt, std::nullopt);
        if (!panel_.empty()) {
            ui::Desktop& desk = ctx.desktop();
            const ui::CursorPause pause(desk);
            desk.stack().restore(desk.canvas(), kPanelSaveId, panel_.x, panel_.y);
            panel_ = {};
        }
        close_fmt_windows(ctx);
    }

private:
    // Window-relative positions of the original (window at (16, 16)) moved by the window's shift.
    [[nodiscard]] render::Point map_at() const noexcept { return {kMapAt.x + dx_, kMapAt.y}; }

    [[nodiscard]] const sim::SuperProject& record(WindowContext& ctx) const {
        return ctx.game_state()->super_projects[static_cast<std::size_t>(project_)];
    }

    // The build_over field of the commands: the Optionen extra PROJEKT ÜBERBAUEN.
    [[nodiscard]] static std::int32_t over(WindowContext& ctx) { return ctx.super_project_build_over() ? 1 : 0; }

    // sp_build_over: the buy-out of the line of `pick` on the current map (nullopt with the extra off or without the
    // city model).
    [[nodiscard]] static std::optional<sim::city::LineBuyOut> buy_out(WindowContext& ctx, const LinePick& pick) {
        const sim::city::City* city = ctx.city_model();
        if (!ctx.super_project_build_over() || city == nullptr || ctx.game_state() == nullptr) {
            return std::nullopt;
        }
        return sim::city::project_line_buy_out(*city, *ctx.game_state(), pick.flag, pick.p.x, pick.p.y);
    }

    // The window and the buy-out panel: what the ghost must not paint over.
    [[nodiscard]] render::Rect covered() const {
        render::Rect r = drawn_.rect;
        if (!panel_.empty()) {
            r.h = panel_.y + panel_.h - r.y;
        }
        return r;
    }

    // The panel below the window (background saved; restored by close()).
    void open_panel(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        panel_ = {drawn_.rect.x, drawn_.rect.y + drawn_.rect.h, drawn_.rect.w, kPanelH};
        if (!desk.stack().save(desk.canvas(), kPanelSaveId, panel_.x, panel_.y, panel_.w, panel_.h)) {
            OA4_LOG_WARN("app", "super project {}: buy-out panel at ({}, {}) not drawn (background not saved)",
                         project_, panel_.x, panel_.y);
            panel_ = {};
        }
    }

    // The panel's rows of `pick` (the stored valid pick or the hovered estimate; 0 without one): ABLÖSE (its
    // buildings), GRUNDSTÜCKE (its land, #42) and MIT ABLÖSE (the window's total plus both: what ACCEPT books; a sum
    // ACCEPT refuses, issue #79, shows as it is).
    void draw_panel(WindowContext& ctx, std::int32_t total, bool wide, std::optional<LinePick> pick) const {
        const sim::SuperProject& r = record(ctx);
        const ui::FmtFonts& fonts = ctx.desktop().resources().fonts;
        if (panel_.empty() || r.state != 0 || fonts.asc16l == nullptr) {
            return;  // after ACCEPT the panel keeps what was booked
        }
        sim::city::LineBuyOut buy;
        if (pick) {
            if (auto b = buy_out(ctx, *pick)) {
                buy = std::move(*b);
            }
        }
        const std::int32_t with =
            tr::project_charge(total, wide, !buy.empty(), buy.total).value_or(sim::wrap_add(total, buy.total));
        ui::Canvas& c = ctx.desktop().canvas();
        c.rect(panel_.x, panel_.y, panel_.x + panel_.w - 1, panel_.y + panel_.h - 1, kLabelFill, ui::DrawMode::box);
        c.rect(panel_.x, panel_.y, panel_.x + panel_.w - 1, panel_.y + panel_.h - 1, kLabelFrame,
               ui::DrawMode::outline);
        const std::int32_t y0 = panel_.y + 4;
        ui::draw_text16(c, *fonts.asc16l, tools::ui_text(ctx, entry_->fmt_id, "ABLÖSE", "BUY-OUT"), panel_.x + 8,
                        y0 + 2, ui::colour::black);
        ui::draw_text16(c, *fonts.asc16l, tools::ui_text(ctx, entry_->fmt_id, "GRUNDSTÜCKE", "LAND"), panel_.x + 8,
                        y0 + kNumberPitch + 2, ui::colour::black);
        ui::draw_text16(c, *fonts.asc16l, tools::ui_text(ctx, entry_->fmt_id, "MIT ABLÖSE", "WITH BUY-OUT"),
                        panel_.x + 8, y0 + 2 * kNumberPitch + 2, ui::colour::black);
        ui::draw_number(c, *fonts.asc16l, buy.buildings, kNumberX + dx_, y0, kNumberCells,
                        ui::number_format::grey_signed);
        ui::draw_number(c, *fonts.asc16l, buy.land.price, kNumberX + dx_, y0 + kNumberPitch, kNumberCells,
                        ui::number_format::grey_signed);
        ui::draw_number(c, *fonts.asc16l, with, kNumberX + dx_, y0 + 2 * kNumberPitch, kNumberCells,
                        ui::number_format::grey_signed);
    }

    // SP.4: the pick of the line through the main-map cell under `p` (outside this window and its panel); nullopt with
    // the extra off.
    [[nodiscard]] std::optional<tr::Cell> map_pick(WindowContext& ctx, render::Point p) const {
        if (!ctx.super_project_map() || covered().contains(p)) {
            return std::nullopt;
        }
        const tr::Network* net = ctx.network();
        const std::optional<render::Point> cell = tools::map_cell_at(ctx, p, kMapPickLevel);
        if (net == nullptr || !cell) {
            return std::nullopt;
        }
        return tr::pick_through_cell(net->tables, record(ctx).flag, cell->x, cell->y);
    }

    // The pick the words hold (a valid one: L > 0), shown while no line is hovered.
    [[nodiscard]] std::optional<LinePick> stored_pick(WindowContext& ctx) const {
        const sim::SuperProject& r = record(ctx);
        if (r.level <= 0) {
            return std::nullopt;
        }
        return LinePick{.flag = r.flag, .p = {.x = r.px, .y = r.py}};
    }

    // SP.4: while the cursor hovers a pickable main-map cell the dialog's cost lines and total show the estimate of
    // that pick (lines x multiplier, total of the i16 sum; fix.construction.super_project_cost reads them wide), as
    // they would after super_project_pick. Off the map, or for a pick the level rule refuses (the ghost gives the
    // reason), they show the chosen pick's values again. ANNEHMEN and the clicked pick use the record only. With
    // PROJEKT ÜBERBAUEN the level rule reads the line without the buildings the extra would buy (like the pick
    // command) and the buy-out panel shows that pick's buy-out and the estimate's total with it.
    void show_estimate(WindowContext& ctx, std::optional<LinePick> pick) {
        const tr::Network* net = ctx.network();
        if (pick && net != nullptr) {
            const tr::Cell s = tr::start_of(pick->p.x, pick->p.y);
            const std::optional<sim::city::LineBuyOut> buy = buy_out(ctx, *pick);
            std::optional<tr::Network> cleared;
            if (buy && !buy->replaced.empty()) {
                cleared.emplace(*net);
                sim::city::clear_bought(cleared->map, buy->replaced);
            }
            if (tr::project_level(cleared ? *cleared : *net, pick->flag, s.x, s.y) < 0) {
                pick.reset();
            }
        } else {
            pick.reset();
        }
        if (pick == estimate_) {
            return;
        }
        estimate_ = pick;
        if (!pick) {
            draw_content(ctx);
            return;
        }
        sim::SuperProject shown = record(ctx);
        shown.lines = tr::project_cost(project_, tr::project_survey(*net, pick->flag, pick->p.x, pick->p.y),
                                       net->rules.fix.super_project_cost)
                          .lines;
        draw_numbers(ctx, shown, pick);
        OA4_LOG_TRACE("app", "super project {}: estimate for P ({}, {}) flag {}", project_, pick->p.x, pick->p.y,
                      pick->flag);
    }

    // SP.4 / P2 / #80: the ghosts on the main map. The chosen pick (the record's) keeps its full ghost until ACCEPT or
    // cancel; the hovered line is drawn beside it at a quarter strength (a line equal to the chosen one adds nothing).
    // Without a chosen pick the hover is drawn in full as before. Nothing runs while the option is off.
    void show_ghosts(WindowContext& ctx, std::optional<LinePick> chosen, std::optional<LinePick> hovered) {
        if (!ctx.ghost_preview()) {
            return;
        }
        if (hovered == chosen) {
            hovered.reset();
        }
        if (chosen == chosen_pick_ && hovered == ghost_pick_) {
            return;
        }
        const ui::CursorPause pause(ctx.desktop());
        // Stacked pictures come off in reverse order of painting: the hover first.
        hover_ghost_.lift_picture(ctx);
        const bool chosen_changed = chosen != chosen_pick_;
        if (chosen_changed) {
            ghost_.lift_picture(ctx);
            ghost_.set(chosen ? plan_ghost(ctx, *chosen, false) : std::nullopt);
            chosen_pick_ = chosen;
        }
        if (hovered != ghost_pick_ || chosen_changed) {  // its strength depends on whether a pick is chosen
            hover_ghost_.set(hovered ? plan_ghost(ctx, *hovered, chosen.has_value()) : std::nullopt);
            ghost_pick_ = hovered;
        }
        ghost_.paint_picture(ctx);
        hover_ghost_.paint_picture(ctx);
    }

    // The finished line from the copy of the network (#32); the validity of the pick command (the reason of a refusal)
    // and the per-cell preview (red: the level rule fails there, amber: the step would wait).
    [[nodiscard]] std::optional<tools::GhostPlan> plan_ghost(WindowContext& ctx, const LinePick& pick,
                                                             bool faint) const {
        const tr::Network* net = ctx.network();
        tools::GhostPlan plan;
        plan.clip = tools::map_view_rect(ctx);
        plan.exclude = covered();
        if (net == nullptr || plan.clip.empty()) {
            return std::nullopt;
        }
        const sim::cmd::Result check = ctx.check(sim::cmd::SuperProjectPick{
            .project = project_, .flag = pick.flag, .x = pick.p.x, .y = pick.p.y, .build_over = over(ctx)});
        // sp_build_over: the line as it is after ACCEPT bought and removed the buildings (preview and replay; like the
        // level rule without the land of #42) and, in the picture, the bought land too.
        const std::optional<sim::city::LineBuyOut> buy = buy_out(ctx, pick);
        std::optional<tr::Network> cleared;
        if (buy && !buy->replaced.empty()) {
            cleared.emplace(*net);
            sim::city::clear_bought(cleared->map, buy->replaced);
        }
        const tr::PickPreview pv =
            tr::project_preview(cleared ? *cleared : *net, project_, pick.flag, pick.p.x, pick.p.y);
        const int level = pv.cell_level;
        if (std::optional<MapPreview> pic = ctx.preview_network(
                [&](tr::Network& copy) {
                    if (buy) {
                        sim::city::apply_buy_out(copy.map, *buy);
                    }
                    // Modern (#142): the lanes of the port ships get no pillars, as in the build tick.
                    const sim::GameState* gs = ctx.game_state();
                    (void)tr::project_finished_line(copy, project_, pick.flag, pick.p.x, pick.p.y, level,
                                                    gs != nullptr ? &gs->ships : nullptr);
                },
                plan.clip)) {
            plan.preview = std::move(*pic);
        }
        plan.style = !check.ok() ? tools::GhostStyle::place_refused
                                 : (faint ? tools::GhostStyle::place_faint : tools::GhostStyle::place);
        std::vector<render::Point> red;
        std::vector<render::Point> amber;
        for (const tr::PreviewCell& c : pv.cells) {
            if (c.blocked_l || c.blocked_l1) {
                red.push_back({c.x, c.y});
            } else if (c.stall) {
                amber.push_back({c.x, c.y});
            }
        }
        plan.tint = tools::map_cell_pixels(ctx, red, level + 1, true, plan.clip);
        plan.warn = tools::map_cell_pixels(ctx, amber, level + 1, true, plan.clip);
        // No reason text on hover: the original shows its message only on the click (build -> show_message).
        OA4_LOG_TRACE("app", "super project {}: ghost flag {} P ({}, {}) L {} -> {}, {} red / {} amber cells", project_,
                      pick.flag, pick.p.x, pick.p.y, pv.level, sim::cmd::reason_name(check.reason), red.size(),
                      amber.size());
        return plan;
    }

    static void show_message(WindowContext& ctx, const sim::cmd::Result& r) {
        if (r.message_a != 0 || r.message_b != 0) {
            ctx.message(r.message_a, r.message_b);
        }
    }

    // A 45 degree line of the reduced map in screen pixels: from the start down one row per pixel.
    template <class F>
    void for_line(const tr::ReducedLine& l, F&& f) const {
        const int step = l.ex >= l.sx ? 1 : -1;
        for (int k = 0; k <= l.ey - l.sy; ++k) {
            f(render::Point{map_at().x + l.sx + step * k, map_at().y + l.sy + k});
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
        if (tables != nullptr && ctx.session() != nullptr) {
            try {
                const render::SatelliteMap sat(tables->satellite);
                sat.draw_route_map(fb, ctx.session()->map_data(), map_at());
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
        box.x += dx_;
        ui::Canvas& c = ctx.desktop().canvas();
        c.rect(box.x, box.y, box.x + box.w - 1, box.y + box.h - 1, kLabelFill, ui::DrawMode::box);
        c.rect(box.x, box.y, box.x + box.w - 1, box.y + box.h - 1, kLabelFrame, ui::DrawMode::outline);
        const ui::FmtFonts& fonts = ctx.desktop().resources().fonts;
        if (fonts.asc16l != nullptr) {
            const auto x = static_cast<std::int32_t>((32 - static_cast<std::int32_t>(text.size())) * 4 + 24 + dx_);
            ui::draw_text16(c, *fonts.asc16l, text, x, box.y + 2 + 2, ui::colour::black);
        }
    }

    // 5051:03d8 / 0bbc: state labels or the direction mark, then the five lines (line x multiplier) and the total.
    void draw_content(WindowContext& ctx) {
        estimate_.reset();
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const sim::SuperProject& r = record(ctx);
        if (r.state == 1 || r.state == 2) {
            const bool done = r.state == 2;
            label(ctx, kLabelTop,
                  done ? tools::ui_text(ctx, entry_->fmt_id, "FERTIGE STRECKE", "FINISHED ROUTE")
                       : tools::ui_text(ctx, entry_->fmt_id, "GEPLANTE STRECKE", "PLANNED ROUTE"));
            label(ctx, kLabelBottom,
                  done ? tools::ui_text(ctx, entry_->fmt_id, "PROJEKT FERTIG", "PROJECT COMPLETE")
                       : tools::ui_text(ctx, entry_->fmt_id, "DERZEIT IN BAU", "UNDER CONSTRUCTION"));
        } else {
            mark_direction(ctx);
        }
        draw_numbers(ctx, r, stored_pick(ctx));
    }

    // The five lines (line x multiplier) and the total of `r`; the buy-out panel with the buy-out of `buy_pick`.
    void draw_numbers(WindowContext& ctx, const sim::SuperProject& r, std::optional<LinePick> buy_pick) const {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const ui::FmtFonts& fonts = desk.resources().fonts;
        if (fonts.asc16l == nullptr) {
            OA4_LOG_ERROR("app", "super project window: ASC16L missing, cost lines not drawn");
            return;
        }
        // fix.construction.super_project_cost: the lines are u16 and the total is their 32-bit sum (no wrap).
        const tr::Network* net = ctx.network();
        const bool wide = net != nullptr && net->rules.fix.super_project_cost;
        const sim::Currency currency =
            net != nullptr ? sim::currency_rules(net->rules.params.currency).id : sim::Currency::dm;
        const std::int32_t mul = tr::project_multiplier(project_, currency);
        for (std::size_t k = 0; k < r.lines.size(); ++k) {
            ui::draw_number(desk.canvas(), *fonts.asc16l, tr::project_line_value(r.lines[k], wide) * mul,
                            kNumberX + dx_, kNumberY + kNumberPitch * static_cast<std::int32_t>(k), kNumberCells,
                            ui::number_format::grey_signed);
        }
        const std::int32_t total = tr::project_total(project_, r, wide, currency);
        ui::draw_number(desk.canvas(), *fonts.asc16l, total, kNumberX + dx_, kTotalY, kNumberCells,
                        ui::number_format::grey_signed);
        draw_panel(ctx, total, wide, buy_pick);
    }

    const WindowEntry* entry_;
    int project_;
    ui::DrawnWindow drawn_{};
    std::int32_t dx_ = 0;  // shift of the window beside the left menu (#143)
    std::optional<tr::ReducedLine> hover_;
    bool was_down_ = true;                 // the click that opened the window does not pick
    tools::GhostOverlay ghost_;            // the chosen pick's ghost (#80)
    tools::GhostOverlay hover_ghost_;      // the hovered line's ghost
    std::optional<LinePick> chosen_pick_;  // the line ghost_ shows
    std::optional<LinePick> ghost_pick_;   // the line hover_ghost_ shows
    render::Rect panel_{};                 // sp_build_over: the buy-out panel below the window (empty: none)
    std::optional<LinePick> estimate_;     // the pick whose estimate the cost lines show (SP.4); none: the record's
};

}  // namespace

std::unique_ptr<GameWindow> super_project(const WindowEntry& entry) {
    return std::make_unique<SuperProjectWindow>(entry);
}

}  // namespace oa4::app::factory
