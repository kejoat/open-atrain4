// GameApp: the right panel of the map windows (docs/spec/ui.md 4.4, formats/maps.md "Satellite map", "Camera
// limits"): satellite stages, map, bar and view marker, the pad and the movement index, the map-window windows
// (ANZEIGE, 180 degrees, EBENE, CODES), the dual view and SCHNELLGANG. Written from the spec (clean room, ADR 0009).
#include <algorithm>
#include <array>
#include <string>

#include "oa4/app/game_app.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/satellite.hpp"
#include "oa4/sim/commands/command.hpp"
#include "oa4/world/game_tables.hpp"

namespace oa4::app {
namespace {

constexpr std::array<std::int32_t, 3> kSatBoxRight{35, 75, 138};  // map box x2 by stage (DS:0x4850 patch)
constexpr int kFastForwardSpeed = 80;
constexpr std::int32_t kViewLeft = 32;  // DS:0xA0CC: left edge of a map window, also the screen origin x

[[nodiscard]] std::int32_t sat_box_right(int stage) noexcept {
    return kSatBoxRight[static_cast<std::size_t>(std::clamp(stage, 1, 3) - 1)];
}

}  // namespace

// --- geometry ---------------------------------------------------------------------------------------------------

std::int32_t GameApp::window_right_edge(int window) const noexcept {
    if (window == 1) {
        return split_;
    }
    return layout_.satellite_x + ui::satellite_panel_width(views_[0].stage);
}

PanelGeometry GameApp::panel_geometry(int window) const noexcept {
    const int stage = views_[static_cast<std::size_t>(window & 1)].stage;
    const std::int32_t right = window_right_edge(window);
    return {.x_sat = right - ui::satellite_panel_width(stage), .column = right - kPanelColumn, .stage = stage};
}

render::Rect GameApp::window_rect(int window) const noexcept {
    const render::Rect& v = layout_.map_view;
    if (window == 1) {
        return {kViewLeft, v.y, panel_geometry(1).x_sat - kViewLeft, v.h};
    }
    if (dual_) {
        return {split_, v.y, layout_.satellite_x - split_, v.h};  // 3df6:1ef0: window 0 starts at DS:0x0EA6
    }
    return v;
}

render::CameraBounds GameApp::window_bounds(int window) const noexcept {
    render::CameraLimitOptions o;
    o.single_window = !dual_;
    if (dual_ && window == 0) {
        // 1e19:0248: window 0 moves both x limits by -z * ((DS:0x2E46 + 6a1a:4B28) / 32), window 1's map box end.
        const PanelGeometry g1 = panel_geometry(1);
        o.dual_shift = g1.x_sat + sat_box_right(g1.stage);
    }
    return render::camera_limits(window_rect(window), views_[static_cast<std::size_t>(window & 1)].zoom, o);
}

render::MapViewport GameApp::window_viewport(int window) const noexcept {
    const MapWindowView& v = views_[static_cast<std::size_t>(window & 1)];
    const render::Rect rect = window_rect(window);
    render::Camera camera = window == 0 ? camera_ : v.camera;
    if (v.rotated) {
        camera = render::rotated_camera(camera, rect, v.zoom, window_bounds(window));  // 1177:0ea6
    }
    render::MapViewport vp = render::make_viewport(camera, rect, v.level, v.zoom, v.rotated);
    vp.origin = {kViewLeft, rect.y};  // both windows draw from (32, 16); the rectangle is only the clip
    return vp;
}

// --- drawing ----------------------------------------------------------------------------------------------------

void GameApp::draw_panel(int window, bool pictures) {
    if (!desk_) {
        return;
    }
    const PanelGeometry g = panel_geometry(window);
    const ui::CursorPause pause(*desk_);
    if (pictures) {  // 3df6:034e: MENUSAT<stage> and MENUSAT<A|B|C> (window 0's come with the frame)
        desk_->draw_picture("MENUSAT" + std::to_string(g.stage) + ".256", g.x_sat, 16);
        desk_->draw_picture(std::string{"MENUSAT"} + static_cast<char>('A' + g.stage - 1) + ".256", g.x_sat,
                            ui::kLowerPanelY);
    }
    MapWindowView& v = views_[static_cast<std::size_t>(window & 1)];
    if (res_.tables != nullptr && session_) {
        try {
            const render::SatelliteMap sat(res_.tables->satellite);
            const render::Camera& cam = window_camera(window);
            sats_[static_cast<std::size_t>(window & 1)].draw(canvas_, sat, session_->map_data(),
                                                             render::satellite_geometry(g.stage, {g.x_sat, 16}), v,
                                                             {cam.cell_x, cam.cell_y}, window_rect(window));
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "satellite of map window {} not drawn: {}", window, e.what());
        }
    }
    // 3df6:034e prints the movement index of window 1 in dual mode, of window 0 otherwise (1e19:0094(DS:0x0EAA)),
    // whichever panel is drawn.
    if (const formats::BitmapFont* font = desk_->resources().fonts.asc16l) {
        const int shown = dual_ ? 1 : 0;
        draw_movement_index(desk_->canvas(), *font, window_right_edge(shown),
                            views_[static_cast<std::size_t>(shown)].step);
    }
}

