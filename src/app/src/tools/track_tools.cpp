// Track tools: rail 0, road 5, tunnel 20, bridge 21, monorail 24 (windows 30, 35, 50, 51, 54; ui.md 16.2, 16.3,
// transport.md 3.8.1-3.8.3). Package G2a.
//
// A straight drag (454e:0006): a press on the map fixes the start cell; the line follows the mouse (outline and price
// preview) and ends where the button is released, or - when it was released on the start cell - at the next click
// (the original follows the mouse until the next click, 454e:2120). The rail and road tools with a slope variant
// (icons 2-5) build or remove one slope per click (454e:0b3c). Everything goes through the sim commands track_drag
// and track_slope; refusals show the original's message. Remake extra auto-connect (Optionen, transport.md 3.8.3a):
// the slope command asks to open a blocking end piece; the outline then also marks that end and the price includes it.
// Remake extra P2 (BAUVORSCHAU, docs/design/ghost-preview.md): before the press the original shows no cursor (verified
// headless, rail / monorail / tunnel); the ghost shows the start piece a press there begins the line with (a drag of
// length 0 the way of the tool's last drag; for the tunnel the whole tunnel), red with the reason when refused.
// The tunnel tool draws its line between the ends of the tunnel extent (454e:184a), not the drag's start and end.
// Remake extra player portals (Modern, rule switch tweak.player_portals, #133, transport.md 4.5a): a rail drag that
// ends (or starts) on a flat straight piece (along an axis or a diagonal) on one of the last cells of its line the view
// can show (sim::transport::in_portal_band, #218) asks whether to build a connection to the outside there (window
// "question", with the fee); yes issues portal_build. In remove mode a click on a portal removes it.
// Rule switch tweak.flexible_tunnels (Modern, #202, transport.md 3.8.2): the tunnel tool also works in the view above
// ground (the sim takes the level from the ground under the start) and from a start outside the hill.
// Remake extra build level (Modern, #400, ui.md 16.12): Shift + wheel or the arrows of a strip under the rail / road
// (and bridge: L00..L08) window pick the level a drag is built on, L-3 .. L08 like the EBENE window's labels. Above
// ground the sim starts the drag there unless the press is on track (DragRequest::height); below ground the view is cut
// at that level (the original's own underground track) and put back when the level returns to L00 or the tool closes.
#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "../windows/factories.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/windows/question.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/portal.hpp"
#include "oa4/ui/canvas.hpp"
#include "oa4/ui/fmt_window.hpp"
#include "oa4/ui/input.hpp"
#include "tool_session.hpp"

namespace oa4::app::tools {
namespace {

namespace tr = sim::transport;

constexpr int kSiteManager = 0x14;  // PNAME record 20 = BAULEITER, the speaker of the original's construction refusals
// 454e:22f8 prints the price with number_print: straight drags 11 cells, the last one at x 0x6C (also the dash of a
// drag without positions), slopes 10 cells at x 0x68 (code; verified in DOSBox, BERLIN, #194: GLEIS and BRUECKE digits
// and dash at x 108..114, the slope dash at 104..110).
constexpr std::int32_t kDragPriceWidth = 11;
constexpr std::int32_t kSlopePriceWidth = 10;
constexpr std::int32_t kDigitsLastCell = 0x6C;
constexpr std::int32_t kSlopeLastCell = 0x68;
constexpr std::int32_t kPriceRowDy = 4;
constexpr std::int32_t kMaxTrackLevel = 11;  // track levels 0..11; a view level above is the view above ground
constexpr std::uint16_t kFirstIcon = 1002;   // 0x3EA: the first `I` picture of the window

// #400: the build-level strip under the rail / road window (the remake's own window, Modern only). Its buttons have
// ids from 1000 + kStripHitBase: lower, back to L00 (the value box), higher.
constexpr std::int32_t kStripHitBase = 32;
constexpr std::uint16_t kStripDown = 1000 + kStripHitBase;
constexpr std::uint16_t kStripReset = kStripDown + 1;
constexpr std::uint16_t kStripUp = kStripDown + 2;
constexpr std::uint32_t kStripWindowId = 900;  // its saved background (any id no A4.FMT window uses)
constexpr std::int32_t kStripGap = 2;          // pixels between the tool window and the strip
constexpr std::int32_t kStripHeight = 52;
constexpr std::int32_t kStripRowY = 27;
constexpr std::int32_t kStripButtonW = 24;
constexpr std::uint8_t kChosenFill = 0xCB;  // the green of a selected button (1822:1362)
constexpr int kGroundLevel = 3;
constexpr int kLowestBuildStep = -kGroundLevel;                         // L-3 = level 0 (underground)
constexpr int kHighestBuildStep = tr::kLastBuildHeight - kGroundLevel;  // L08 = level 11

formats::FmtRecord strip_record(char type, std::vector<std::int32_t> numbers, std::string text = {}) {
    formats::FmtRecord r;
    r.type = type;
    r.kind = formats::fmt_kind_of(type);
    r.numbers = std::move(numbers);
    r.text = std::move(text);
    return r;
}

// "L00", "L05", "L-2": the build step as the EBENE window names the level (1177:1100).
std::string step_label(int step) {
    if (step < 0) {
        return {'L', '-', static_cast<char>('0' - step)};
    }
    return {'L', static_cast<char>('0' + step / 10), static_cast<char>('0' + step % 10)};
}

// Variant words of the tools: DS:0x107A (rail: 0 straight, 1..4 slopes), 0x107C (road), 0x107E (tunnel: 0 rail,
// 1 road), 0x1080 (bridge: 0 rail, 1 road). Kept for the run like the original's DGROUP words.
std::int32_t& variant_of(int k) noexcept {
    static std::array<std::int32_t, 4> variants{};
    switch (k) {
        case 5:
            return variants[1];
        case 20:
            return variants[2];
        case 21:
            return variants[3];
        default:
            return variants[0];
    }
}

// Window-relative y of the price box (the empty D record under the mode buttons).
std::int32_t price_box_y(int k) noexcept {
    switch (k) {
        case 20:
        case 21:
            return 198;
        case 24:
            return 150;
        default:
            return 342;  // windows 30, 35
    }
}

// Direction of the tool's last drag (the hover ghost's start piece points that way), kept for the run like the
// variants; before the first drag direction 1, an axis every tool allows (the axis-only tools take odd directions
// only).
constexpr int kFirstHoverDir = 1;
int& last_dir_of(int k) noexcept {
    static std::array<int, 5> dirs{kFirstHoverDir, kFirstHoverDir, kFirstHoverDir, kFirstHoverDir, kFirstHoverDir};
    switch (k) {
        case 5:
            return dirs[1];
        case 20:
            return dirs[2];
        case 21:
            return dirs[3];
        case 24:
            return dirs[4];
        default:
            return dirs[0];
    }
}

ScreenCell advance(ScreenCell c, int d, int n) noexcept {
    return n >= 0 ? step(c, d, n) : step(c, d + 4, -n);
}

class TrackToolWindow final : public MapToolWindow {
public:
    explicit TrackToolWindow(const WindowEntry& entry) : MapToolWindow(entry) {
        set_price_box_y(price_box_y(tool()));
        // The dash of captures catalog/track 01..10 sits 4 px below the box top; the digits share the row (454e:22f8
        // takes one y for both).
        set_price_cell(kDigitsLastCell, kPriceRowDy);
    }

protected:
    [[nodiscard]] bool placeable() const noexcept override { return true; }

