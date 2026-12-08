// The tool session (tool_session 2142:000a, ui.md 16.1-16.3), shared by the map tools: see tool_session.hpp.
#include "tool_session.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <exception>
#include <limits>

#include "../windows/factories.hpp"
#include "oa4/app/keymap.hpp"
#include "oa4/app/message_log.hpp"
#include "oa4/app/windows/map_panel.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/fmt_window.hpp"
#include "oa4/ui/number_print.hpp"
#include "oa4/world/map_data.hpp"
#include "vehicle_ui.hpp"

namespace oa4::app::tools {
namespace {

// Neighbour tables DX (DS:0x02A2, even rows then odd rows) and DY (DS:0x02C6), transport.md 3.2.
constexpr std::array<std::array<std::int32_t, 8>, 2> kDx{{{0, -1, -1, -1, 0, 0, 1, 0}, {0, 0, -1, 0, 0, 1, 1, 1}}};
constexpr std::array<std::int32_t, 8> kDy{-2, -1, 0, 1, 2, 1, 0, -1};

// Button marks of 1822:1362.
constexpr std::uint8_t kGrey = ui::colour::grey;  // 0x0B
constexpr std::uint8_t kGreen = 0xCB;
constexpr std::uint8_t kBlack = ui::colour::black;  // 0xBB
// The modifier hint strip under the tool window (#196, #197): background save id ("CH"), 8 px per character.
constexpr std::int32_t kHintSaveId = 0x4348;
constexpr std::int32_t kHintCellW = 8;
constexpr std::int32_t kHintRowH = 16;
constexpr std::uint8_t kWhite = ui::colour::white;  // 0xBF

// 1e54:0c40: the footprint's border is drawn with 2965:3c8f in colour 2, mode 8 (XOR; drawing it again erases it),
// so the outline shows as the palette neighbours of the map pixels (dark on the grey roads, capture tools/19).
constexpr std::uint8_t kOutlineXor = 0x02;
// The drag previews (454e:184a track line, 2282:2b6a land rectangle) draw their lines in colour 0x0F, mode 8.
constexpr std::uint8_t kLineXor = 0x0F;

// Cell centre on one level plane (32 x 16 diamonds, odd rows shifted by half a cell).
std::pair<std::int64_t, std::int64_t> plane_xy(ScreenCell c) noexcept {
    return {static_cast<std::int64_t>(c.x) * 32 + (c.ys & 1) * 16, static_cast<std::int64_t>(c.ys) * 8};
}

// The flat picking plane: only the size of the MH layer is read when a working level is given.
const std::vector<std::uint8_t>& flat_heights() {
    static const std::vector<std::uint8_t> mh(static_cast<std::size_t>(world::kMapCells), 0);
    return mh;
}

// The map cells at level 3 stand for the screen cells: map cell (x, ys + 6) at level 3 lies where screen cell
// (x, ys) is drawn.
constexpr std::int32_t kPlaneLevel = 3;

void line_points(render::Point a, render::Point b, std::vector<render::Point>& out) {
    std::int32_t x = a.x;
    std::int32_t y = a.y;
    const std::int32_t dx = std::abs(b.x - a.x);
    const std::int32_t dy = -std::abs(b.y - a.y);
    const std::int32_t sx = a.x < b.x ? 1 : -1;
    const std::int32_t sy = a.y < b.y ? 1 : -1;
    std::int32_t err = dx + dy;
    for (;;) {
        out.push_back({x, y});
        if (x == b.x && y == b.y) {
            return;
        }
        const std::int32_t e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y += sy;
        }
    }
}

}  // namespace

ScreenCell step(ScreenCell c, int d, int n) noexcept {
    const int dir = ((d % 8) + 8) % 8;
    for (int k = 0; k < n; ++k) {
        c.x += kDx[static_cast<std::size_t>(c.ys & 1)][static_cast<std::size_t>(dir)];
        c.ys += kDy[static_cast<std::size_t>(dir)];
    }
    return c;
}

int drag_sector(ScreenCell start, ScreenCell target, bool axis_only) noexcept {
    if (start == target) {
        return -1;
    }
    const auto [x0, y0] = plane_xy(start);
    const auto [x1, y1] = plane_xy(target);
    const std::int64_t dx = x1 == x0 ? 1 : x1 - x0;  // a vertical line counts as one pixel to the right
    // 100 * rise / run as the original's 32-bit division (truncated toward zero), kept as its low 16 bits: a long
    // vertical drag (over 40 rows) wraps and points the other way (#232).
    const auto ratio = static_cast<std::int16_t>(static_cast<std::uint16_t>((100 * (y0 - y1) / dx) & 0xFFFF));
    if (axis_only) {
        if (dx >= 0) {
            return ratio > 0 ? 7 : 5;
        }
        return ratio > 0 ? 3 : 1;
    }
    constexpr std::int16_t kSteep = 150;  // tan of about 56 degrees, x 100
    constexpr std::int16_t kFlat = 25;    // tan of about 14 degrees, x 100
    if (dx >= 0) {
        return ratio > kSteep ? 0 : ratio > kFlat ? 7 : ratio > -kFlat ? 6 : ratio > -kSteep ? 5 : 4;
    }
    return ratio > kSteep ? 4 : ratio > kFlat ? 3 : ratio > -kFlat ? 2 : ratio > -kSteep ? 1 : 0;
}

namespace {

// 1e54:0684: the screen distance of two cells as max + min / 2 of the pixel offsets; -1 for the same cell.
std::int64_t drag_distance(ScreenCell a, ScreenCell b) noexcept {
    if (a == b) {
        return -1;
    }
    const auto [ax, ay] = plane_xy(a);
    const auto [bx, by] = plane_xy(b);
    const std::int64_t dx = std::abs(bx - ax);
    const std::int64_t dy = std::abs(by - ay);
    return dy >= dx ? dy + dx / 2 : dx + dy / 2;
}

// The remake's line (Modern): the cell of any allowed direction nearest to the target (Euclidean, at least one step),
// so a vertical drag of an axis-only tool still finds a line.
DragLine nearest_line(ScreenCell start, ScreenCell target, bool axis_only) noexcept {
    DragLine best{};
    const auto [tx, ty] = plane_xy(target);
    std::int64_t best_dist = std::numeric_limits<std::int64_t>::max();
    for (int d = 0; d < 8; ++d) {
        if (axis_only && d % 2 == 0) {
            continue;
        }
        ScreenCell c = start;
        for (int k = 1; k <= 127; ++k) {
            c = step(c, d);
            if (c.x < 0 || c.x > 127 || c.ys + 2 * kPlaneLevel < 0 || c.ys + 2 * kPlaneLevel > 127) {
                break;
            }
            const auto [cx, cy] = plane_xy(c);
            const std::int64_t dist = (cx - tx) * (cx - tx) + (cy - ty) * (cy - ty);
            if (dist < best_dist) {
                best_dist = dist;
                best = {.dir = d, .steps = k};
            }
        }
    }
    return best;
}

}  // namespace