void GameApp::move_marker(int window) {
    if (!desk_ || (window == 1 && !dual_)) {
        return;
    }
    SatelliteView& sv = sats_[static_cast<std::size_t>(window & 1)];
    if (!sv.drawn()) {
        return;
    }
    const ui::CursorPause pause(*desk_);
    const MapWindowView& v = views_[static_cast<std::size_t>(window & 1)];
    const render::Camera& cam = window_camera(window);
    sv.move_marker(canvas_, {cam.cell_x, cam.cell_y}, v.sat_scroll, v.zoom, window_rect(window));
}

void GameApp::update_satellite_hover() {
    if (!desk_ || screen_ != Screen::map || fast_forward_) {
        return;
    }
    const render::Point cursor = desk_->input().position();
    // The rubber band (2844:0102) follows the cursor's motion: a resting cursor over the box (e.g. right after a
    // stage change or a click) shows no rectangle until it moves (capture panels/16); leaving the box erases it.
    const bool moved = !hover_cursor_ || *hover_cursor_ != cursor;
    hover_cursor_ = cursor;
    for (int w = 0; w < (dual_ ? 2 : 1); ++w) {
        SatelliteView& sv = sats_[static_cast<std::size_t>(w)];
        const bool inside = sv.drawn() && render::satellite_in_box(sv.geometry(), cursor);
        if ((!inside && !sv.hover_rect()) || (inside && !moved)) {
            continue;
        }
        const ui::CursorPause pause(*desk_);
        sv.hover(canvas_, inside ? std::optional<render::Point>{cursor} : std::nullopt,
                 views_[static_cast<std::size_t>(w)].zoom, window_rect(w));
    }
}

void GameApp::clear_satellite_hover() {
    if (!desk_) {
        return;
    }
    const ui::CursorPause pause(*desk_);
    for (SatelliteView& sv : sats_) {
        sv.clear_hover(canvas_);
    }
}

// --- events -----------------------------------------------------------------------------------------------------

void GameApp::camera_changed(int window, bool marker) {
    render::Camera& cam = window_camera(window);
    cam = render::clamp_camera(cam, window == 0 ? bounds() : window_bounds(1));
    map_dirty_ = true;
    if (marker) {
        move_marker(window);
    }
}