    // #400 (Modern, rail and road): the build-level strip under the A4.FMT window; the returned rectangle covers both,
    // so the map tool leaves the strip alone like the window (pick area, ghost, level-key repaint).
    ui::DrawnWindow draw_window(WindowContext& ctx) override {
        ui::DrawnWindow main = MapToolWindow::draw_window(ctx);
        strip_ = {};
        if (!ctx.modern_ui() || !has_build_level() || main.rect.w <= 0) {
            return main;
        }
        const std::int32_t w = main.rect.w;
        const formats::FmtWindow strip{
            .id = kStripWindowId,
            .width = static_cast<std::uint32_t>(w),
            .height = static_cast<std::uint32_t>(kStripHeight),
            .offset = 0,
            .records = {strip_record('D', {6, 5, w - 12, 20}, text(Text::build_level, ctx.language())),
                        strip_record('C', {6, kStripRowY, kStripButtonW, 20}, "-"),
                        strip_record('D', {8 + kStripButtonW, kStripRowY, w - 16 - 2 * kStripButtonW, 20}),
                        strip_record('M', {8 + kStripButtonW, kStripRowY, w - 16 - 2 * kStripButtonW, 20}),
                        strip_record('C', {w - 6 - kStripButtonW, kStripRowY, kStripButtonW, 20}, "+")}};
        const render::Point at{main.rect.x, main.rect.y + main.rect.h + kStripGap};
        const ui::DrawnWindow drawn = draw_fmt(ctx, strip, at, kStripHitBase);
        strip_ = drawn.rect;
        main.rect.h = drawn.rect.y + drawn.rect.h - main.rect.y;
        return main;
    }
    [[nodiscard]] render::Size window_size(WindowContext& ctx) const override {
        render::Size s = MapToolWindow::window_size(ctx);
        if (ctx.modern_ui() && has_build_level() && s.h > 0) {
            s.h += kStripGap + kStripHeight;
        }
        return s;
    }

    void on_window_drawn(WindowContext& /*ctx*/) override { mirrored_ = -1; }  // a fresh picture, not mirrored

    void draw_state(WindowContext& ctx) override {
        // Hook 454e:21c2: mode buttons, variant icons, the slope price.
        mark_buttons(ctx, mode_button(), 0, 1);
        if (tool() == 20 || tool() == 21) {
            mark_buttons(ctx, static_cast<std::uint16_t>(kFirstIcon + variant_of(tool())), 2, 3);
        }
        if (slope_tool()) {
            mark_buttons(ctx, static_cast<std::uint16_t>(kFirstIcon + variant_of(tool())), 2, 6);
        }
        if (slope_variant() != 0) {
            // The captures (catalog/track 01..10) show the dash here, not a slope price: only a valid slope preview
            // prints a price.
            show_price_dash(ctx);
        }
        draw_build_step(ctx);
    }

    void on_button(WindowContext& ctx, std::uint16_t id) override {
        if (id == kStripDown || id == kStripUp || id == kStripReset) {
            set_build_step(ctx, id == kStripReset ? 0 : build_step_ + (id == kStripUp ? 1 : -1));
            return;
        }
        const int icon = static_cast<int>(id) - kFirstIcon;
        const int icons = slope_tool() ? 5 : (tool() == 20 || tool() == 21) ? 2 : 1;
        if (icon < 0 || icon >= icons) {
            OA4_LOG_TRACE("app", "track tool {}: button {:#x} ignored", tool(), id);
            return;
        }
        cancel(ctx);
        axis_override_.reset();
        set_picture_mirror(ctx, false);  // the old variant's picture back to normal before the variant changes
        variant_of(tool()) = icon;
        OA4_LOG_DEBUG("app", "track tool {}: variant {}", tool(), icon);
        if (slope_variant() != 0 && build_step_ > kHighestBuildStep - 1) {
            set_build_step(ctx, build_step_);  // L08 does not exist for ramps: back to L07
        }
        draw_state(ctx);
        on_cursor(ctx, cursor_cell());
    }