DragLine drag_line(ScreenCell start, ScreenCell target, bool axis_only, bool nearest) noexcept {
    if (start == target) {
        return {};
    }
    if (nearest) {
        return nearest_line(start, target, axis_only);
    }
    // 454e:2120: walk from the start (k = 0) along the sector's direction while the distance to the target shrinks;
    // the end is the last cell before it grows again, so it can be the start itself (#232: a vertical drag of an
    // axis-only tool). No map bounds: the distance alone ends the walk.
    const int d = drag_sector(start, target, axis_only);
    constexpr int kMaxWalk = 1024;  // safety only: the distance falls by at least 1 per step from below 0x7FFF
    std::int64_t best = 0x7FFF;
    ScreenCell c = start;
    int k = 0;
    for (; k < kMaxWalk; ++k) {
        const std::int64_t dist = drag_distance(target, c);
        if (dist >= best) {
            break;
        }
        best = dist;
        c = step(c, d);
    }
    return {.dir = d, .steps = std::max(0, k - 1)};
}

std::uint8_t& tool_mode(int k) noexcept {
    static std::array<std::uint8_t, kToolCount> modes{};  // DS:0x1002 + k, 0 = build at the start
    return modes[static_cast<std::size_t>(std::clamp(k, 0, kToolCount - 1))];
}

std::int32_t better_menus_x(std::int32_t menu_right, std::int32_t width, std::int32_t height, render::Size screen,
                            const render::Rect& view) noexcept {
    const std::int32_t x = menu_right + kMenuGap;
    if (x <= kToolWindowAt.x || x + width > screen.w || kToolWindowAt.y + height > screen.h ||
        x + width + kMinMapWidth > view.x + view.w) {
        return kToolWindowAt.x;
    }
    return x;
}

render::Size fmt_window_size(WindowContext& ctx, std::uint32_t id) {
    const formats::A4Fmt* fmt = ctx.desktop().resources().fmt;
    if (fmt == nullptr) {
        return {};
    }
    try {
        const formats::FmtWindow& w = fmt->window(static_cast<std::size_t>(id));
        return {static_cast<std::int32_t>(w.width), static_cast<std::int32_t>(w.height)};
    } catch (const std::exception& e) {
        OA4_LOG_WARN("app", "window {} has no size ({})", id, e.what());
        return {};
    }
}

render::Point window_origin(WindowContext& ctx, render::Size size) {
    if (!ctx.better_menus()) {
        return kToolWindowAt;
    }
    const std::int32_t x = better_menus_x(ctx.menu_right(), size.w, size.h, ctx.desktop().canvas().framebuffer().size(),
                                          ctx.map_view_rect());
    OA4_LOG_DEBUG("app", "better menus: menu edge {}, window {} x {} -> x {}", ctx.menu_right(), size.w, size.h, x);
    return {x, kToolWindowAt.y};
}

render::Size MapToolWindow::window_size(WindowContext& ctx) const {
    return fmt_window_size(ctx, window_id_);
}

MapToolWindow::MapToolWindow(const WindowEntry& entry) noexcept
    : tool_(static_cast<int>(entry.event) - 0x100), window_id_(static_cast<std::uint32_t>(entry.fmt_id)) {}

Step MapToolWindow::open(WindowContext& ctx) {
    OA4_LOG_SCOPE("MapToolWindow::open", "tool={} window={}", tool_, window_id_);
    // Window k + 30 at (16, 16) with absolute hit boxes (16.1 step 3): the hit offset stays (0, 0). With better menus
    // (#114) a window that can move opens right of the left menu, when it fits there.
    dx_ = 0;
    if (placeable() && ctx.better_menus()) {
        dx_ = window_origin(ctx, window_size(ctx)).x - kToolWindowAt.x;
    }
    remove_held_ = ctrl_removes() && ctx.remove_key_held();
    return build_window(ctx) ? Step::keep : Step::close;
}

bool MapToolWindow::build_window(WindowContext& ctx) {
    try {
        window_rect_ = draw_window(ctx).rect;
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("app", "tool {}: A4.FMT window {} not drawn ({}); tool not opened", tool_, window_id_, e.what());
        return false;
    }
    open_hint(ctx);  // before the map's hit boxes: in Modern they leave the strip out (#222)
    if (ctx.map_viewport()) {
        ui::HitTable map;
        for (const render::Rect& r : pick_rects(ctx)) {
            map.push_back(ui::make_box(ui::kHitAbsolute, kMapEvent, r.x, r.y, r.x + r.w - 1, r.y + r.h - 1));
        }
        if (!map.empty()) {
            map.push_back(ui::HitEntry{});
            add_hit_table(std::move(map));
        }
    } else {
        OA4_LOG_WARN("app", "tool {}: no map view; only the window's buttons work", tool_);
    }
    on_window_drawn(ctx);
    draw_state(ctx);
    cursor_ = cell_at(ctx, ctx.desktop().input().position());
    build_over_ = ctx.build_over_held() || ctx.reserve_held();
    show_reservations(ctx);
    update_cursor(ctx, cursor_);
    return true;
}

Step MapToolWindow::on_event(WindowContext& ctx, std::uint16_t code) {
    // #115: R / Shift+R cycle the variants (no key of the original; the ghost follows at once). The poll reports
    // Shift + the key as its upper case.
    const auto next = static_cast<std::uint16_t>(key_char(KeyAction::tool_variant));
    const auto back = static_cast<std::uint16_t>(std::toupper(next));
    if ((code == next || code == back) && ctx.modern_ui()) {
        if (!pressed_ && !button_held_ && cycle_variant(ctx, code == back ? -1 : 1)) {
            OA4_LOG_DEBUG("app", "tool {}: variant cycled {}", tool_, code == back ? -1 : 1);
        }
        return Step::keep;
    }
    const bool level_up = key_code_matches(KeyAction::level_up, code);
    if ((level_up || key_code_matches(KeyAction::level_down, code)) && ctx.modern_ui()) {
        // #198: E / Q one level up / down, as a row of the EBENE window would set it (no key of the original; the
        // player's own keys, #244).
        if (!pressed_ && !button_held_) {
            static_cast<void>(step_level(ctx, level_up ? 1 : -1));
        }
        return Step::keep;
    }
    if (code == kMapEvent) {
        if (pressed_) {
            return Step::keep;  // held mode repeats the event while the button is down
        }
        pressed_ = true;
        refresh_ = true;
        const std::optional<ScreenCell> cell = cell_at(ctx, ctx.desktop().input().position());
        if (cell) {
            OA4_LOG_DEBUG("app", "tool {}: press at screen cell ({}, {})", tool_, cell->x, cell->ys);
            on_press(ctx, *cell);
        }
        return Step::keep;
    }
    if (pressed_ || button_held_) {
        return Step::keep;  // held mode: one action per press
    }
    button_held_ = ctx.desktop().input().left_down();
    refresh_ = true;
    if (code == kBuildButton || code == kRemoveButton) {
        tool_mode(tool_) = code == kRemoveButton ? 1 : 0;
        OA4_LOG_DEBUG("app", "tool {}: mode {}", tool_, tool_mode(tool_));
        on_mode(ctx);
        draw_state(ctx);
        return Step::keep;
    }
    on_button(ctx, code);
    return Step::keep;
}