bool GameApp::panel_event(std::uint16_t code) {
    const std::optional<PanelAction> a = decode_panel_event(code, dual_);
    if (!a || screen_ != Screen::map || !session_) {
        return false;
    }
    const int w = a->window;
    MapWindowView& v = views_[static_cast<std::size_t>(w)];
    OA4_LOG_DEBUG("app", "right panel event {:#x}: window {} kind {} arg {}", code, w, static_cast<int>(a->kind),
                  a->arg);
    switch (a->kind) {
        case PanelAction::Kind::stage:
            if (apply_stage_event(v, static_cast<std::uint16_t>(a->arg))) {
                OA4_LOG_INFO("app", "satellite of map window {}: stage {}", w, v.stage);
                clear_satellite_hover();
                if (w == 0) {
                    full_redraw_ = true;  // 3df6:0096(0, 3): panel, satellite, view bounds and map
                } else {
                    redraw_dual_panel();  // 3df6:0096(1, 3): only window 1's panel and the views
                }
            }
            return true;
        case PanelAction::Kind::button:
            switch (a->arg) {
                case panel::display:
                case panel::rotate:
                case panel::level: {
                    panel_window_ = w;
                    const char* name = a->arg == panel::display
                                           ? "display_mode"
                                           : (a->arg == panel::rotate ? "view_rotate" : "view_level");
                    if (const WindowEntry* e = find_window(name)) {
                        clear_satellite_hover();
                        open_registered(*e);
                    }
                    return true;
                }
                case panel::codes:
                    if (const WindowEntry* e = find_window("online_codes")) {
                        clear_satellite_hover();
                        open_registered(*e);
                    }
                    return true;
                case panel::dual_on:
                    if (!dual_) {
                        set_dual(true);
                    }
                    return true;
                case panel::dual_off:
                    if (dual_) {
                        set_dual(false);
                    }
                    return true;
                case panel::fast:
                    start_fast_forward();
                    return true;
                default:
                    return true;
            }
        case PanelAction::Kind::split:
            // 1177:0bb4: DS:0x0EA6 +- 32 within 320..448, then window 1's panel and both views anew.
            split_ = std::clamp(split_ + a->arg * kSplitStep, kSplitMin, kSplitMax);
            OA4_LOG_INFO("app", "dual view split at x {}", split_);
            clear_satellite_hover();
            redraw_dual_panel();
            return true;
        case PanelAction::Kind::sat_map: {
            const SatelliteView& sv = sats_[static_cast<std::size_t>(w)];
            if (!sv.drawn()) {
                return true;
            }
            const int z = v.zoom == 2 ? 2 : 1;
            int adjust = 0;
            if (dual_ && w == 0) {
                const PanelGeometry g1 = panel_geometry(1);
                adjust = z * ((g1.x_sat + sat_box_right(g1.stage)) / 32);  // DS:0x9B72 / 32
            }
            const render::Point c = render::satellite_click_camera(
                sv.geometry(), v.sat_scroll, desk_->input().position(), window_rect(w), z, adjust);
            render::Camera& cam = window_camera(w);
            cam.cell_x = c.x;
            cam.cell_y = c.y;
            cam.offset = {};
            camera_changed(w, true);
            OA4_LOG_DEBUG("app", "satellite click: window {} camera ({}, {})", w, cam.cell_x, cam.cell_y);
            return true;
        }
        case PanelAction::Kind::sat_bar: {
            SatelliteView& sv = sats_[static_cast<std::size_t>(w)];
            if (!sv.drawn() || res_.tables == nullptr) {
                return true;
            }
            const int scroll =
                render::satellite_scroll_at(sv.geometry(), res_.tables->satellite, desk_->input().position().x);
            if (scroll != v.sat_scroll) {  // 3df6:1d02: rows and marker anew
                v.sat_scroll = scroll;
                const ui::CursorPause pause(*desk_);
                sv.clear_hover(canvas_);
                draw_panel(w, false);
            }
            return true;
        }
        case PanelAction::Kind::pad:
            if (w == 0) {
                static_cast<void>(scroller_.scroll_code(camera_, static_cast<std::uint16_t>(a->arg), bounds()));
            } else if (const std::optional<render::ScrollDir> dir =
                           render::scroll_dir_from_code(static_cast<std::uint16_t>(a->arg))) {
                v.camera = render::scroll_cells(v.camera, *dir, v.step, window_bounds(1));
            }
            camera_changed(w, true);  // 1e19:0104, then the marker (3df6:1e36, 2844:05be, 3df6:1092)
            return true;
        case PanelAction::Kind::step:
            if (apply_step_event(v, a->arg) && desk_) {
                if (w == 0) {
                    apply_scroll_options();
                }
                if (const formats::BitmapFont* font = desk_->resources().fonts.asc16l) {
                    const ui::CursorPause pause(*desk_);
                    const bool hovered = desk_->hover().suspend(desk_->canvas());
                    draw_movement_index(desk_->canvas(), *font, window_right_edge(w), v.step);
                    desk_->hover().resume(desk_->canvas(), hovered);
                }
            } else if (w == 0) {
                apply_scroll_options();
            }
            return true;
    }
    return false;
}

void GameApp::set_view_settings(int window, const WindowContext::MapViewSettings& s) {
    MapWindowView& v = views_[static_cast<std::size_t>(window & 1)];
    const bool zoom_changed = (s.zoom == 2 ? 2 : 1) != v.zoom;
    const bool changed = zoom_changed || s.rotated != v.rotated || s.level != v.level;
    if (!changed) {
        return;
    }
    OA4_LOG_INFO("app", "map window {}: zoom {} -> {}, 180 degrees {} -> {}, level {} -> {}", window, v.zoom, s.zoom,
                 v.rotated, s.rotated, v.level, s.level);
    v.zoom = s.zoom == 2 ? 2 : 1;
    v.rotated = s.rotated;
    v.level = std::clamp(s.level, 0, 15);
    if (window == 0) {
        zoom_level_ = {.zoom = v.zoom, .magnify = 1};
        scroller_.set_magnify(1);
    }
    render::Camera& cam = window_camera(window);
    cam = render::clamp_camera(cam, window == 0 ? bounds() : window_bounds(1));
    if (zoom_changed) {
        move_marker(window);  // 1177:0958: the marker first, then 1e19:0104 with 0x35
    }
    sync_view_level();
    redraw_map_view();  // the window's code redraws at once (the window above is drawn again by its owner)
}