    void on_mode(WindowContext& ctx) override {
        cancel(ctx);
        on_cursor(ctx, cursor_cell());
    }
    // #198: a level key drops the line in progress (its start level is fixed). #400: a view level the player set
    // himself (Q / E, Alt + wheel, not the build level's own cut) ends an underground build level: it follows the view.
    // on_level runs before the new level is set; the cursor cell drawn afterwards (on_cursor) takes it over.
    void on_level(WindowContext& ctx) override {
        cancel(ctx);
        follow_view_ = !moving_view_ && build_step_ < 0;
    }
    void follow_view(WindowContext& ctx) {
        if (!std::exchange(follow_view_, false)) {
            return;
        }
        view_before_.reset();
        const int d = view_level(ctx);
        build_step_ = d < kGroundLevel ? d - kGroundLevel : 0;
        OA4_LOG_DEBUG("app", "track tool {}: view level {} set by the player; build level {}", tool(), d,
                      step_label(build_step_));
        draw_build_step(ctx);
    }

    // #400: Shift + wheel steps the build level (rail, road); the tunnel tool's level is the view's own, so it steps
    // that like Q / E.
    std::optional<int> step_build_height(WindowContext& ctx, int dir) override {
        if (!ctx.modern_ui()) {
            return std::nullopt;
        }
        if (tool() == 20) {
            if (dir != 0) {
                static_cast<void>(set_view_level(ctx, view_level(ctx) + dir));
            }
            return view_level(ctx) - kGroundLevel;
        }
        if (!has_build_level()) {
            return std::nullopt;
        }
        follow_view(ctx);
        if (dir != 0) {
            set_build_step(ctx, build_step_ + dir);
        }
        return build_step_;
    }

    void close(WindowContext& ctx) override {
        MapToolWindow::close(ctx);  // the window's background first: the view is drawn again over the whole map
        if (view_before_) {
            // #400: the cut view of an underground build level goes back with the tool (owner decision: closing the
            // menu resets the level).
            const int window = ctx.pick_window();
            if (std::optional<WindowContext::MapViewSettings> s = ctx.map_view_settings(window)) {
                OA4_LOG_INFO("app", "track tool {}: closed at build level {}; view level {} -> {}", tool(),
                             step_label(build_step_), s->level, *view_before_);
                s->level = *view_before_;
                ctx.set_map_view_settings(window, *s);
            }
            view_before_.reset();
        }
    }

    // The question window closed (#133): a yes builds the portal it asked about.
    Step on_resume(WindowContext& ctx) override {
        // A button of the question closes it on the press; the button is still down over the map then and must not
        // start a line here (held mode reports it as a press on the map).
        const ui::InputRouter& in = ctx.desktop().input();
        skip_click_ = in.left_down() || in.left_pressed_pending();
        const std::optional<tr::PortalSite> site = std::exchange(portal_site_, std::nullopt);
        const bool yes = std::exchange(*portal_yes_, false);
        if (site && yes) {
            build(ctx, sim::cmd::PortalBuild{.x = site->x, .y = site->y, .level = site->level, .remove = 0});
        }
        on_cursor(ctx, cursor_cell());
        return Step::keep;
    }

    void on_press(WindowContext& ctx, ScreenCell cell) override {
        if (skip_click_) {
            return;  // the press that answered the question (on_resume); its release is skipped too
        }
        view_ = view_level(ctx);
        read_extras(ctx);
        if (!start_) {
            if (const auto plan = object_removal(ctx, cell)) {
                build(ctx, *plan->command);  // Modern (#328): one click takes the object, no line to draw
                on_cursor(ctx, cursor_cell());
                return;
            }
        }
        if (slope_variant() != 0) {
            build(ctx, slope_command(cell));
            on_cursor(ctx, cursor_cell());
            return;
        }
        if (!start_) {
            drag_axis_.reset();
            if (ctx.modern_ui() && (tunnel() || bridge()) && !remove_mode() && axis_override_ &&
                axis_override_cell_ == cell) {
                drag_axis_ = *axis_override_ % 4;  // #360: the manual (R) axis is the drag's
            }
            start_ = cell;
            released_ = false;
            show_drag_dash(ctx);  // 454e:1262 calls 22f8(0, ...) before the drag handler 0006
            preview(ctx, cell);
            return;
        }
        if (released_) {
            commit(ctx, cell);
        }
    }

    void on_release(WindowContext& ctx, std::optional<ScreenCell> cell) override {
        if (std::exchange(skip_click_, false) || !start_ || released_) {
            return;
        }
        if (cell && *cell != *start_) {
            commit(ctx, *cell);  // a drag: the release ends the line
        } else {
            released_ = true;  // a click: the line follows the mouse until the next click
        }
    }

    void on_cursor(WindowContext& ctx, std::optional<ScreenCell> cell) override {
        follow_view(ctx);
        cursor_body(ctx, cell);
        sync_tunnel_picture(ctx, cell);
    }