void MapToolWindow::on_pick_view_changed(WindowContext& ctx) {
    if (pressed_) {
        return;  // a drag stays in its view (the app does not switch then)
    }
    hide_outline(ctx);
    cursor_.reset();
    refresh_ = true;
}

void MapToolWindow::panel_event(WindowContext& ctx, std::uint16_t code) {
    // Verified in the original (#246): every right-panel control runs during a tool except the hourglass and BMP, and
    // the tool stays open. The view moves under the tool: take the marks off, run the event, draw the map right of the
    // window again and let the next poll draw the cursor cell on the new picture.
    hide_outline(ctx);
    using K = PanelAction::Kind;
    const std::optional<PanelAction> a = decode_panel_event(code, true);
    const bool dialog =
        a && a->kind == K::button &&
        (a->arg == panel::display || a->arg == panel::rotate || a->arg == panel::level || a->arg == panel::codes);
    if (dialog) {
        // ANZEIGE, 180 degrees, EBENE and CODES open their window over the tool; the map and the tool window are drawn
        // again when it has closed (on_poll).
        ctx.tool_panel_event(code);
        dialog_pending_ = true;
        return;
    }
    if (a && (a->kind == K::stage || a->kind == K::split || a->kind == K::button)) {
        // The satellite stage, the dual view and the split change the screen's layout: the original draws the whole
        // screen again and the tool window over it.
        release_window(ctx);
        ctx.tool_panel_event(code);
        ctx.flush_screen_redraw();
        redo_window(ctx);
        return;
    }
    ctx.tool_panel_event(code);
    for (const render::Rect& area : pick_rects(ctx)) {
        ctx.paint_map(area);
    }
    cursor_.reset();
    refresh_ = true;
}

void MapToolWindow::redo_window(WindowContext& ctx) {
    cursor_.reset();
    refresh_ = true;
    if (!build_window(ctx)) {
        OA4_LOG_ERROR("app", "tool {}: window {} not drawn again after a panel event", tool_, window_id_);
    }
}

void MapToolWindow::release_window(WindowContext& ctx) {
    hide_outline(ctx);
    reserved_.lift_picture(ctx);  // the reservations (#230) are drawn again with the window (show_reservations)
    reserved_.set(std::nullopt);
    if (!hint_.empty()) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        desk.stack().restore(desk.canvas(), kHintSaveId, hint_.x, hint_.y);
        hint_ = {};
    }
    close_fmt_windows(ctx);
}

void MapToolWindow::on_poll(WindowContext& ctx) {
    if (dialog_pending_) {
        // A panel window (zoom, 180 degrees, level, codes) has closed: the view may have changed under the tool window.
        dialog_pending_ = false;
        release_window(ctx);
        const render::Size size = ctx.desktop().canvas().framebuffer().size();
        ctx.paint_map({0, 0, size.w, size.h});
        redo_window(ctx);
    }
    const ui::InputRouter& in = ctx.desktop().input();
    const std::optional<ScreenCell> cell = cell_at(ctx, in.position());
    // Pressing or releasing Ctrl switches the mode at once: the green mode button, the ghost and the price follow
    // without a mouse move (#120), like a click on the mode button but without changing the stored mode byte.
    if (const bool held = ctrl_removes() && ctx.remove_key_held(); held != remove_held_) {
        remove_held_ = held;
        OA4_LOG_DEBUG("app", "tool {}: Ctrl {}: {} mode", tool_, held ? "held" : "released",
                      remove_mode() ? "remove" : "build");
        cursor_ = cell;
        build_over_ = ctx.build_over_held() || ctx.reserve_held();
        draw_state(ctx);
        on_mode(ctx);  // the tools' on_mode draws the cursor cell again
        if (cell && (hover_ || hover_removal_applies(ctx))) {
            update_cursor(ctx, cell);  // the green selector shows or hides with Ctrl (#196)
        }
        refresh_ = true;
    }
    if (const bool held = !ctrl_removes() && ctx.remove_key_held(); held != ctrl_seen_) {
        ctrl_seen_ = held;
        on_ctrl(ctx, held, cell);
    }
    // Pressing or releasing Shift with the build-over extra on changes the command under a resting mouse (#78). After
    // an event the cell is drawn again once the button is up (the hover removal may apply to what was just built).
    const bool over = ctx.build_over_held() || ctx.reserve_held();
    if (cell != cursor_ || over != build_over_ || (refresh_ && !pressed_ && !in.left_down())) {
        const bool moved = cell != cursor_ || over != build_over_;
        cursor_ = cell;
        build_over_ = over;
        if (moved || hover_ || hover_removal_applies(ctx)) {
            update_cursor(ctx, cell);
        }
        refresh_ = false;
    }
    if (right_click_removal(ctx)) {
        return;
    }
    if (button_held_ && !in.left_down() && !in.left_pressed_pending()) {
        button_held_ = false;
    }
    if (pressed_ && !in.left_down() && !in.left_pressed_pending()) {
        pressed_ = false;
        // A release over the tool window or the panels does not end a drag (the line then follows the mouse on).
        on_release(ctx, in_pick_area(ctx, in.position()) ? cell : std::nullopt);
    }
}

bool MapToolWindow::hover_removal_applies(WindowContext& ctx) const {
    // Only while Ctrl is held (#196): without it the hover shows the normal build cursor and a right click ends the
    // tool.
    return ctrl_removes() && remove_held_ && hover_removal_allowed() && !pressed_ && ctx.hover_removal();
}

void MapToolWindow::open_hint(WindowContext& ctx) {
    const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
    // Only what works here (#250): the Ctrl line where the removal applies, the Shift line for the building tools with
    // the extra "build over" on. In the language of the tool window above it (#169).
    std::vector<std::string> lines;
    if (ctrl_removes() && ctx.hover_removal()) {
        lines.push_back(ui_text(ctx, window_id_, "STRG + RECHTSKLICK: ENTFERNEN", "CTRL + RIGHT CLICK: REMOVE"));
    }
    if (supports_build_over() && ctx.build_over_enabled()) {
        lines.push_back(ui_text(ctx, window_id_, "SHIFT: ÜBERBAUEN", "SHIFT: BUILD OVER"));
    }
    if (lines.empty() || font == nullptr) {
        return;
    }
    std::int32_t w = window_rect_.w;
    for (const std::string& l : lines) {
        w = std::max(w, static_cast<std::int32_t>(l.size()) * kHintCellW + 8);
    }
    ui::Desktop& desk = ctx.desktop();
    const ui::CursorPause pause(desk);
    hint_ = {window_rect_.x, window_rect_.y + window_rect_.h, w,
             static_cast<std::int32_t>(lines.size()) * kHintRowH + 6};
    if (!desk.stack().save(desk.canvas(), kHintSaveId, hint_.x, hint_.y, hint_.w, hint_.h)) {
        OA4_LOG_WARN("app", "tool {}: modifier hint not drawn (background not saved)", tool_);
        hint_ = {};
        return;
    }
    ui::Canvas& c = desk.canvas();
    c.rect(hint_.x, hint_.y, hint_.x + hint_.w - 1, hint_.y + hint_.h - 1, kGrey, ui::DrawMode::box);
    c.rect(hint_.x, hint_.y, hint_.x + hint_.w - 1, hint_.y + hint_.h - 1, kBlack, ui::DrawMode::outline);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        ui::draw_text16(c, *font, lines[i], hint_.x + 4, hint_.y + 3 + static_cast<std::int32_t>(i) * kHintRowH,
                        kBlack);
    }
}