void GameApp::set_dual(bool on) {
    OA4_LOG_INFO("app", "dual view {}", on ? "on" : "off");
    clear_satellite_hover();
    dual_ = on;
    if (on) {
        // 1177:0c38: window 1 starts with window 0's camera, zoom and level (its stage and scroll are kept).
        views_[1].camera = camera_;
        views_[1].zoom = views_[0].zoom;
        views_[1].level = views_[0].level;
        views_[1].rotated = false;
        zoom_level_.magnify = 1;  // remake extra: no magnified map in the dual view
        scroller_.set_magnify(1);
        redraw_dual_panel();  // 3df6:0096(1, 3): window 0's panel stays as it is
        return;
    }
    // 3df6:0096(0, 2): no panel is drawn, the views are (window 0 now covers window 1's place).
    relayout_map_windows();
    redraw_map_view();
    move_marker(0);
}

void GameApp::relayout_map_windows() {
    layout_ = ui::compute_map_screen_layout(canvas_.size(), views_[0].stage);
    if (dual_) {
        layout_.map_view = window_rect(0);
        views_[1].camera = render::clamp_camera(views_[1].camera, window_bounds(1));
    }
    camera_ = render::clamp_camera(camera_, bounds());
    map_hits_ = map_tables();
}

void GameApp::redraw_dual_panel() {
    if (!desk_) {
        full_redraw_ = true;
        return;
    }
    relayout_map_windows();
    draw_panel(1, true);
    redraw_map_view();
    move_marker(0);  // window 0's rectangle changed with the split (1177:0c10)
}

void GameApp::start_fast_forward() {
    if (fast_forward_ || !session_) {
        return;
    }
    fast_forward_ = true;
    fast_forward_speed_ = settings_.speed;
    static_cast<void>(window_context().issue(sim::cmd::SetFastForward{.on = 1}));
    settings_.speed = kFastForwardSpeed;  // 1177:0e0e: DS:0x0EC8 = speed + 1, speed 80
    OA4_LOG_INFO("app", "SCHNELLGANG on (speed {} -> {})", fast_forward_speed_, settings_.speed);
    clear_satellite_hover();
    if (const WindowEntry* e = find_window("fast_forward_banner")) {
        open_registered(*e);
    }
    if (desk_) {
        desk_->hide_cursor();  // the main loop hides the cursor every tick while it runs
    }
}

void GameApp::end_fast_forward() {
    if (!fast_forward_) {
        return;
    }
    fast_forward_ = false;
    settings_.speed = fast_forward_speed_;
    if (session_ && session_->state().fast_forward) {
        static_cast<void>(window_context().issue(sim::cmd::SetFastForward{.on = 0}));
    }
    OA4_LOG_INFO("app", "SCHNELLGANG off (speed {})", settings_.speed);
    if (desk_ && window_ctx_) {
        game_windows_.close(window_context(), "fast_forward_banner");
        desk_->show_cursor();
    }
    map_dirty_ = true;  // main loop image 0x1947: both map windows are drawn again
}

void GameApp::sync_view_level() {
    if (!session_) {
        return;
    }
    // City growth reads the level of the active window (5c31:0326: window 1 in dual mode); only below 3 it matters,
    // so the command is sent only when the effective value changes (journals of untouched games stay the same).
    const int level = views_[dual_ ? 1 : 0].level;
    const int effective = level < 3 ? level : 3;
    const int current = synced_view_level_ < 0 ? 3 : (synced_view_level_ < 3 ? synced_view_level_ : 3);
    if (effective != current) {
        static_cast<void>(window_context().issue(sim::cmd::SetViewLevel{.level = level}));
    }
    synced_view_level_ = level;
}

void GameApp::store_view_state() {
    if (!session_) {
        return;
    }
    session_->set_view(camera_);
    GameSession::MapWindows m;
    m.views = views_;
    m.views[0].camera = camera_;
    m.dual = dual_;
    m.split = split_;
    session_->set_map_windows(m);
}

}  // namespace oa4::app