    void cursor_body(WindowContext& ctx, std::optional<ScreenCell> cell) {
        if (skip_click_ && !ctx.desktop().input().left_down()) {
            skip_click_ = false;  // that press never reached the map
        }
        view_ = view_level(ctx);
        read_extras(ctx);
        if (axis_override_ && axis_override_cell_ != cell) {
            axis_override_.reset();  // #360: the manual axis lasts while the pointer stays on its cell
        }
        if (start_) {
            if (cell) {
                preview(ctx, *cell);
            }
            return;
        }
        if (cell) {
            if (const auto plan = object_removal(ctx, *cell)) {
                show_object_removal(ctx, *cell, *plan);
                return;
            }
        }
        if (slope_variant() == 0 || !cell) {
            hide_outline(ctx);  // straight drags show no cursor before the press (capture tools/01, headless check)
            if (slope_variant() != 0) {
                show_price_dash(ctx);  // the slope branch of 22f8 without a position (#89)
            }
            // A straight variant prints nothing while hovering (DOSBox, #194): the field stays empty until the first
            // click and then keeps the dash a click leaves (show_drag_dash).
            if (cell && remove_mode()) {
                // P2: the piece a click would remove (a drag of length 0), highlighted; no outline as in the original.
                const std::optional<sim::cmd::PortalBuild> portal = portal_removal(ctx, *cell);
                show_ghost(ctx, portal ? sim::cmd::Command{*portal} : sim::cmd::Command{drag_command(*cell, *cell)},
                           true, {*cell});
            } else if (cell) {
                show_start_ghost(ctx, *cell);  // P2: the start piece of a line from this cell
            }
            return;
        }
        // Slope footprint (16.3: 1 x 4 / 4 x 1 by the variant's direction): the four cells B + d ... B + 4d of 3.8.3.
        const int v = slope_variant();
        const int d = 2 * v - 1;
        const int n = (v == 1 || v == 4) ? 1 : 4;
        std::vector<ScreenCell> cells;
        for (int k = 1; k <= 4; ++k) {
            cells.push_back(advance(*cell, d, n - 5 + k));
        }
        const sim::cmd::Result r = ctx.check(slope_command(*cell));
        if (r.ok() && connect_ && r.index > 0) {
            // Auto-connect opens these ends: B before the first cell (bit 0), A past the fourth (bit 1; its piece is
            // one level up, drawn on the slope's plane like the rest of the footprint).
            if ((r.index & 1) != 0) {
                cells.insert(cells.begin(), advance(*cell, d, n - 5));
            }
            if ((r.index & 2) != 0) {
                cells.push_back(advance(*cell, d, n));
            }
        }
        show_outline(ctx, cells);
        if (r.ok()) {
            show_price(ctx, r.amount, kSlopePriceWidth, kSlopeLastCell);
        } else {
            show_price_dash(ctx);
        }
        show_ghost(ctx, slope_command(*cell), remove_mode(), cells);
    }

    // #360 (Modern): R / Shift+R turn the hover preview's axis of the tunnel and bridge tools; the choice holds until
    // the pointer leaves the cell, the variant changes or the tool closes. The drag then starts in that axis.
    bool cycle_variant(WindowContext& ctx, int dir) override {
        if (!ctx.modern_ui() || !(tunnel() || bridge()) || start_ || remove_mode() || !cursor_cell()) {
            return false;
        }
        const ScreenCell cell = *cursor_cell();
        const int current = (axis_override_ && axis_override_cell_ == cell) ? *axis_override_ : hover_dir(ctx, cell);
        const int base = ((current % 4) + 4) % 4;
        const int next = axis_only() ? (base == 1 ? 3 : 1) : ((base + (dir < 0 ? 3 : 1)) % 4);
        axis_override_ = next;
        axis_override_cell_ = cell;
        OA4_LOG_DEBUG("app", "track tool {}: preview axis {} -> {} at ({}, {})", tool(), base, next, cell.x, cell.ys);
        on_cursor(ctx, cell);
        return true;
    }

private:
    // #400: the build level -3..8 (L-3..L08; 0 = L00, the original's own start level). Below ground the view is cut
    // at that level (the original's underground track, its own start search); above ground the drag is given the
    // level, and a view cut below it is raised so the new track can be seen. Returning to L00 puts the view back.
    void set_build_step(WindowContext& ctx, int step) {
        // A ramp's top end sits one level up and the original's ramp refuses a start at L08 (#401, #420): L01..L07.
        step = std::clamp(step, bridge() ? 0 : kLowestBuildStep,
                          slope_variant() != 0 ? kHighestBuildStep - 1 : kHighestBuildStep);
        if (step == build_step_) {
            return;
        }
        cancel(ctx);
        const int before = build_step_;
        build_step_ = step;
        const int d = view_level(ctx);
        std::optional<int> want;
        if (step < 0) {
            want = kGroundLevel + step;
        } else if (step > 0 && d < kGroundLevel + step) {
            want = kGroundLevel + step;
        } else if (view_before_ && step == 0) {
            want = *view_before_;
        }
        OA4_LOG_INFO("app", "track tool {}: build level {} -> {} (view level {}{})", tool(), step_label(before),
                     step_label(step), d, want ? std::format(" -> {}", *want) : std::string{});
        if (want && *want != d) {
            if (!view_before_) {
                view_before_ = d;
            }
            moving_view_ = true;
            static_cast<void>(set_view_level(ctx, *want));  // draws the cursor cell again
            moving_view_ = false;
        }
        if (step == 0) {
            view_before_.reset();
        }
        draw_build_step(ctx);
        on_cursor(ctx, cursor_cell());
    }

    // The level a drag is given (DragRequest::height): only above ground, and not for removals.
    [[nodiscard]] int drag_height() const noexcept {
        return has_build_level() && build_step_ > 0 && !remove_mode() ? kGroundLevel + build_step_ : -1;
    }

    // The value box of the strip: the build level, green when it is not L00.
    void draw_build_step(WindowContext& ctx) {
        const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
        if (strip_.w <= 0 || font == nullptr) {
            return;
        }
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        ui::Canvas& c = desk.canvas();
        const std::int32_t x = strip_.x + 8 + kStripButtonW;
        const std::int32_t y = strip_.y + kStripRowY;
        const std::int32_t w = strip_.w - 16 - 2 * kStripButtonW;
        c.box(x + 1, y + 1, x + w - 2, y + 18, build_step_ == 0 ? ui::colour::white : kChosenFill);
        const std::string label = step_label(build_step_);
        ui::draw_text16(c, *font, label, x + ui::FmtRenderer::centred_text_offset(w, label.size()) + 1, y + 4,
                        ui::colour::black);
        desk.hover().resume(c, hovered);
    }

    // #360 (Modern, tunnel tool only): the selected variant's picture in the window is drawn mirrored while the preview
    // axis is the other one (kFirstHoverDir is the picture's own), so it shows the direction the tunnel will be built.
    // `mirrored_` is the hit-table entry flipped now (-1 = none). The pointer off the map keeps the state.
    void sync_tunnel_picture(WindowContext& ctx, std::optional<ScreenCell> cell) {
        if (tool() != 20 || !ctx.modern_ui()) {
            return;
        }
        if (remove_mode()) {
            set_picture_mirror(ctx, false);
            return;
        }
        if (!start_ && !cell) {
            return;
        }
        const int dir = start_ ? last_dir_of(tool()) : hover_dir(ctx, *cell);
        set_picture_mirror(ctx, ((dir % 4) + 4) % 4 != kFirstHoverDir);
    }