void MapToolWindow::update_cursor(WindowContext& ctx, std::optional<ScreenCell> cell) {
    hover_.reset();
    if (cell && hover_removal_applies(ctx)) {
        sim::cmd::DemolishPlan plan = removal_plan(ctx, *cell, sim::cmd::DemolishScope::own_buildings);
        // Only an object of the tool's own kind (#226): the hotel tool never offers a station or an office.
        if (plan.own && plan.command && plan.tool != tool_) {
            OA4_LOG_TRACE("app", "tool {}: own object of tool {} at ({}, {}) not offered for removal", tool_, plan.tool,
                          cell->x, cell->ys);
        } else if (plan.own && plan.command) {
            OA4_LOG_TRACE("app", "tool {}: own building at ({}, {}) highlighted for removal: {}", tool_, cell->x,
                          cell->ys, sim::cmd::to_string(*plan.command));
            std::vector<ScreenCell> cells = plan_cells(plan);
            if (cells.empty()) {
                cells.push_back(*cell);
            }
            show_outline(ctx, cells);
            const bool priced =
                plan.result.ok() || (plan.result.reason == sim::cmd::Reason::cannot_afford && plan.result.amount > 0);
            show_removal_price(ctx, priced ? std::optional<std::int32_t>{plan.result.amount} : std::nullopt);
            const bool green = green_removal_;
            green_removal_ = true;  // what goes, like the demolish tool
            show_ghost(ctx, *plan.command, true, cells);
            green_removal_ = green;
            hover_ = std::move(plan);
            return;
        }
    }
    on_cursor(ctx, cell);
}

bool MapToolWindow::right_click_removal(WindowContext& ctx) {
    ui::InputRouter& in = ctx.desktop().input();
    if (!hover_ || !in.right_pressed_pending() || !hover_removal_applies(ctx)) {
        return false;
    }
    in.consume_right_click();  // not the Esc that would end the tool
    const sim::cmd::Command command = *hover_->command;
    OA4_LOG_INFO("app", "tool {}: right click removes the own building: {}", tool_, sim::cmd::to_string(command));
    hover_.reset();
    build(ctx, command);
    cursor_ = cell_at(ctx, in.position());
    update_cursor(ctx, cursor_);
    return true;
}

std::optional<int> MapToolWindow::on_level_wheel(WindowContext& ctx, int dir) {
    if (!pressed_ && !button_held_) {
        static_cast<void>(step_level(ctx, dir));
    }  // a drag in progress keeps its level
    const std::optional<WindowContext::MapViewSettings> s = ctx.map_view_settings(ctx.pick_window());
    return s ? std::optional<int>{s->level} : std::nullopt;
}

bool MapToolWindow::step_level(WindowContext& ctx, int dir) {
    const int window = ctx.pick_window();
    std::optional<WindowContext::MapViewSettings> s = ctx.map_view_settings(window);
    if (!s) {
        OA4_LOG_WARN("app", "tool {}: level key without a map window; ignored", tool_);
        return false;
    }
    const int level = std::clamp(s->level + dir, 0, kDeepestLevel);
    if (level == s->level) {
        OA4_LOG_DEBUG("app", "tool {}: level key {:+}: map window {} already at level {}", tool_, dir, window, level);
        return false;
    }
    OA4_LOG_INFO("app", "tool {}: level key {:+}: map window {} level {} -> {}", tool_, dir, window, s->level, level);
    on_level(ctx);
    hide_outline(ctx);  // the XOR pixels and the ghost leave before the map is drawn anew
    ui::Desktop& desk = ctx.desktop();
    {
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        // The map window is drawn again as a whole (the EBENE window's redraw); the tool window over it keeps its
        // pixels (marks, price, rows) instead of being drawn a second time over its own saved background.
        render::Framebuffer8& fb = desk.canvas().framebuffer();
        const render::Rect keep = render::intersect(window_rect_, {0, 0, fb.size().w, fb.size().h});
        std::vector<std::uint8_t> pixels;
        pixels.reserve(static_cast<std::size_t>(std::max(0, keep.w)) * static_cast<std::size_t>(std::max(0, keep.h)));
        for (std::int32_t y = keep.y; y < keep.y + keep.h; ++y) {
            for (std::int32_t x = keep.x; x < keep.x + keep.w; ++x) {
                pixels.push_back(fb.at({x, y}));
            }
        }
        s->level = level;
        ctx.set_map_view_settings(window, *s);
        std::size_t i = 0;
        for (std::int32_t y = keep.y; y < keep.y + keep.h; ++y) {
            for (std::int32_t x = keep.x; x < keep.x + keep.w; ++x) {
                fb.put({x, y}, pixels[i++]);
            }
        }
        desk.hover().resume(desk.canvas(), hovered);
    }
    cursor_ = cell_at(ctx, desk.input().position());
    build_over_ = ctx.build_over_held();
    update_cursor(ctx, cursor_);
    return true;
}

void MapToolWindow::show_removal_price(WindowContext& ctx, std::optional<std::int32_t> price) {
    if (price) {
        show_price(ctx, *price, 11);
    } else {
        show_price_dash(ctx);
    }
}

void MapToolWindow::close(WindowContext& ctx) {
    release_window(ctx);
}

sim::cmd::DemolishPlan MapToolWindow::removal_plan(WindowContext& ctx, ScreenCell cell,
                                                   sim::cmd::DemolishScope scope) const {
    const sim::transport::Network* net = ctx.network();
    const sim::GameState* state = ctx.game_state();
    if (net == nullptr || state == nullptr) {
        return {};
    }
    return sim::cmd::plan_demolish(*net, ctx.city_model(), *state, cell.x, cell.ys, view_level(ctx), scope,
                                   [&ctx](const sim::cmd::Command& c) { return ctx.check(c); });
}

std::optional<sim::cmd::DemolishPlan> MapToolWindow::category_removal(WindowContext& ctx, ScreenCell cell) const {
    if (!ctrl_removes() || !remove_mode() || !ctx.hover_removal()) {
        return std::nullopt;
    }
    sim::cmd::DemolishPlan plan = removal_plan(ctx, cell, sim::cmd::DemolishScope::own_buildings);
    if (!plan.own || !plan.command || plan.tool != tool_) {
        return std::nullopt;
    }
    OA4_LOG_TRACE("app", "tool {}: remove mode takes the own object at ({}, {}) whatever the variant: {}", tool_,
                  cell.x, cell.ys, sim::cmd::to_string(*plan.command));
    return plan;
}