    void set_picture_mirror(WindowContext& ctx, bool want) {
        const int entry = 2 + variant_of(tool());
        if (mirrored_ >= 0 && (!want || mirrored_ != entry)) {
            flip_entry(ctx, static_cast<std::size_t>(mirrored_));
            mirrored_ = -1;
        }
        if (want && mirrored_ < 0) {
            flip_entry(ctx, static_cast<std::size_t>(entry));
            mirrored_ = entry;
        }
    }

    void flip_entry(WindowContext& ctx, std::size_t entry) {
        if (hit_tables().empty() || entry >= hit_tables().front().size()) {
            return;
        }
        const ui::HitEntry& e = hit_tables().front()[entry];
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        render::Framebuffer8& fb = desk.canvas().framebuffer();
        const std::int32_t x1 = std::max(e.x1, 0);
        const std::int32_t x2 = std::min(e.x2, fb.width() - 1);
        for (std::int32_t y = std::max(e.y1, 0); y <= e.y2 && y < fb.height(); ++y) {
            for (std::int32_t a = x1, b = x2; a < b; ++a, --b) {
                const std::uint8_t t = fb.at({a, y});
                fb.put({a, y}, fb.at({b, y}));
                fb.put({b, y}, t);
            }
        }
        desk.hover().resume(desk.canvas(), hovered);
    }

    [[nodiscard]] bool bridge() const noexcept {
        return track_tool() == tr::TrackTool::bridge_rail || track_tool() == tr::TrackTool::bridge_road;
    }
    // Directions of the preview's candidates: the axes (and diagonals for the rail bridge) with both senses.
    [[nodiscard]] std::vector<int> axis_candidates(int first) const {
        std::vector<int> out;
        for (int k = 0; k < 4; ++k) {
            const int d = (first + k) % 4;
            if (!axis_only() || d % 2 == 1) {
                out.push_back(d);
                out.push_back(d + 4);
            }
        }
        return out;
    }
    // Hover direction of the start ghost at `cell`: Classic the last drag's, Modern (#360) the manual choice (R) or the
    // axis whose line the build would accept from this cell (the last used one first).
    int hover_dir(WindowContext& ctx, ScreenCell cell) {
        int fallback = last_dir_of(tool());
        if (axis_only() && fallback % 2 == 0) {
            fallback = kFirstHoverDir;  // the last bridge drag was a rail diagonal; the road variant takes axes only
        }
        if (!ctx.modern_ui() || !(tunnel() || bridge()) || remove_mode()) {
            return fallback;
        }
        if (axis_override_ && axis_override_cell_ == cell) {
            return *axis_override_;
        }
        sim::cmd::TrackDrag cmd = drag_command(cell, cell);
        cmd.steps = 0;
        for (const int d : axis_candidates(fallback % 4)) {
            cmd.dir = d;
            if (ctx.check(cmd).ok()) {
                return d;
            }
        }
        return fallback;
    }

    [[nodiscard]] bool drag_follows_mouse() const noexcept override { return start_.has_value(); }
    [[nodiscard]] bool ctrl_removes() const noexcept override { return true; }
    [[nodiscard]] bool hover_removal_allowed() const noexcept override { return !start_.has_value(); }
    [[nodiscard]] bool slope_tool() const noexcept { return tool() == 0 || tool() == 5; }
    // #400: the tools with a build level (rail, road: L-3..L08; the bridge: L00..L08, a bridge is never underground).
    [[nodiscard]] bool has_build_level() const noexcept { return slope_tool() || tool() == 21; }
    [[nodiscard]] int slope_variant() const noexcept { return slope_tool() ? variant_of(tool()) : 0; }

    [[nodiscard]] tr::TrackTool track_tool() const noexcept {
        switch (tool()) {
            case 5:
                return tr::TrackTool::road;
            case 20:
                return variant_of(20) == 0 ? tr::TrackTool::tunnel_rail : tr::TrackTool::tunnel_road;
            case 21:
                return variant_of(21) == 0 ? tr::TrackTool::bridge_rail : tr::TrackTool::bridge_road;
            case 24:
                return tr::TrackTool::monorail;
            default:
                return tr::TrackTool::rail;
        }
    }
    [[nodiscard]] bool tunnel() const noexcept {
        return track_tool() == tr::TrackTool::tunnel_rail || track_tool() == tr::TrackTool::tunnel_road;
    }
    // The tunnel tool in a view above ground (no cut level): refused as in the original unless flexible tunnels
    // (#202, Modern) take the level from the ground under the drag's start.
    [[nodiscard]] bool tunnel_above_ground(WindowContext& ctx) const {
        if (!tunnel() || view_ <= kMaxTrackLevel) {
            return false;
        }
        const tr::Network* net = ctx.network();
        return net == nullptr || !tr::flexible_tunnels_on(net->rules);
    }
    [[nodiscard]] bool axis_only() const noexcept {
        const tr::TrackTool t = track_tool();
        return t == tr::TrackTool::road || t == tr::TrackTool::bridge_road || t == tr::TrackTool::tunnel_rail ||
               t == tr::TrackTool::tunnel_road;
    }

    // Modern (#328): the tunnel, bridge or ramp tool in remove mode takes the player's tunnel, bridge or ramp under
    // `cell` whichever rail / road variant is selected (the object's own tool rules and price). nullopt in Classic,
    // outside the remove mode, for a straight rail / road tool and for objects of another kind.
    [[nodiscard]] std::optional<sim::cmd::DemolishPlan> object_removal(WindowContext& ctx, ScreenCell cell) const {
        if (!ctrl_removes() || !remove_mode() || !ctx.hover_removal()) {
            return std::nullopt;
        }
        std::optional<sim::cmd::RemovalObject> object;
        if (tool() == 20) {
            object = sim::cmd::RemovalObject::tunnel;
        } else if (tool() == 21) {
            object = sim::cmd::RemovalObject::bridge;
        } else if (slope_variant() != 0) {
            object = sim::cmd::RemovalObject::ramp;
        }
        const tr::Network* net = ctx.network();
        const sim::GameState* state = ctx.game_state();
        if (!object || net == nullptr || state == nullptr) {
            return std::nullopt;
        }
        sim::cmd::DemolishPlan plan =
            sim::cmd::plan_object_removal(*net, *state, cell.x, cell.ys, view_level(ctx), *object,
                                          [&ctx](const sim::cmd::Command& c) { return ctx.check(c); });
        if (!plan.command) {
            return std::nullopt;
        }
        OA4_LOG_TRACE("app", "track tool {}: remove mode takes the own object at ({}, {}) whatever the variant: {}",
                      tool(), cell.x, cell.ys, sim::cmd::to_string(*plan.command));
        return plan;
    }

    void show_object_removal(WindowContext& ctx, ScreenCell cell, const sim::cmd::DemolishPlan& plan) {
        const std::vector<ScreenCell> cells = plan_cells(plan);
        show_outline(ctx, cells.empty() ? std::vector<ScreenCell>{cell} : cells);
        if (!plan.result.ok()) {
            show_price_dash(ctx);
        } else if (std::holds_alternative<sim::cmd::TrackSlope>(*plan.command)) {
            show_price(ctx, plan.result.amount, kSlopePriceWidth, kSlopeLastCell);
        } else {
            show_price(ctx, plan.result.price, kDragPriceWidth);
        }
        show_ghost(ctx, *plan.command, true, cells.empty() ? std::vector<ScreenCell>{cell} : cells);
    }

    [[nodiscard]] sim::cmd::TrackSlope slope_command(ScreenCell cell) const {
        return {.road = tool() == 5 ? 1 : 0,
                .variant = slope_variant(),
                .remove = remove_mode() ? 1 : 0,
                .x = cell.x,
                .ys = cell.ys,
                .view_level = view_,
                .connect = connect_ && !remove_mode() ? 1 : 0,
                .height = drag_height()};  // #401: a ramp without track at either end starts on the build level
    }

    // Optionen extras the tool follows (read on every move, so a change applies at once).
    void read_extras(WindowContext& ctx) {
        SystemServices* sys = ctx.system();
        connect_ = sys != nullptr && sys->settings().extras.auto_connect;
    }

    // `modern`: the remake's nearest-cell line (#232), so a vertical drag of road, road bridge and tunnel works.
    [[nodiscard]] sim::cmd::TrackDrag drag_command(ScreenCell start, ScreenCell target, bool modern = false) const {
        DragLine line = drag_line(start, target, axis_only(), modern);
        if (tunnel() && line.steps == 0) {
            line.dir = -1;  // 454e:0006 takes the tunnel's direction from start to end: none when the end is the start
        }
        if (modern && drag_axis_ && line.dir >= 0 && (tunnel() || bridge())) {
            // #360: the drag goes along the previewed axis; the sense is the one nearer to the pointer's.
            const int a = *drag_axis_ % 4;
            const auto gap = [&line](int d) { return std::min((d - line.dir + 8) % 8, (line.dir - d + 8) % 8); };
            line.dir = gap(a) <= gap(a + 4) ? a : a + 4;
        }
        return {.tool = static_cast<std::int32_t>(track_tool()),
                .remove = remove_mode() ? 1 : 0,
                .x = start.x,
                .ys = start.ys,
                .view_level = view_,
                .tunnel_level = std::min(view_, kMaxTrackLevel),
                .dir = line.dir,
                .steps = line.steps,
                .connect = connect_ && remove_mode() ? 1 : 0,
                .height = drag_height()};
    }

    // P2 hover ghost of the build mode (#31): the piece a press on `cell` starts the line with - the drag of length 0
    // the way of the tool's last drag (the tunnel: its whole extent that way), through the same track_drag command.
    // Nothing while the tunnel tool works above ground (the click is refused by the tool itself, see commit()).
    void show_start_ghost(WindowContext& ctx, ScreenCell cell) {
        if (!ctx.ghost_preview() || tunnel_above_ground(ctx)) {
            return;
        }
        sim::cmd::TrackDrag cmd = drag_command(cell, cell);
        cmd.dir = hover_dir(ctx, cell);
        cmd.steps = 0;
        show_ghost(ctx, cmd, false, {cell});
    }

    void preview(WindowContext& ctx, ScreenCell target) {
        view_ = view_level(ctx);
        const sim::cmd::TrackDrag cmd = drag_command(*start_, target, ctx.modern_ui());
        if (cmd.dir >= 0) {
            last_dir_of(tool()) = cmd.dir;
        }
        std::vector<ScreenCell> cells{*start_};
        if (cmd.dir >= 0) {
            for (int k = 1; k <= cmd.steps; ++k) {
                cells.push_back(step(*start_, cmd.dir, k));
            }
        }
        // 454e:184a: the drag shows as XOR lines on its level, not as cell outlines (verified: COMO, a horizontal
        // and a diagonal drag). The check gives the level (Result::index); a refused start draws nothing.
        const sim::cmd::Result r = ctx.check(cmd);
        show_outline(ctx, {});
        if (tunnel()) {
            show_lines(ctx, tunnel_line_pixels(ctx, cmd));
        } else if (r.reason != sim::cmd::Reason::start_refused && r.index >= 0 && cmd.dir >= 0) {
            show_lines(ctx, drag_line_pixels(ctx, *start_, cells.back(), r.index, tool() == 5));
        } else {
            show_lines(ctx, {});
        }
        // 454e:184a -> 22f8: the price of the line, cost + land of all its cells (also cells a bridge skips over land,
        // and when the cash is short: the click refuses then); a line ending on its start shows that cell's price.
        // The tunnel tool prices a line whose extent failed too (the build is refused when it ends; #322).
        if (r.ok() || r.reason == sim::cmd::Reason::cannot_afford ||
            (tunnel() && r.reason == sim::cmd::Reason::start_refused && r.price > 0)) {
            show_price(ctx, r.price, kDragPriceWidth);
        }
        if (cmd.dir < 0 && !remove_mode()) {
            show_start_ghost(ctx, *start_);  // no line yet: the start piece, as before the press
            return;
        }
        show_ghost(ctx, cmd, remove_mode(), cells);
    }