std::vector<ScreenCell> MapToolWindow::plan_cells(const sim::cmd::DemolishPlan& plan) {
    std::vector<ScreenCell> out;
    out.reserve(plan.cells.size());
    for (const sim::transport::Cell c : plan.cells) {
        out.push_back({.x = c.x, .ys = c.y - 2 * plan.level});
    }
    return out;
}

std::int32_t MapToolWindow::view_level(WindowContext& ctx) const {
    const std::optional<render::MapViewport> view = ctx.map_viewport();
    return view ? view->deepest_level : 15;
}

render::Rect MapToolWindow::map_clip(WindowContext& ctx) const {
    const std::optional<render::MapViewport> view = ctx.map_viewport();
    if (!view) {
        return {};
    }
    // The original recomputes the view bounds with the window's right edge as the left one (16.1 step 1): the map
    // part under the tool window is neither picked nor drawn. In canvas pixels, also on a magnified map. Modern (#222):
    // the whole view right of the left menu; pick_rects() then leaves out only what the window really covers.
    const render::Rect v = view_clip(ctx);
    const std::int32_t edge = ctx.modern_ui() ? ctx.menu_right() : window_rect_.x + window_rect_.w;
    const std::int32_t left = std::max(v.x, edge);
    return {left, v.y, v.x + v.w - left, v.h};
}

std::vector<render::Rect> MapToolWindow::covered_rects(WindowContext& ctx) const {
    if (!ctx.modern_ui()) {
        return {};  // Classic: map_clip already starts right of the window
    }
    std::vector<render::Rect> out{window_rect_};
    if (!hint_.empty()) {
        out.push_back(hint_);
    }
    return out;
}

std::vector<render::Rect> MapToolWindow::pick_rects(WindowContext& ctx) const {
    // Modern split views (#187): every view; otherwise the view the tool works in.
    std::vector<render::Rect> rects = ctx.map_pick_rects();
    if (rects.empty()) {
        rects.push_back(map_clip(ctx));
    } else if (!ctx.modern_ui()) {
        for (render::Rect& r : rects) {  // the original's cut: only right of the window (16.1 step 1)
            const std::int32_t left = std::max(r.x, window_rect_.x + window_rect_.w);
            r = {left, r.y, r.x + r.w - left, r.h};
        }
    }
    std::erase_if(rects, [](const render::Rect& r) { return r.empty(); });
    for (const render::Rect& cut : covered_rects(ctx)) {
        std::vector<render::Rect> next;
        for (const render::Rect& r : rects) {
            const std::vector<render::Rect> parts = subtract_rect(r, cut);
            next.insert(next.end(), parts.begin(), parts.end());
        }
        rects = std::move(next);
    }
    return rects;
}

bool MapToolWindow::in_pick_area(WindowContext& ctx, render::Point p) const {
    if (!map_clip(ctx).contains(p)) {
        return false;
    }
    const std::vector<render::Rect> covered = covered_rects(ctx);
    return std::ranges::none_of(covered, [p](const render::Rect& r) { return r.contains(p); });
}

void MapToolWindow::drop_covered(WindowContext& ctx, std::vector<render::Point>& points) const {
    const std::vector<render::Rect> covered = covered_rects(ctx);
    if (covered.empty()) {
        return;
    }
    std::erase_if(points, [&covered](render::Point p) {
        return std::ranges::any_of(covered, [p](const render::Rect& r) { return r.contains(p); });
    });
}

std::vector<render::Rect> subtract_rect(const render::Rect& a, const render::Rect& cut) {
    const render::Rect c = render::intersect(a, cut);
    if (c.empty()) {
        return a.empty() ? std::vector<render::Rect>{} : std::vector<render::Rect>{a};
    }
    std::vector<render::Rect> out;
    const auto add = [&out](render::Rect r) {
        if (!r.empty()) {
            out.push_back(r);
        }
    };
    add({a.x, a.y, a.w, c.y - a.y});                      // above
    add({a.x, c.y + c.h, a.w, a.y + a.h - (c.y + c.h)});  // below
    add({a.x, c.y, c.x - a.x, c.h});                      // left
    add({c.x + c.w, c.y, a.x + a.w - (c.x + c.w), c.h});  // right
    return out;
}

render::Rect MapToolWindow::view_clip(WindowContext& ctx) const {
    const std::optional<render::MapViewport> view = ctx.map_viewport();
    if (!view) {
        return {};
    }
    const render::Magnifier m = ctx.map_magnifier();
    return m.scale() > 1 ? m.view : view->redraw;
}

std::optional<ScreenCell> MapToolWindow::cell_at(WindowContext& ctx, render::Point p) const {
    const std::optional<render::MapViewport> view = ctx.map_viewport();
    if (!view || (!drag_follows_mouse() && !in_pick_area(ctx, p))) {
        return std::nullopt;
    }
    const render::Point q = ctx.map_point(p);
    render::MapViewport v = *view;
    if (drag_follows_mouse()) {
        // The pick works outside the view too (cursor over a side panel): widen the rectangle it tests against.
        const std::int32_t x0 = std::min(v.redraw.x, q.x);
        const std::int32_t y0 = std::min(v.redraw.y, q.y);
        v.redraw = {x0, y0, std::max(v.redraw.x + v.redraw.w, q.x + 1) - x0,
                    std::max(v.redraw.y + v.redraw.h, q.y + 1) - y0};
    }
    const std::optional<render::Pick> pick = render::pick_cell(v, flat_heights(), q, kPlaneLevel);
    if (!pick) {
        return std::nullopt;
    }
    return ScreenCell{.x = pick->cell.x, .ys = pick->cell.y - 2 * kPlaneLevel};
}

void MapToolWindow::xor_outline(WindowContext& ctx) {
    render::Framebuffer8& fb = ctx.desktop().canvas().framebuffer();
    for (const render::Point p : outline_) {
        fb.put(p, static_cast<std::uint8_t>(fb.at(p) ^ kOutlineXor));
    }
}

std::vector<render::Point> MapToolWindow::cell_pixels(WindowContext& ctx, const std::vector<ScreenCell>& cells,
                                                      bool fill, std::optional<render::Rect> clip) const {
    std::vector<render::Point> map_cells;
    map_cells.reserve(cells.size());
    for (const ScreenCell c : cells) {
        map_cells.push_back({c.x, c.ys + 2 * kPlaneLevel});
    }
    std::vector<render::Point> points =
        map_cell_pixels(ctx, map_cells, kPlaneLevel, fill, clip ? *clip : map_clip(ctx));
    if (!clip) {
        drop_covered(ctx, points);
    }
    return points;
}