    // 454e:184a with the tunnel tool (verified: SEATTLE, level 2, the same line and price for three cursor ends on
    // one axis): the line runs between the ends of the tunnel extent, from the end in d to the end in d + 4 (the order
    // decides the line's pixels), also when the extent fails (then the drag is refused when it ends). Nothing above
    // ground (the view's level is no tunnel level) or when the start checks refuse.
    [[nodiscard]] std::vector<render::Point> tunnel_line_pixels(WindowContext& ctx,
                                                                const sim::cmd::TrackDrag& cmd) const {
        const tr::Network* net = ctx.network();
        if (net == nullptr || tunnel_above_ground(ctx)) {
            return {};
        }
        const std::optional<tr::TunnelPreview> line = tr::tunnel_preview(*net, {.tool = track_tool(),
                                                                                .remove = cmd.remove != 0,
                                                                                .x = cmd.x,
                                                                                .ys = cmd.ys,
                                                                                .view_level = cmd.view_level,
                                                                                .tunnel_level = cmd.tunnel_level,
                                                                                .dir = cmd.dir,
                                                                                .steps = cmd.steps});
        if (!line) {
            return {};
        }
        OA4_LOG_TRACE("app", "tunnel tool: line L {} from ({}, {}) to ({}, {}), extent {}", line->level, line->ahead.x,
                      line->ahead.y, line->back.x, line->back.y, line->valid ? "valid" : "refused");
        const int l = line->level;
        return drag_line_pixels(ctx, {line->ahead.x, line->ahead.y - 2 * l}, {line->back.x, line->back.y - 2 * l}, l,
                                false);
    }

    void commit(WindowContext& ctx, ScreenCell target) {
        view_ = view_level(ctx);
        const ScreenCell start = *start_;
        start_.reset();
        released_ = false;
        // 454e:1262 calls 22f8(0, ...) again after the drag: the price gives way to the dash, in the same 11 cells, so
        // nothing of the price is left beside it (#194).
        show_drag_dash(ctx);
        const sim::cmd::TrackDrag cmd = drag_command(start, target, ctx.modern_ui());
        if (cmd.dir < 0 && !remove_mode() && !tunnel()) {
            // The tunnel goes on: 454e:0006 refuses a drag without direction with (0x14, 0x28) (#232).
            OA4_LOG_DEBUG("app", "track tool {}: drag ended on its start cell; nothing to build", tool());
        } else if (tunnel_above_ground(ctx)) {
            // The tunnel works on the tunnel view's level; above ground it is outside 0..11: (0x14, 0x39) as the
            // start check of 3.8.2 shows it (the command cannot carry a level above 11).
            OA4_LOG_INFO("app", "tunnel tool: view level {} is above ground; refused", view_);
            ctx.message(0x14, 0x39);
        } else if (const std::optional<sim::cmd::PortalBuild> portal = portal_removal(ctx, start); portal) {
            build(ctx, *portal);  // #133: the rail tool's remove mode on a portal takes it away
        } else if (!explain_monorail_start(ctx, cmd) && !explain_bridge_start(ctx, cmd)) {
            const sim::cmd::Result r = build(ctx, cmd);
            if (r.ok() && offer_portal(ctx, cmd, r.index)) {
                return;  // the question is open over the map: the cursor is drawn again when it closes (on_resume)
            }
        }
        on_cursor(ctx, cursor_cell());
    }

    // #133: the portal removal a remove-mode click on screen cell `cell` issues: the rail tool, the switch on, and the
    // topmost track piece of the cell at or below the view's level is a portal. nullopt otherwise.
    [[nodiscard]] std::optional<sim::cmd::PortalBuild> portal_removal(WindowContext& ctx, ScreenCell cell) const {
        const tr::Network* net = ctx.network();
        if (track_tool() != tr::TrackTool::rail || !remove_mode() || net == nullptr ||
            !tr::player_portals_on(net->rules)) {
            return std::nullopt;
        }
        for (int l = std::min(view_, 11); l >= 0; --l) {
            const int y = cell.ys + 2 * l;
            if (!tr::MapLayers::inside(cell.x, y)) {
                continue;
            }
            const std::uint8_t t = net->map.track_sprite(cell.x, y, l);
            if (t == tr::kPortalPiece) {
                return sim::cmd::PortalBuild{.x = cell.x, .y = y, .level = l, .remove = 1};
            }
            if (t != tr::kNoSprite && net->tables.track_kind(t) != 0) {
                return std::nullopt;  // other track above: the drag decides
            }
        }
        return std::nullopt;
    }

    // #133: after a rail drag that was built, the question whether to open its end at the map edge as a portal.
    // True when the question opened.
    bool offer_portal(WindowContext& ctx, const sim::cmd::TrackDrag& cmd, int level) {
        const tr::Network* net = ctx.network();
        if (track_tool() != tr::TrackTool::rail || remove_mode() || net == nullptr ||
            !tr::player_portals_on(net->rules) || level < 0 || level > 11) {
            return false;
        }
        const ScreenCell end = cmd.dir >= 0 ? step({cmd.x, cmd.ys}, cmd.dir, cmd.steps) : ScreenCell{cmd.x, cmd.ys};
        const std::optional<tr::PortalSite> site =
            tr::drag_portal_site(*net, {cmd.x, cmd.ys + 2 * level}, {end.x, end.ys + 2 * level}, level);
        if (!site) {
            return false;
        }
        const std::int32_t fee = tr::portal_fee(net->rules, net->city.size_class);
        OA4_LOG_INFO("app", "rail tool: drag reached the map edge at ({}, {}) L{}; asking for a portal ({} units)",
                     site->x, site->y, site->level, fee);
        portal_site_ = site;
        *portal_yes_ = false;
        const Language lang = ctx.language();
        request_question({.lines = {text(Text::portal_question, lang),
                                    fill_text(text(Text::portal_cost, lang),
                                              {format_dm(static_cast<std::int64_t>(fee) * 10, lang)})},
                          .on_answer = [yes = portal_yes_](bool answer) { *yes = answer; }});
        if (!ctx.open_window("question")) {
            OA4_LOG_WARN("app", "rail tool: the question window did not open; no portal");
            portal_site_.reset();
            return false;
        }
        return true;
    }

    // Modern (#134): a monorail line can only start on monorail track or on the fifth track (platform 5) of a large
    // station expanded twice, at level 4 or higher (transport.md 3.8.2). The original refuses any other start with
    // the generic (0x14, 0x4F) "operation not possible" or the bridge text (0x14, 0x4E); Modern says what is needed
    // instead. The station case keeps the original's own text (0x17, 0x61, platform 5). True = refused and explained.
    bool explain_monorail_start(WindowContext& ctx, const sim::cmd::TrackDrag& cmd) {
        if (track_tool() != tr::TrackTool::monorail || remove_mode() || !ctx.modern_rules()) {
            return false;
        }
        const sim::cmd::Result r = ctx.check(cmd);
        if (r.reason != sim::cmd::Reason::start_refused || r.message_a != 0x14 ||
            (r.message_b != 0x4F && r.message_b != 0x4E)) {
            return false;
        }
        OA4_LOG_INFO("app", "monorail tool: start ({}, {}) refused ({:#x}, {:#x}); explained", cmd.x, cmd.ys,
                     r.message_a, r.message_b);
        // #199: with tweak.monorail_any_platform every track of an elevated station is a valid start.
        const tr::Network* net = ctx.network();
        const bool any = net != nullptr && tr::monorail_any_platform_on(net->rules);
        ctx.own_message_as(kSiteManager, text(any ? Text::monorail_start_any : Text::monorail_start, ctx.language()));
        return true;
    }

    // Modern (#194): the bridge tool's start check (transport.md 3.8.2) wants the clicked level to be free air at
    // level 4 or higher, i.e. a click on the end of an elevated line (the original refuses a click on the ground or the
    // water below with "the bridge must be elevated and over water", although the drag may well go out over the
    // water from there). Modern says where to click instead; Classic keeps the original's text.
    bool explain_bridge_start(WindowContext& ctx, const sim::cmd::TrackDrag& cmd) {
        const tr::TrackTool t = track_tool();
        if ((t != tr::TrackTool::bridge_rail && t != tr::TrackTool::bridge_road) || remove_mode() ||
            !ctx.modern_rules()) {
            return false;
        }
        const sim::cmd::Result r = ctx.check(cmd);
        if (r.reason != sim::cmd::Reason::start_refused || r.message_a != 0x14 || r.message_b != 0x4E) {
            return false;
        }
        OA4_LOG_INFO("app", "bridge tool: start ({}, {}) at view level {} refused ({:#x}, {:#x}); explained", cmd.x,
                     cmd.ys, cmd.view_level, r.message_a, r.message_b);
        ctx.own_message(text(Text::bridge_start, ctx.language()));
        return true;
    }

    // 454e:22f8 with all positions 0 for a straight drag: the dash in the price's own 11 cells.
    void show_drag_dash(WindowContext& ctx) { show_price_dash(ctx, kDigitsLastCell, kDragPriceWidth); }

    void cancel(WindowContext& ctx) {
        start_.reset();
        drag_axis_.reset();
        released_ = false;
        hide_outline(ctx);
    }

    std::optional<ScreenCell> start_{};
    std::optional<int> axis_override_{};  // #360: the preview axis (0..3) chosen with R at axis_override_cell_
    std::optional<ScreenCell> axis_override_cell_{};
    std::optional<int> drag_axis_{};  // #360: the axis the running drag is fixed to (0..3)
    int mirrored_ = -1;               // hit-table entry whose picture is drawn mirrored (#360), -1 = none
    bool released_ = false;
    bool skip_click_ = false;                      // the press and release of the question's button (on_resume)
    std::optional<tr::PortalSite> portal_site_{};  // #133: the cell the open question is about
    std::shared_ptr<bool> portal_yes_ = std::make_shared<bool>(false);  // its answer, set by the question window
    std::int32_t view_ = 15;
    bool connect_ = false;              // Optionen: auto-connect of slopes (off = the original)
    int build_step_ = 0;                // #400: the build level -3..8 (L-3..L08), 0 = L00; reset when the tool closes
    std::optional<int> view_before_{};  // #400: the view level before the build level cut or raised it
    bool moving_view_ = false;          // #400: set_build_step is moving the view (on_level must not follow it)
    bool follow_view_ = false;          // #400: the player moved the view under an underground build level
    render::Rect strip_{};              // #400: the build-level strip on the canvas (empty: none)
};

}  // namespace

void reset_track_tool_memory() noexcept {
    for (const int k : {0, 5, 20, 21}) {
        variant_of(k) = 0;
    }
    for (const int k : {0, 5, 20, 21, 24}) {
        last_dir_of(k) = kFirstHoverDir;
    }
}

}  // namespace oa4::app::tools

namespace oa4::app::factory {

std::unique_ptr<GameWindow> track_tools(const WindowEntry& entry) {
    switch (entry.event) {
        case 0x100:  // rail
        case 0x105:  // road
        case 0x114:  // tunnel
        case 0x115:  // bridge
        case 0x118:  // monorail
            return std::make_unique<tools::TrackToolWindow>(entry);
        default:
            return factory::tool_session(entry);
    }
}

}  // namespace oa4::app::factory