namespace {

// Points of the XOR lines 2965:3c8f draws one after the other: a pixel two lines share is flipped twice.
std::vector<render::Point> xor_line_points(std::span<const std::array<render::Point, 2>> segments) {
    std::vector<render::Point> points;
    for (const auto& s : segments) {
        line_points(s[0], s[1], points);
    }
    std::sort(points.begin(), points.end(),
              [](render::Point a, render::Point b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
    std::vector<render::Point> odd;
    for (std::size_t i = 0; i < points.size();) {
        std::size_t j = i;
        while (j < points.size() && points[j] == points[i]) {
            ++j;
        }
        if ((j - i) % 2 == 1) {
            odd.push_back(points[i]);
        }
        i = j;
    }
    return odd;
}

// 454e:184a: the line offsets per direction (DS:0x4BD2 index by the signs of start - end, DS:0x4BE4 entries a, b, c,
// d); index 4 (start = end) reads the entry before the table, the last four index words 6, 3, 4, 5.
constexpr std::array<int, 9> kDragLineIndex{1, 0, 7, 2, -1, 6, 3, 4, 5};
constexpr std::array<std::array<int, 4>, 9> kDragLineOffsets{{{6, 3, 4, 5},  // entry -1
                                                              {-2, 0, 2, 0},
                                                              {-1, 1, 1, -1},
                                                              {0, -2, 0, 2},
                                                              {-1, -1, 1, 1},
                                                              {-2, 0, 2, 0},
                                                              {-1, 1, 1, -1},
                                                              {0, -2, 0, 2},
                                                              {-1, -1, 1, 1}}};

}  // namespace

std::optional<render::Point> MapToolWindow::cell_screen(WindowContext& ctx, ScreenCell c) const {
    std::optional<render::MapViewport> view = ctx.map_viewport();
    if (!view) {
        return std::nullopt;
    }
    // 1e54:05d4 at full size: the top corner of the cell's diamond is (x + 16, y).
    view->zoom = 1;
    const render::Point top =
        render::cell_diamond(*view, flat_heights(), {c.x, c.ys + 2 * kPlaneLevel}, kPlaneLevel).corner[0];
    return render::Point{top.x - 16, top.y};
}

std::vector<render::Point> MapToolWindow::drag_line_pixels(WindowContext& ctx, ScreenCell start, ScreenCell end,
                                                           int level, bool road) const {
    const std::optional<render::MapViewport> view = ctx.map_viewport();
    // 454e:184a gets the map cells (x, ys + 2 L) and L: the lift below brings the line back onto the drag's cells.
    const std::optional<render::Point> s0 = cell_screen(ctx, {start.x, start.ys + 2 * level});
    const std::optional<render::Point> e0 = cell_screen(ctx, {end.x, end.ys + 2 * level});
    if (!view || !s0 || !e0) {
        return {};
    }
    const int z = view->zoom == 2 ? 2 : 1;
    render::Point s = *s0;
    render::Point e = *e0;
    if (z == 2) {  // about the window's origin, 8 pixels left (the line starts at x + 16 at either size)
        const render::Point o = view->origin;
        s = {(s.x - o.x) / 2 + o.x - 8, (s.y - o.y) / 2 + o.y};
        e = {(e.x - o.x) / 2 + o.x - 8, (e.y - o.y) / 2 + o.y};
    }
    const std::int32_t lift = (16 / z) * (level - 1) + 8 / z;  // the line lies on the drag's level
    const int f = road ? 3 : 1;                                // the road tool's two lines lie three times as far apart
    const auto sign_index = [](std::int32_t v) { return (v >= 0 ? 1 : 0) + (v > 0 ? 1 : 0); };
    const int index = kDragLineIndex[static_cast<std::size_t>(sign_index(s.x - e.x) + 3 * sign_index(s.y - e.y))];
    const auto& o = kDragLineOffsets[static_cast<std::size_t>(index + 1)];
    const int a = f * o[0] / z;
    const int b = f * o[1] / z;
    const int c = f * o[2] / z;
    const int d = f * o[3] / z;
    std::vector<std::array<render::Point, 2>> segments;
    if (a == c) {
        segments.push_back({render::Point{s.x + 16, s.y - lift}, render::Point{e.x + 16, e.y - lift}});
    } else {
        segments.push_back({render::Point{s.x + a + 16, s.y + b - lift}, render::Point{e.x + a + 16, e.y + b - lift}});
        segments.push_back({render::Point{s.x + c + 16, s.y + d - lift}, render::Point{e.x + c + 16, e.y + d - lift}});
    }
    return finish_points(ctx, xor_line_points(segments), view_clip(ctx));
}

std::vector<render::Point> MapToolWindow::rectangle_pixels(WindowContext& ctx,
                                                           const std::array<ScreenCell, 4>& corners) const {
    const std::optional<render::MapViewport> view = ctx.map_viewport();
    if (!view) {
        return {};
    }
    std::array<render::Point, 4> p{};
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const ScreenCell c = corners[i];
        if (c.x < 0 || c.x > 127 || c.ys < 0 || c.ys > 127) {
            return {};  // 2282:2b6a draws nothing when a corner lies off the map
        }
        const std::optional<render::Point> at = cell_screen(ctx, c);
        if (!at) {
            return {};
        }
        p[i] = {at->x + 16, at->y};
    }
    // Top = the first lowest y, bottom = the first highest y of the rest, right / left = the larger / other x of the
    // remaining two; then each moves to its outer corner of the cell.
    std::size_t top = 0;
    for (std::size_t i = 1; i < 4; ++i) {
        top = p[i].y < p[top].y ? i : top;
    }
    std::size_t bottom = top == 0 ? 1 : 0;
    for (std::size_t i = 0; i < 4; ++i) {
        bottom = i != top && p[bottom].y < p[i].y ? i : bottom;
    }
    std::size_t right = 4;
    for (std::size_t i = 0; i < 4; ++i) {
        if (i != top && i != bottom && (right == 4 || p[right].x < p[i].x)) {
            right = i;
        }
    }
    const std::size_t left = 6 - top - bottom - right;
    p[bottom].y += 16;
    p[right].x += 16;
    p[right].y += 8;
    p[left].x -= 16;
    p[left].y += 8;
    if (view->zoom == 2) {
        const render::Point o = view->origin;
        for (render::Point& q : p) {
            q = {(q.x - o.x) / 2 + o.x, (q.y - o.y) / 2 + o.y};
        }
    }
    const std::array<std::array<render::Point, 2>, 4> segments{
        {{p[top], p[right]}, {p[top], p[left]}, {p[bottom], p[right]}, {p[bottom], p[left]}}};
    std::vector<render::Point> points = finish_points(ctx, xor_line_points(segments), map_clip(ctx));
    drop_covered(ctx, points);
    return points;
}

std::vector<render::Point> MapToolWindow::finish_points(WindowContext& ctx, std::vector<render::Point> points,
                                                        const render::Rect& clip) const {
    const render::Magnifier m = ctx.map_magnifier();
    if (const std::int32_t f = m.scale(); f > 1) {
        std::vector<render::Point> canvas_points;
        canvas_points.reserve(points.size() * static_cast<std::size_t>(f * f));
        for (const render::Point p : points) {
            const render::Point c = m.to_canvas(p);
            for (std::int32_t dy = 0; dy < f; ++dy) {
                for (std::int32_t dx = 0; dx < f; ++dx) {
                    canvas_points.push_back({c.x + dx, c.y + dy});
                }
            }
        }
        points = std::move(canvas_points);
    }
    std::erase_if(points, [&clip](render::Point p) { return !clip.contains(p); });
    return points;
}

void MapToolWindow::show_lines(WindowContext& ctx, std::vector<render::Point> points) {
    if (lines_.empty() && points.empty()) {
        return;
    }
    const ui::CursorPause pause(ctx.desktop());
    xor_lines(ctx);
    lines_ = std::move(points);
    xor_lines(ctx);
}

void MapToolWindow::xor_lines(WindowContext& ctx) {
    render::Framebuffer8& fb = ctx.desktop().canvas().framebuffer();
    for (const render::Point p : lines_) {
        fb.put(p, static_cast<std::uint8_t>(fb.at(p) ^ kLineXor));
    }
}

render::Rect map_view_rect(WindowContext& ctx) {
    const std::optional<render::MapViewport> view = ctx.map_viewport();
    if (!view) {
        return {};
    }
    const render::Magnifier m = ctx.map_magnifier();
    return m.scale() > 1 ? m.view : view->redraw;
}

std::optional<render::Point> map_cell_at(WindowContext& ctx, render::Point p, std::int32_t level) {
    const std::optional<render::MapViewport> view = ctx.map_viewport();
    if (!view || !map_view_rect(ctx).contains(p)) {
        return std::nullopt;
    }
    const std::optional<render::Pick> pick = render::pick_cell(*view, flat_heights(), ctx.map_point(p), level);
    if (!pick) {
        return std::nullopt;
    }
    return pick->cell;
}

std::vector<render::Point> map_cell_pixels(WindowContext& ctx, std::span<const render::Point> cells, std::int32_t level,
                                           bool fill, render::Rect clip) {
    std::vector<render::Point> points;
    const std::optional<render::MapViewport> view = ctx.map_viewport();
    if (!view || cells.empty()) {
        return points;
    }
    const auto diamond = [&](render::Point c) { return render::cell_diamond(*view, flat_heights(), c, level); };
    if (fill) {
        for (const render::Point c : cells) {
            const render::Diamond d = diamond(c);
            const auto& [top, left, right, bottom] = d.corner;
            for (std::int32_t y = top.y; y <= bottom.y; ++y) {
                for (std::int32_t x = left.x; x <= right.x; ++x) {
                    if (render::diamond_contains(d, {x, y})) {
                        points.push_back({x, y});
                    }
                }
            }
        }
    } else {
        // 1e54:09c4 / 0c40: one diamond around the w x h footprint, four lines A-B-C-D-A one pixel above / left of the
        // cells' corners (A = top - (0, 1), B = left - (1, 1), C = bottom - (1, 1), D = right - (1, 1)), each line
        // XORed on its own, so a pixel two lines share (the corners) is drawn twice and keeps its colour (verified
        // against capture tools/19). A footprint that is not a rectangle in the diagonal coordinates is drawn cell by
        // cell the same way (hypothesis).
        const auto diag = [](render::Point c) {
            const int u = c.x + c.y - c.y / 2;
            return std::pair<int, int>{u, c.y - u};
        };
        int u0 = std::numeric_limits<int>::max();
        int u1 = std::numeric_limits<int>::min();
        int v0 = u0;
        int v1 = u1;
        for (const render::Point c : cells) {
            const auto [u, v] = diag(c);
            u0 = std::min(u0, u);
            u1 = std::max(u1, u);
            v0 = std::min(v0, v);
            v1 = std::max(v1, v);
        }
        std::vector<render::Point> unique_cells(cells.begin(), cells.end());
        std::sort(unique_cells.begin(), unique_cells.end(),
                  [](render::Point a, render::Point b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
        unique_cells.erase(std::unique(unique_cells.begin(), unique_cells.end()), unique_cells.end());
        const bool rectangle = static_cast<std::int64_t>(unique_cells.size()) ==
                               static_cast<std::int64_t>(u1 - u0 + 1) * static_cast<std::int64_t>(v1 - v0 + 1);
        const auto quad = [&](render::Point top, render::Point left, render::Point right, render::Point bottom) {
            const render::Point a{top.x, top.y - 1};
            const render::Point b{left.x - 1, left.y - 1};
            const render::Point c{bottom.x - 1, bottom.y - 1};
            const render::Point d{right.x - 1, right.y - 1};
            line_points(a, b, points);
            line_points(b, c, points);
            line_points(c, d, points);
            line_points(d, a, points);
        };
        if (rectangle) {
            render::Point top{0, std::numeric_limits<std::int32_t>::max()};
            render::Point left{std::numeric_limits<std::int32_t>::max(), 0};
            render::Point right{std::numeric_limits<std::int32_t>::min(), 0};
            render::Point bottom{0, std::numeric_limits<std::int32_t>::min()};
            for (const render::Point c : unique_cells) {
                const render::Diamond d = diamond(c);
                const auto& [t, l, r, btm] = d.corner;
                top = t.y < top.y ? t : top;
                left = l.x < left.x ? l : left;
                right = r.x > right.x ? r : right;
                bottom = btm.y > bottom.y ? btm : bottom;
            }
            quad(top, left, right, bottom);
        } else {
            for (const render::Point c : unique_cells) {
                const render::Diamond d = diamond(c);
                const auto& [t, l, r, btm] = d.corner;
                quad(t, l, r, btm);
            }
        }
        // XOR parity: a pixel drawn an even number of times is unchanged.
        std::sort(points.begin(), points.end(),
                  [](render::Point a, render::Point b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
        std::vector<render::Point> odd;
        for (std::size_t i = 0; i < points.size();) {
            std::size_t j = i;
            while (j < points.size() && points[j] == points[i]) {
                ++j;
            }
            if ((j - i) % 2 == 1) {
                odd.push_back(points[i]);
            }
            i = j;
        }
        points = std::move(odd);
    }
    const render::Magnifier m = ctx.map_magnifier();
    if (const std::int32_t f = m.scale(); f > 1) {
        // The points were computed in the magnified source picture: each of them covers f x f canvas pixels.
        std::vector<render::Point> canvas_points;
        canvas_points.reserve(points.size() * static_cast<std::size_t>(f * f));
        for (const render::Point p : points) {
            const render::Point c = m.to_canvas(p);
            for (std::int32_t dy = 0; dy < f; ++dy) {
                for (std::int32_t dx = 0; dx < f; ++dx) {
                    canvas_points.push_back({c.x + dx, c.y + dy});
                }
            }
        }
        points = std::move(canvas_points);
    }
    std::erase_if(points, [&clip](render::Point p) { return !clip.contains(p); });
    std::sort(points.begin(), points.end(),
              [](render::Point a, render::Point b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
    points.erase(std::unique(points.begin(), points.end()), points.end());
    return points;
}

void MapToolWindow::show_outline(WindowContext& ctx, const std::vector<ScreenCell>& cells) {
    if (outline_.empty() && cells.empty() && !ghost_.plan()) {
        return;
    }
    const ui::CursorPause pause(ctx.desktop());
    // Layers top down: outline (XOR twice restores the pixels), ghost picture.
    xor_outline(ctx);
    xor_lines(ctx);
    ghost_.lift_picture(ctx);
    ghost_.set(std::nullopt);
    outline_ = cell_pixels(ctx, cells, false);
    xor_outline(ctx);
    xor_lines(ctx);
}

void MapToolWindow::show_ghost(WindowContext& ctx, const sim::cmd::Command& command, bool remove,
                               const std::vector<ScreenCell>& footprint) {
    if (!ctx.ghost_preview()) {
        return;  // vanilla: the original's outline only
    }
    const ui::CursorPause pause(ctx.desktop());
    xor_outline(ctx);
    xor_lines(ctx);
    ghost_.lift_picture(ctx);
    // Why the whole map view and not map_clip(): that is a vertical band right of the tool window (the original's pick
    // area) and would cut the ghost along the window's edge far below it. The window is excluded as a rectangle.
    const render::Rect view = map_view_rect(ctx);
    std::optional<GhostPlan> plan = plan_ghost(ctx, command, remove, cell_pixels(ctx, footprint, true, view), view);
    if (plan) {
        // The window and the hint strip under it (the strip starts at the window's x and is at least as wide).
        plan->exclude = hint_.empty() ? window_rect_
                                      : render::Rect{window_rect_.x, window_rect_.y, std::max(window_rect_.w, hint_.w),
                                                     hint_.y + hint_.h - window_rect_.y};
        if (green_removal_ && plan->style == GhostStyle::remove) {
            plan->style = GhostStyle::remove_ok;
        }
    }
    ghost_.set(std::move(plan));
    ghost_.paint_picture(ctx);
    xor_outline(ctx);
    xor_lines(ctx);
}

void MapToolWindow::show_reservations(WindowContext& ctx) {
    const render::Rect view = map_view_rect(ctx);
    std::optional<MapPreview> picture = ctx.reservation_preview(view);
    if (!picture && !reserved_.plan()) {
        return;  // none before, none now
    }
    const ui::CursorPause pause(ctx.desktop());
    xor_outline(ctx);
    xor_lines(ctx);
    ghost_.lift_picture(ctx);
    reserved_.lift_picture(ctx);
    std::optional<GhostPlan> plan;
    if (picture) {
        plan = GhostPlan{.preview = std::move(*picture),
                         .style = GhostStyle::place_faint,
                         .tint = {},
                         .warn = {},
                         .clip = view,
                         .exclude = window_rect_};
    }
    reserved_.set(std::move(plan));
    reserved_.paint_picture(ctx);
    ghost_.paint_picture(ctx);  // the cursor ghost goes on top again (its saved pixels now include the reservations)
    xor_outline(ctx);
    xor_lines(ctx);
}

void MapToolWindow::mark_buttons(WindowContext& ctx, std::uint16_t selected, std::size_t first, std::size_t last) {
    if (hit_tables().empty()) {
        return;
    }
    const ui::HitTable& table = hit_tables().front();
    ui::Desktop& desk = ctx.desktop();
    const ui::CursorPause pause(desk);
    const bool hovered = desk.hover().suspend(desk.canvas());
    render::Framebuffer8& fb = desk.canvas().framebuffer();
    const auto replace = [&fb](const ui::HitEntry& e, std::uint8_t from, std::uint8_t to) {
        for (std::int32_t y = std::max(e.y1, 0); y <= e.y2 && y < fb.height(); ++y) {
            for (std::int32_t x = std::max(e.x1, 0); x <= e.x2 && x < fb.width(); ++x) {
                if (fb.at({x, y}) == from) {
                    fb.put({x, y}, to);
                }
            }
        }
    };
    for (std::size_t i = first; i <= last && i < table.size(); ++i) {
        const ui::HitEntry& e = table[i];
        if (e.kind != ui::kHitAbsolute && e.kind != ui::kHitOffset) {
            continue;
        }
        const bool on = e.id == selected;
        replace(e, on ? kGrey : kGreen, on ? kGreen : kGrey);
        replace(e, on ? kBlack : kWhite, on ? kWhite : kBlack);
    }
    desk.hover().resume(desk.canvas(), hovered);
}

void MapToolWindow::show_price(WindowContext& ctx, std::int32_t value, std::int32_t width,
                               std::optional<std::int32_t> last_cell) {
    const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
    if (font == nullptr || price_box_y_ < 0) {
        return;
    }
    const ui::CursorPause pause(ctx.desktop());
    ui::draw_number(ctx.desktop().canvas(), *font, value, last_cell.value_or(price_x_) + dx_,
                    kToolWindowAt.y + price_box_y_ + price_dy_, width, ui::number_format::box);
}

void MapToolWindow::show_price_dash(WindowContext& ctx, std::int32_t last_cell, std::int32_t cells) {
    const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
    if (font == nullptr || price_box_y_ < 0) {
        return;
    }
    const std::int32_t x = last_cell + dx_;
    ui::Desktop& desk = ctx.desktop();
    const ui::CursorPause pause(desk);
    const std::int32_t y = kToolWindowAt.y + price_box_y_ + price_dy_;
    ui::draw_number(desk.canvas(), *font, 0, x, y, cells, ui::number_format::box_signed);
    desk.canvas().glyph_inverse(*font, static_cast<std::uint8_t>('-'), x, y, ui::kNumberBoxBackground, 14,
                                ui::kNumberBoxForeground);
}

sim::cmd::Result MapToolWindow::build(WindowContext& ctx, const sim::cmd::Command& command) {
    const sim::cmd::Result r = ctx.issue(command);
    OA4_LOG_INFO("app", "tool {}: {} -> {} (amount {}, code {})", tool_, sim::cmd::to_string(command),
                 sim::cmd::reason_name(r.reason), r.amount, r.code);
    if (r.message_a != 0 || r.message_b != 0) {
        // Refusals and the messages of a drag (a full AP / PB table) in the original's show_message(a, b).
        if (const std::optional<LogSite> site = command_site(command)) {
            ctx.note_site(site->x, site->y, site->level);  // the message log's jump target (#262)
        }
        ctx.message(r.message_a, r.message_b);
    } else if (!r.ok()) {
        OA4_LOG_WARN("app", "tool {}: {} refused ({}) without a message of the original", tool_,
                     sim::cmd::name(command), sim::cmd::reason_name(r.reason));
    }
    if (r.ok()) {
        hide_outline(ctx);  // the tool draws its outline again on the new picture
        reserved_.lift_picture(ctx);
        reserved_.set(std::nullopt);
        for (const render::Rect& area : pick_rects(ctx)) {
            ctx.paint_map(area);
        }
        show_reservations(ctx);
    }
    return r;
}

void reset_tool_modes() noexcept {
    for (int k = 0; k < kToolCount; ++k) {
        tool_mode(k) = 0;
    }
}

}  // namespace oa4::app::tools

namespace oa4::app::factory {

// Tools without an implementation of their own yet keep the stub (G2b, G2c, G3 replace their factories).
std::unique_ptr<GameWindow> tool_session(const WindowEntry& entry) {
    return make_stub_window(entry);
}

}  // namespace oa4::app::factory
