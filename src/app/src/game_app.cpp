#include "oa4/app/game_app.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <climits>
#include <cmath>
#include <exception>
#include <format>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/app/keymap.hpp"
#include "oa4/app/language_pack.hpp"
#include "oa4/app/news_notices.hpp"
#include "oa4/app/save_store.hpp"
#include "oa4/app/support_bundle.hpp"
#include "oa4/app/windows/options_layout.hpp"
#include "oa4/app/windows/question.hpp"
#include "oa4/app/windows/text_input.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/flic.hpp"
#include "oa4/render/map_palette.hpp"
#include "oa4/render/satellite.hpp"
#include "oa4/sim/bank.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/ui/number_print.hpp"
#include "oa4/world/game_tables.hpp"
#include "tools/building_tools.hpp"

namespace oa4::app {

namespace {

constexpr std::uint32_t kMaxTicksPerFrame = 2000;
constexpr int kPollsPerFrame = 8;           // the UI poll consumes one key per call
constexpr std::uint16_t kHoverInvert = 11;  // bars and panels: index inversion (ui.md 2.6 style 0)
constexpr int kOutsideBrightness = 50;      // % of the map screen around a modal screen with its own palette (Börse)

// Background ids of the remake windows (the original's ids stay below 2000).
constexpr std::int32_t kNoteId = 2000;
constexpr std::int32_t kBankId = 2001;
constexpr std::int32_t kReportId = 2002;
constexpr std::int32_t kRulesId = 2007;
constexpr std::int32_t kInfoId = 2008;

// Bank window buttons (economy.md 9.2/9.3: 0x3E8..0x3EF, plus a close button of the remake).
constexpr std::int32_t kBankTerm1 = 1000;
constexpr std::int32_t kBankLeft = 1003;
constexpr std::int32_t kBankRight = 1004;
constexpr std::int32_t kBankUp = 1005;
constexpr std::int32_t kBankDown = 1006;
constexpr std::int32_t kBankOk = 1007;
constexpr std::int32_t kBankClose = 1008;
constexpr int kBankDigits = 9;

constexpr std::int32_t pow10(int n) noexcept {
    std::int32_t v = 1;
    for (int i = 0; i < n; ++i) {
        v *= 10;
    }
    return v;
}

std::int64_t dm(std::int64_t units) noexcept {
    return static_cast<std::int64_t>(units) * 10;
}

}  // namespace

// The game windows' view of the app (windows/game_window.hpp).
// The System-menu windows' view of the app (windows/system_services.hpp).
class AppSystemServices final : public SystemServices {
public:
    explicit AppSystemServices(GameApp& app) : app_(app) {}

    Settings& settings() override { return app_.settings_; }
    void settings_changed() override { app_.settings_changed(); }
    void set_speed(int speed) override { app_.set_speed(speed); }
    void open_keybindings() override { static_cast<void>(app_.open_keybindings()); }
    void open_message_log() override { static_cast<void>(app_.open_message_log()); }
    void open_info_tool(int tool) override { app_.pending_info_tool_ = tool; }
    [[nodiscard]] std::vector<LanguagePackInfo> language_packs() const override {
        return list_language_packs(app_.config_.dirs.languages);
    }
    SystemUiState& ui_state() override { return app_.system_state_; }
    [[nodiscard]] render::Point menu_window_position(std::uint16_t item, render::Size size) const override {
        namespace sm = ui::system_menu;
        const render::Rect area = app_.screen_ == Screen::map
                                      ? app_.layout_.dialog_area
                                      : render::Rect{0, 0, ui::kClassicScreen.w, ui::kClassicScreen.h};
        if (item == 0) {
            return app_.window_position(size);  // banners and small dialogs: centred
        }
        render::Point at = app_.flow_.subwindow_position(item);
        if (item == sm::options) {
            // Classic only (Modern centres it, #147): the original's Optionen window sits at x 136, not at the menu's
            // x 240 (capture).
            at.x = area.x + 136;
            at.y = std::max(0, std::min(at.y, area.y + area.h - size.h));
        }
        // A window made taller by the remake's sections (Optionen) moves up so that it stays on the screen.
        if (at.y + size.h > area.y + area.h) {
            at.y = std::max(0, area.y + area.h - size.h);
        }
        return at;
    }
    void cover_system_menu() override { app_.flow_.cover(); }
    void request_quit() override {
        static_cast<void>(app_.record_replay());  // #266: the game ends with the program
        app_.snapshot_exit_frame();
        app_.flow_.request_quit();
    }
    void return_to_main_menu() override { app_.end_to_main_menu(); }
    [[nodiscard]] bool game_unsaved() const override { return app_.game_unsaved(); }
    [[nodiscard]] std::vector<render::Size> resolutions(const DisplaySettings& d) const override {
        return app_.resolutions(d);
    }
    void apply_display(const DisplaySettings& next) override { app_.apply_display(next); }
    [[nodiscard]] std::optional<int> display_confirm_seconds() const override { return app_.display_confirm_seconds(); }
    void confirm_display(bool keep) override { app_.confirm_display(keep); }
    [[nodiscard]] std::uint64_t display_generation() const override { return app_.display_generation_; }

private:
    GameApp& app_;
};

class AppWindowContext final : public WindowContext {
public:
    explicit AppWindowContext(GameApp& app) : app_(app), system_(app) {}

    ui::Desktop& desktop() override { return *app_.desk_; }
    GameSession* session() override { return app_.session_.get(); }
    [[nodiscard]] Language language() const override { return app_.language(); }
    [[nodiscard]] Language window_language(std::int64_t fmt_id) const override { return app_.window_language(fmt_id); }
    [[nodiscard]] int satellite_stage() const override { return app_.views_[0].stage; }
    [[nodiscard]] unsigned scenario() const override { return app_.session_ ? app_.session_->scenario() : 0; }
    [[nodiscard]] int panel_window() const override { return app_.panel_window_; }
    [[nodiscard]] int pick_window() const override { return app_.dual_ ? 1 : 0; }
    [[nodiscard]] std::int32_t panel_right_edge(int window) const override {
        return app_.screen_ == Screen::map ? app_.window_right_edge(std::clamp(window, 0, kMaxMapViews - 1)) : 640;
    }
    std::optional<MapViewSettings> map_view_settings(int window) override {
        if (app_.screen_ != Screen::map) {
            return std::nullopt;
        }
        const MapWindowView& v = app_.views_[GameApp::view_slot(window)];
        return MapViewSettings{.zoom = v.zoom, .rotated = v.rotated, .level = v.level};
    }
    [[nodiscard]] render::OverlayKind overlay_kind() const override {
        return app_.overlays_[GameApp::view_slot(app_.panel_window_)].kind();
    }
    void set_overlay_kind(render::OverlayKind kind) override { app_.set_overlay_kind(kind, app_.panel_window_); }
    void set_map_view_settings(int window, const MapViewSettings& settings) override {
        if (app_.screen_ == Screen::map && app_.desk_) {
            app_.set_view_settings(std::clamp(window, 0, kMaxMapViews - 1), settings);
        }
    }
    [[nodiscard]] render::Point bottom_bar_origin() const override {
        if (app_.screen_ != Screen::map) {
            return {};
        }
        return ui::bottom_bar_origin(app_.layout_);
    }
    [[nodiscard]] render::Point dialog_origin() const override {
        if (app_.screen_ != Screen::map) {
            return {};
        }
        return {app_.layout_.dialog_area.x, app_.layout_.dialog_area.y};
    }
    sim::cmd::Result issue(const sim::cmd::Command& command) override {
        if (!app_.session_) {
            OA4_LOG_WARN("app", "command {} without a game; refused", sim::cmd::to_string(command));
            return sim::cmd::Result{.reason = sim::cmd::Reason::unavailable};
        }
        const sim::cmd::Result result = app_.session_->simulation().execute_now(command);
        app_.drain_events();  // e.g. news 8 of a majority purchase: shown over the window, like the original
        return result;
    }
    void message(int speaker, int dialog) override {
        app_.queue_message(speaker, dialog);
        app_.pending_site_.reset();
    }
    void note_site(int x, int y, int level) override { app_.pending_site_ = LogSite{.x = x, .y = y, .level = level}; }
    void tool_chosen(int tool) override { app_.tool_chosen(tool); }
    [[nodiscard]] std::string exe_text(std::uint32_t ds) const override { return app_.exe_text(ds); }
    void own_message(const std::string& text) override { own_message_as(GameApp::kAdvisor, text); }
    void own_message_as(int speaker, const std::string& text) override {
        app_.queue_message(1000 + speaker, 0, text, true);
        if (app_.desk_ && app_.screen_ == Screen::title && !app_.notices_.empty() && app_.notices_.back().message) {
            app_.flow_.show_message(*app_.desk_, *app_.notices_.back().message);  // the title has no queue loop
            app_.notices_.pop_back();
        }
    }
    bool open_window(std::string_view name) override {
        const WindowEntry* e = find_window(name);
        if (e == nullptr) {
            OA4_LOG_ERROR("app", "window '{}' is not registered", name);
            return false;
        }
        return app_.open_registered(*e);
    }
    void open_legacy(LegacyWindow window) override { app_.open_legacy_window(window); }
    void redraw_map() override { app_.map_dirty_ = app_.screen_ == Screen::map; }
    void view_bounds_changed() override { app_.view_bounds_changed(); }
    [[nodiscard]] render::Rect map_view_rect() const override {
        return app_.screen_ == Screen::map ? app_.layout_.map_view : WindowContext::map_view_rect();
    }
    void play_sound(std::string_view clip) override { static_cast<void>(app_.audio_->play_clip(clip)); }
    audio::AudioService* audio() override { return app_.audio_.get(); }
    void set_palette(std::optional<PaletteChoice> palette) override { app_.palette_override_ = std::move(palette); }
    const formats::Palette* screen_palette() override {
        if (!app_.res_.palettes) {
            return nullptr;
        }
        const PaletteChoice pc = app_.palette();
        return app_.res_.palettes(pc.file, pc.bank);
    }
    bool render_map(render::Framebuffer8& fb, const render::MapViewport& view,
                    const render::MapViewState& state) override {
        if (app_.res_.painter == nullptr || !app_.session_) {
            return false;
        }
        app_.res_.painter->draw_with(fb, app_.session_->map_data(), view, state);
        return true;
    }
    SystemServices* system() override { return &system_; }
    [[nodiscard]] const VehicleTexts& vehicle_texts() const override { return app_.res_.vehicle_texts; }
    sim::cmd::Result check(const sim::cmd::Command& command) override {
        if (!app_.session_) {
            return sim::cmd::Result{.reason = sim::cmd::Reason::unavailable};
        }
        return app_.session_->simulation().check(command);
    }
    [[nodiscard]] const sim::city::City* city_model() override {
        return app_.session_ ? app_.session_->simulation().city() : nullptr;
    }
    [[nodiscard]] bool full_edge_hits() const override { return !app_.settings_.extras.classic_canvas; }
    [[nodiscard]] bool build_over_held() override { return app_.settings_.extras.build_over && app_.shift_held_; }
    [[nodiscard]] bool reserve_held() override {
        return app_.settings_.extras.reserve_buildings && !app_.settings_.extras.classic_canvas && app_.alt_held_;
    }
    [[nodiscard]] bool build_over_enabled() override { return app_.settings_.extras.build_over; }
    // A fix of the game's rules since #100 (fix.ui.boerse_refresh; vanilla rules in Classic).
    [[nodiscard]] bool boerse_refresh() override { return app_.session_ && app_.session_->rules().fix.boerse_refresh; }
    [[nodiscard]] bool demolish_tool() override { return !app_.settings_.extras.classic_canvas; }
    [[nodiscard]] bool modern_rules() override { return !app_.settings_.extras.classic_canvas; }
    [[nodiscard]] bool better_menus() override {
        return app_.settings_.extras.better_menus && !app_.settings_.extras.classic_canvas &&
               app_.screen_ == Screen::map;
    }
    [[nodiscard]] bool modern_ui() override { return !app_.settings_.extras.classic_canvas; }
    [[nodiscard]] std::string fast_forward_label() override {
        return app_.fast_forward_ && !app_.settings_.extras.classic_canvas ? turbo_label(app_.turbo_step_)
                                                                           : std::string{};
    }
    [[nodiscard]] std::int32_t menu_right() override { return app_.left_menu_right(); }
    [[nodiscard]] std::vector<render::Rect> ui_overlay_rects() override { return app_.map_ui_overlay_rects(); }
    void menu_tables(std::vector<const ui::HitTable*>& out) override {
        app_.left_menu_hits_ =
            ui::left_panel_hits(app_.layout_, app_.settings_.quick_menu, !app_.settings_.extras.classic_canvas,
                                !app_.settings_.extras.classic_canvas);
        out.push_back(&app_.left_menu_hits_);
    }
    void menu_click(std::uint16_t code) override {
        app_.note_left_panel_event(code);
        if (!app_.learning_refuses(code) && !app_.game_windows_.offer(*this, code)) {
            app_.dispatch(code);
        }
    }
    void panel_tables(std::vector<const ui::HitTable*>& out) override {
        // map_tables(): top bar, bottom bar, left panel, then the right panels (window 1's only in the dual view).
        constexpr std::size_t kFirstPanel = 3;
        const std::size_t count = app_.dual_ ? 2 : 1;
        for (std::size_t i = kFirstPanel; i < kFirstPanel + count && i < app_.map_hits_.size(); ++i) {
            out.push_back(&app_.map_hits_[i]);
        }
    }
    [[nodiscard]] bool tool_panel_accepts(std::uint16_t code) override { return app_.tool_panel_accepts(code); }
    void tool_panel_event(std::uint16_t code) override { app_.tool_panel_event(code); }
    void flush_screen_redraw() override {
        if (app_.screen_ == Screen::map && app_.full_redraw_) {
            app_.draw_full_map_screen();
        }
    }
    [[nodiscard]] bool hover_removal() override { return !app_.settings_.extras.classic_canvas; }
    [[nodiscard]] bool remove_key_held() override { return !app_.settings_.extras.classic_canvas && app_.ctrl_held_; }
    std::optional<render::MapViewport> map_viewport() override {
        if (app_.screen_ != Screen::map) {
            return std::nullopt;
        }
        // Zoom and magnification as drawn; in the dual view the window the original picks in (window 1, ui.md 4.4.2),
        // in Modern the view under the mouse (#187).
        return app_.pick_viewport();
    }
    std::vector<render::Rect> map_pick_rects() override {
        std::vector<render::Rect> out;
        if (app_.screen_ == Screen::map && app_.dual_ && !app_.settings_.extras.classic_canvas) {
            for (int w = 0; w < app_.map_views(); ++w) {
                out.push_back(app_.window_rect(w));
            }
        }
        return out;
    }
    render::Magnifier map_magnifier() override { return app_.magnifier(); }
    void paint_map(render::Rect clip) override {
        if (!app_.desk_ || app_.screen_ != Screen::map) {
            return;
        }
        // The tools work in window 1 in the dual view (ui.md 4.4.2), in Modern in any view (#187): the split views'
        // parts of the clip are drawn again.
        for (int w = 1; w < app_.map_views(); ++w) {
            const render::Rect part = render::intersect(app_.window_rect(w), clip);
            if (!part.empty() && app_.res_.painter != nullptr && app_.session_) {
                const ui::CursorPause pause(*app_.desk_);
                const bool hovered = app_.desk_->hover().suspend(app_.desk_->canvas());
                render::MapViewport view = app_.window_viewport(w);
                view.redraw = part;
                app_.canvas_.fill_rect(part, 0);
                app_.res_.painter->draw(app_.canvas_, app_.session_->map_data(), view);
                app_.game_windows_.map_part_redrawn(*this, part);  // the Umsatz bar over window 1 (#188)
                app_.draw_quick_note(part);
                app_.desk_->hover().resume(app_.desk_->canvas(), hovered);
            }
        }
        const render::Rect& v = app_.layout_.map_view;  // canvas pixels, also when magnified
        const std::int32_t x1 = std::max(v.x, clip.x);
        const std::int32_t y1 = std::max(v.y, clip.y);
        const std::int32_t x2 = std::min(v.x + v.w, clip.x + clip.w);
        const std::int32_t y2 = std::min(v.y + v.h, clip.y + clip.h);
        if (x2 <= x1 || y2 <= y1) {
            return;
        }
        const render::Rect part{x1, y1, x2 - x1, y2 - y1};
        const ui::CursorPause pause(*app_.desk_);
        const bool hovered = app_.desk_->hover().suspend(app_.desk_->canvas());
        app_.paint_map_part(part);
        if (y2 > app_.layout_.bottom_row.y) {
            ui::draw_bottom_bar(*app_.desk_, app_.layout_);  // widescreen: the view runs under the bar
        }
        // On a widescreen canvas the view runs under the Umsatz bar: a build's redraw painted over it, so it is drawn
        // again (#188). Classic ends the view above the bar.
        app_.game_windows_.map_part_redrawn(*this, part);
        app_.desk_->hover().resume(app_.desk_->canvas(), hovered);
    }
    [[nodiscard]] const world::GameTables* game_tables() const override { return app_.res_.tables; }
    [[nodiscard]] std::filesystem::path export_dir() const override { return app_.config_.dirs.root / "export"; }

    bool ghost_preview() override { return app_.settings_.extras.ghost_preview; }
    std::optional<MapPreview> preview_map(const sim::cmd::Command& command, bool free, render::Rect clip) override {
        if (!app_.session_ || app_.res_.painter == nullptr || app_.screen_ != Screen::map) {
            return std::nullopt;
        }
        GameSession::MapAfter r = app_.session_->preview_map(command, free);
        MapPreview p;
        p.result = r.result;
        if (r.after) {
            const world::MapData before = app_.session_->map_data();
            MapPainter* painter = app_.res_.painter;
            render_preview(p, before, *r.after, app_.pick_viewport(), app_.magnifier(), clip,
                           [painter](render::Framebuffer8& fb, const world::MapData& map,
                                     const render::MapViewport& view) { painter->draw(fb, map, view); });
        }
        return p;
    }
    std::optional<MapPreview> preview_network(const std::function<void(sim::transport::Network&)>& change,
                                              render::Rect clip) override {
        if (!app_.session_ || app_.res_.painter == nullptr || app_.screen_ != Screen::map) {
            return std::nullopt;
        }
        const std::optional<world::MapData> after = app_.session_->preview_network(change);
        if (!after) {
            return std::nullopt;
        }
        MapPreview p;
        const world::MapData before = app_.session_->map_data();
        MapPainter* painter = app_.res_.painter;
        render_preview(p, before, *after, app_.pick_viewport(), app_.magnifier(), clip,
                       [painter](render::Framebuffer8& fb, const world::MapData& map, const render::MapViewport& view) {
                           painter->draw(fb, map, view);
                       });
        return p;
    }
    std::optional<MapPreview> reservation_preview(render::Rect clip) override {
        const sim::city::City* model = city_model();
        const sim::GameState* state = game_state();
        if (model == nullptr || state == nullptr || model->state.reservations.empty()) {
            return std::nullopt;
        }
        return preview_network(
            [model, state](sim::transport::Network& net) {
                // Copies: every reserved building is built as the free click would (display only, transport.md 3.8.5i).
                sim::city::City city = *model;
                city.net = &net;
                city.rng = nullptr;
                sim::GameState copy = *state;
                sim::city::sketch_reservations(city, copy);
            },
            clip);
    }
    bool super_project_map() override { return app_.settings_.extras.project_map; }
    bool super_project_build_over() override { return app_.settings_.extras.sp_build_over; }
    bool station_rails() override { return app_.settings_.extras.station_rails; }

    void draw_map_preview(render::Rect rect, render::Point camera, render::Point shift) override {
        if (app_.res_.painter == nullptr || !app_.session_) {
            return;
        }
        render::MapViewport view;
        view.cell_x = camera.x;
        view.cell_y = camera.y;
        view.origin = {view.origin.x + shift.x, view.origin.y + shift.y};
        view.redraw = rect;  // window 0's origin (32, 16): the camera puts the site into the rectangle (152e:0330)
        view.portal_tunnels = !app_.settings_.extras.classic_canvas;  // #133
        OA4_LOG_DEBUG("app", "map preview: camera ({}, {}) into {}x{} at ({}, {})", camera.x, camera.y, rect.w, rect.h,
                      rect.x, rect.y);
        app_.canvas_.fill_rect(rect, 0);
        app_.res_.painter->draw(app_.canvas_, app_.session_->map_data(), view);
    }

    // 3df6:0e56: like the satellite rows, but the colour carried into an odd row's first pixel is the last colour of
    // the previous odd row (the variable is never reset) and there is no frame.
    void draw_overview(render::Rect rect, int first_column) override {
        if (app_.res_.tables == nullptr || !app_.session_) {
            return;
        }
        const render::SatelliteMap sat(app_.res_.tables->satellite);
        const world::MapData map = app_.session_->map_data();
        std::uint8_t carried = 0;
        const auto put = [&](std::int32_t x, std::int32_t y, std::uint8_t v) {
            if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h) {
                app_.canvas_.put({x, y}, v);
            }
        };
        for (int r = render::kSatelliteFirstRow; r < render::kSatelliteRowEnd; ++r) {
            const std::int32_t y = rect.y + r - render::kSatelliteFirstRow;
            for (int g = 0; g < 64; g += 4) {
                std::array<std::uint8_t, 4> c{};
                for (std::size_t i = 0; i < c.size(); ++i) {
                    const int column = first_column + g + static_cast<int>(i);
                    c[i] = column < world::kMapSize ? sat.cell_colour(map, column, r) : render::kSatelliteNoColour;
                }
                const std::int32_t x = rect.x + 2 * g;
                const bool odd = (r & 1) != 0;
                const std::array<std::uint8_t, 8> px =
                    odd ? std::array<std::uint8_t, 8>{carried, c[0], c[0], c[1], c[1], c[2], c[2], c[3]}
                        : std::array<std::uint8_t, 8>{c[0], c[0], c[1], c[1], c[2], c[2], c[3], c[3]};
                for (std::size_t i = 0; i < px.size(); ++i) {
                    put(x + static_cast<std::int32_t>(i), y, px[i]);
                }
                if (odd) {
                    carried = c[3];
                }
            }
        }
    }

    void centre_map(int x, int y, int level) override {
        const render::Rect view = app_.layout_.map_view;
        app_.camera_.cell_x = x - (view.w / 32) / 2;
        app_.camera_.cell_y = y - (view.h / 8) / 2 - 2 * level;
        app_.camera_.offset = {};
        app_.camera_ = render::clamp_camera(app_.camera_, app_.bounds());
        app_.map_dirty_ = app_.screen_ == Screen::map;
        if (app_.desk_ && app_.screen_ == Screen::map) {
            app_.move_marker(0);
        }
        OA4_LOG_INFO("app", "map view moved to the site ({}, {}) level {}: camera ({}, {})", x, y, level,
                     app_.camera_.cell_x, app_.camera_.cell_y);
    }

    void follow_vehicle(int x, int y, int level) override { follow_vehicle_in(0, x, y, level); }
    void follow_vehicle_in(int window, int x, int y, int level) override {
        if (app_.screen_ != Screen::map || window < 0 || window >= app_.map_views()) {
            return;
        }
        // 1177:2f66 (follow_cell): the window's l..r and zoom, the shared t..b (window 0's); the map is redrawn
        // and the marker moved only when the view moved.
        const render::Rect view = app_.window_rect(window);
        const int z = app_.views_[GameApp::view_slot(window)].zoom == 2 ? 2 : 1;
        render::Camera& now = app_.window_camera(window);
        render::Camera cam = now;
        const render::Point cell = follow_cell(view, app_.window_rect(0).h, z, x, y, level);
        cam.cell_x = cell.x;
        cam.cell_y = cell.y;
        cam.offset = {};
        cam = render::clamp_camera(cam, window == 0 ? app_.bounds() : app_.window_bounds(window));
        if (cam == now) {
            return;
        }
        now = cam;
        app_.map_dirty_ = true;
        if (app_.desk_) {
            app_.move_marker(window);  // 1177:30dc
        }
        OA4_LOG_INFO("app", "map window {} follows the vehicle at ({}, {}) level {}: camera ({}, {})", window, x, y,
                     level, cam.cell_x, cam.cell_y);
    }
    [[nodiscard]] std::optional<PanelPlace> split_panel(int window) const override {
        if (app_.screen_ != Screen::map || window < 1 || window >= app_.map_views()) {
            return std::nullopt;
        }
        return PanelPlace{.x_sat = app_.panel_geometry(window).x_sat,
                          .stage = app_.views_[GameApp::view_slot(window)].stage};
    }

private:
    GameApp& app_;
    AppSystemServices system_;
};

GameApp::GameApp(AppResources resources, AppConfig config, Settings settings)
    : res_(resources),
      config_(std::move(config)),
      settings_(settings),
      data_ui_(resources.ui),
      data_clock_(resources.clock_names),
      audio_(std::make_unique<audio::SoundBoard>(res_.sounds, res_.audio_out)),
      window_ctx_(std::make_unique<AppWindowContext>(*this)),
      new_rules_(settings.rules),
      new_fixes_profile_(settings.fixes_profile) {
    audio_->set_mod_sounds(res_.mod_sounds);
    audio_->set_volumes(settings_.music_volume, settings_.effects_volume);
    audio_->set_music_source(settings_.music_source, settings_.extras.classic_canvas);
    apply_key_overrides();
    announced_language_ = language();
    sync_texts();
    reset_flow();
    apply_scroll_options();
    apply_accessibility();
}

GameApp::~GameApp() {
    set_key_overrides({});        // the key table is process-wide: the next app starts from its own settings
    set_language_pack_texts({});  // so are the language pack and the overlay colours
    render::set_overlay_colour_blind(false);
    ui::set_compact_money(nullptr);  // the process-wide printer choice ends with the app (frame_inner sets it)
}

WindowContext& GameApp::window_context() noexcept {
    return *window_ctx_;
}

Language GameApp::language() const noexcept {
    return settings_.language.value_or(config_.edition_language);
}

const OriginalTexts* GameApp::wanted_texts() const noexcept {
    const OriginalTexts* t = res_.other_texts;
    if (t == nullptr || classic_menu() || t->language != language()) {
        return nullptr;  // Classic shows the data as imported, pixel for pixel
    }
    return t;
}

Language GameApp::window_language(std::int64_t fmt_id) const noexcept {
    const OriginalTexts* t = wanted_texts();
    return t != nullptr && t->window_translated(fmt_id) ? t->language : config_.edition_language;
}

void GameApp::sync_texts() {
    const OriginalTexts* want = wanted_texts();
    if (texts_synced_ && want == shown_texts_) {
        return;
    }
    texts_synced_ = true;
    shown_texts_ = want;
    // An edition's DIALH / PNAME take the same way as the data's (resolve -> ui::resolve_message), so the message
    // buffer rules of the original (Modern's fix for long texts, #160) apply to them as well; Classic never gets here
    // with other texts.
    res_.ui.fmt = want != nullptr ? &want->fmt : data_ui_.fmt;
    res_.ui.dial = want != nullptr && want->dial ? &*want->dial : data_ui_.dial;
    res_.ui.pname = want != nullptr && want->pname ? &*want->pname : data_ui_.pname;
    res_.clock_names = want != nullptr && want->clock ? *want->clock : data_clock_;
    if (desk_ && res_.ui.fmt != nullptr) {
        desk_->set_texts(res_.ui.fmt, res_.ui.dial, res_.ui.pname);
    }
    drawn_hour_ = 0xFFFF;  // the clock's day and month names
    if (want != nullptr) {
        OA4_LOG_INFO("app", "original windows in {} ({}{}): {} of {} A4.FMT windows", language_code(want->language),
                     text_source_name(want->source), want->edition.empty() ? "" : " " + want->edition,
                     want->translated_count(), want->windows.size());
    } else {
        OA4_LOG_INFO("app", "original windows in the data's language ({})", language_code(config_.edition_language));
    }
}

void GameApp::announce_missing_texts() {
    const Language now = language();
    if (now == announced_language_) {
        return;
    }
    announced_language_ = now;
    const OriginalTexts* t = res_.other_texts;
    const bool complete =
        now == config_.edition_language || (t != nullptr && t->language == now && t->source == TextSource::edition);
    if (!complete) {
        OA4_LOG_INFO("app", "menus in {}: no imported edition in that language, a note is shown", language_code(now));
        notify(Text::texts_missing);
    }
}

void GameApp::reset_flow() {
    flow_ = ui::TitleFlow{};
    flow_.on_item = [this](ui::TitleFlow&, ui::Desktop&, std::uint16_t c) { on_menu_item(c); };
    flow_.list_rows = [this](std::uint16_t item) { return list_rows(item); };
    flow_.list_hover = [this](std::size_t entry, std::uint16_t item) { show_map_preview(entry, item); };
    flow_.list_drive = [this](std::uint16_t item) { return list_drive(item); };
    flow_.list_decorate = [this](ui::Desktop& desk, std::uint16_t item, std::size_t first,
                                 std::span<const render::Rect> rows) { decorate_slot_list(desk, item, first, rows); };
    flow_.on_list_open = [this](std::uint16_t item) {
        if (item == ui::system_menu::new_game) {
            drive_ = 0;  // the new-game list starts at the CD's drive (DS:0x255C), here the preferred edition's
        }
        // Remake extra (ui.md 5.4): outside Classic a list with more than ten entries grows to the canvas height,
        // keeping the bottom bar's 32 rows free; Classic keeps the original's ten rows.
        flow_.list_max_rows =
            settings_.extras.classic_canvas ? ui::system_menu::list_rows : ui::system_menu::list_max_rows;
        flow_.list_bottom = canvas_.size().h - 32;
        flow_.list_shrink = !settings_.extras.classic_canvas && item == ui::system_menu::load_game;  // #334
        // #372: the Modern save and load windows are wider where the canvas has room (the name and the time fit).
        flow_.list_widen = !settings_.extras.classic_canvas && item != ui::system_menu::new_game ? 160 : 0;
        flow_.list_right = canvas_.size().w - 8;
        load_view_ = LoadView::players;
    };
    flow_.on_quit = [this](ui::TitleFlow&, ui::Desktop&) { on_menu_item(ui::system_menu::quit); };
    flow_.has_game = screen_ == Screen::map && session_ != nullptr;
    // Message-box voices: voice_play clears DS:0x2561 when it plays (sound on) and sets it when Esc / a right click
    // stops the clip; the news picture show reads it (ui.md 3.1).
    const ui::VoiceHooks inner = audio_->voice_hooks();
    ui::VoiceHooks voice = inner;
    voice.start = [this, inner](const std::string& clip) {
        if (settings_.effects_volume > 0) {
            voice_aborted_ = false;
        }
        inner.start(clip);
    };
    voice.stop = [this, inner] {
        inner.stop();
        voice_aborted_ = true;
    };
    flow_.voice = voice;
    picture_voice_ = voice;
    update_menu_items();
}

void GameApp::update_menu_items() {
    namespace sm = ui::system_menu;
    flow_.message_one_click = settings_.extras.one_click_messages;  // the next message box reads it
    flow_.german_picture = config_.edition_language == Language::de;
    flow_.extras.clear();
    flow_.hidden_items = 0;
    if (classic_menu()) {
        return;  // owner decision 2026-12-06 / #87: the Classic System menu has only the original's rows
    }
    flow_.extras = {{sm::bug_fixes, t(Text::bug_fixes)},
                    {sm::gameplay_tweaks, t(Text::gameplay_tweaks)},
                    {sm::mods, t(Text::mods)}};
    // The log and the lists of the running game are buttons of the INFORMATION window since #314.
    if (screen_ == Screen::title) {
        // Map editor entry (M9.3, owner decision E1): only on the title screen, no game is running there.
        // The recorded games (#266): only while some exist, so a fresh install keeps its short menu.
        if (has_replays(config_.dirs.replays_folder())) {
            flow_.extras.push_back({sm::replay_view, t(Text::replay_view), sm::quit});
        }
        flow_.extras.push_back({sm::map_editor, t(Text::map_editor)});
        // Start again in Classic mode (owner request 2026-12-06): only in the remake (the Classic title has no
        // remake rows at all), directly above Beenden.
        flow_.extras.push_back({sm::classic_restart, t(Text::classic_restart), sm::quit});
        // The rows that do nothing without a game are not shown (issue #76; the original has no boxes for them).
        flow_.hidden_items = static_cast<std::uint8_t>(ui::menu_item_bit(sm::save_game) | ui::menu_item_bit(sm::info) |
                                                       ui::menu_item_bit(sm::pause_program));
    }
}

bool GameApp::classic_menu() const noexcept {
    return settings_.extras.classic_canvas;
}

bool GameApp::wants_classic_canvas() const noexcept {
    return screen_ == Screen::title || settings_.extras.classic_canvas;
}

const formats::IndexedImage* GameApp::edge_fill_picture() {
    if (settings_.extras.classic_canvas || !desk_ || video_ || form_) {  // always on in Modern (#102)
        return nullptr;
    }
    if (screen_ == Screen::map) {
        // The intro picture shown alone at the window height (focus view, #110): its fill in the window's bars, as
        // the canvas around it has (cover_outside).
        return picture_show_.is_open() && intro_outside_ && outside_edge_fill_ && focus_view() ? outside_picture_
                                                                                               : nullptr;
    }
    if (screen_ != Screen::title || picture_show_.is_open() || palette_override_) {
        return nullptr;
    }
    ui::PictureSource* pictures = desk_->resources().pictures;
    const formats::IndexedImage* p = pictures != nullptr ? pictures->picture(kIntroPicture) : nullptr;
    const render::Size classic{ui::kClassicScreen.w, ui::kClassicScreen.h};
    if (p == nullptr || canvas_.size() != classic ||
        render::Size{static_cast<std::int32_t>(p->width), static_cast<std::int32_t>(p->height)} != classic) {
        return nullptr;
    }
    return p;
}

ui::InputRouter& GameApp::input() {
    return desk_ ? desk_->input() : idle_input_;
}

bool GameApp::modal_open() const noexcept {
    return help_.is_open() || keybind_.is_open() || log_window_.is_open() || insight_.is_open() || flow_.active() ||
           windows_.is_open() || game_windows_.modal_open() || !notices_.empty() || picture_show_.is_open() ||
           !mod_dialogs_.empty();
}

std::size_t GameApp::pending_messages() const noexcept {
    return static_cast<std::size_t>(
        std::ranges::count_if(notices_, [](const Notice& n) { return n.message.has_value(); }));
}

std::vector<ui::ResolvedMessage> GameApp::queued_messages() const {
    std::vector<ui::ResolvedMessage> out;
    for (const Notice& n : notices_) {
        if (n.message) {
            out.push_back(*n.message);
        }
    }
    return out;
}

std::string_view GameApp::window_name() const noexcept {
    if (windows_.window() != nullptr) {
        return windows_.window()->name;
    }
    return game_windows_.top_name();
}

std::optional<render::DialogZoom> GameApp::dialog_zoom() const {
    // Larger text (#286): Modern, on the map screen, a modal dialog (every window saved since the last frame without
    // one) that fits twice as big; pictures and videos shown alone, and windows that are too large, stay as they are.
    if (!settings_.extras.larger_text || settings_.extras.classic_canvas || !desk_ || screen_ != Screen::map ||
        video_ || form_ || !modal_open() || focus_view()) {
        return std::nullopt;
    }
    const render::Rect area = desk_->stack().footprint_since(modal_base_);
    return render::plan_dialog_zoom(canvas_.size(), area, kLargerTextScale);
}

void GameApp::set_canvas(render::Size size) {
    size.w = std::max(size.w, ui::kClassicScreen.w);
    size.h = std::max(size.h, ui::kClassicScreen.h);
    if (desk_ && canvas_.size() == size) {
        return;
    }
    OA4_LOG_INFO("app", "canvas {}x{} ({})", size.w, size.h, screen_ == Screen::title ? "title" : "map screen");
    canvas_.resize(size);
    rebuild_desktop();
}

void GameApp::rebuild_desktop() {
    modal_base_ = 1;  // the new desktop's stack counts from 1 again
    const render::Size size = canvas_.size();
    const render::Point cursor = desk_ ? desk_->input().position() : render::Point{420, 300};
    // A settings page sized for the old canvas opens again at the new size (#158); the rule page keeps its state.
    Reopen reopen = Reopen::none;
    if (desk_ && screen_ == Screen::map) {
        if (windows_.window() != nullptr && windows_.window()->name == "rules" && rules_window_) {
            reopen = Reopen::rules;
        } else if (game_windows_.top_name() == "options") {
            reopen = flow_.covered() ? Reopen::options_over_menu : Reopen::options;
        }
    }
    desk_ = std::make_unique<ui::Desktop>(canvas_, res_.ui, res_.cursor);
    if (hd_on_) {
        layers_.reset(size);
        desk_->canvas().set_layers(&layers_);
    }
    hd_map_scale_ = 1;
    hd_map_tried_ = 1;
    // Classic keeps the original driver range (x 1..638, y 1..462, ui.md 4.1); widescreen reaches every pixel.
    desk_->input().set_range(ui::mouse_range(size));
    desk_->input().set_position(cursor);
    // Saved backgrounds belong to the old canvas: menus and windows are dropped, the screen is drawn again. A mod's
    // dialog waits to be shown again (its script still waits for the answer).
    if (shown_mod_dialog_) {
        mod_dialogs_.push_front(shown_mod_dialog_->dialog);
        shown_mod_dialog_.reset();
    }
    windows_ = WindowHost{};
    help_.drop();
    log_window_.drop();
    keybind_.drop();
    insight_.drop();
    game_windows_.drop();
    level_peek_.reset();
    quick_note_.clear();
    view_cut_ = 0;
    reset_flow();
    if (picture_show_.is_open()) {
        // Its saved background belongs to the old canvas: the show ends, its message still comes.
        picture_show_ = ui::PictureShow{};
        palette_override_ = std::exchange(picture_saved_override_, std::nullopt);
        picture_under_message_ = false;
        intro_outside_ = false;
        if (picture_music_) {
            audio_->restore_music();
            picture_music_ = false;
        }
        if (picture_message_) {
            notices_.push_front({.message = std::exchange(picture_message_, std::nullopt)});
        }
    }
    if (!started_ || screen_ == Screen::title) {
        const bool first = !started_;
        started_ = true;
        enter_title_screen();
        if (first && config_.intro_videos) {
            play_videos(VideoEvent::intro);
        }
    } else {
        full_redraw_ = true;
        reopen_ = reopen;
    }
}

void GameApp::reopen_settings_page() {
    const Reopen page = std::exchange(reopen_, Reopen::none);
    if (page == Reopen::none) {
        return;
    }
    if (!desk_ || screen_ != Screen::map || modal_open()) {
        OA4_LOG_DEBUG("app", "canvas changed: the settings page stays closed (another window took the screen)");
        return;
    }
    OA4_LOG_INFO("app", "canvas changed: {} opened again for {}x{}", page == Reopen::rules ? "rule page" : "Optionen",
                 canvas_.width(), canvas_.height());
    if (page == Reopen::rules) {
        open_window(rules_window());  // fit() lays it out for the new canvas, the scroll offset kept inside
        return;
    }
    if (page == Reopen::options_over_menu) {
        flow_.open_menu(*desk_);
    }
    if (const WindowEntry* e = find_window(Trigger::system_menu, ui::system_menu::options)) {
        open_registered(*e);
    }
}

// --- title ------------------------------------------------------------------------------------------------------

void GameApp::enter_title_screen() {
    OA4_LOG_INFO("app", "title screen");
    screen_ = Screen::title;
    if (!desk_) {
        return;
    }
    windows_ = WindowHost{};
    help_.drop();
    log_window_.drop();
    keybind_.drop();
    insight_.drop();
    game_windows_.drop();
    level_peek_.reset();
    quick_note_.clear();
    view_cut_ = 0;
    mod_dialogs_.clear();  // the ui scripts belong to the game that ended
    shown_mod_dialog_.reset();
    palette_override_.reset();
    replay_.reset();  // #266: the viewer ends with the map screen
    replay_goto_.reset();
    replay_name_.clear();
    flow_.menu_x = ui::system_menu::x;
    audio_->title_screen();
    reset_flow();
    hd_map_scale_ = 1;
    hd_map_tried_ = 1;
    if (hd_on_) {
        layers_.reset(canvas_.size());  // the screen is cleared below without the canvas primitives
    }
    canvas_.fill(0);
    flow_.start(*desk_);
}

std::vector<GameApp::MapDrive> GameApp::map_drives() const {
    // The original lists the ten maps of one drive and the drive box cycles the drives (D: CD, Y:, C: the installed
    // floppy maps; ui.md 5.4). Remake mapping (decided by Claude, pending owner review): the preferred edition's maps
    // are drive D:, the maps only another imported edition has are C: (where the original installs the floppy maps),
    // further editions E:, F:, ..., mod maps M:, own maps U: (#416); drives without maps are left out. The box cycles
    // them in letter order from D: with wrap-around, like the original's drive scan.
    std::vector<std::string> keys;
    std::vector<MapDrive> drives;
    int editions = 0;
    for (const std::size_t i : new_game_maps()) {
        const MapEntry& m = config_.maps[i];
        const std::string key = m.own           ? std::string{"own"}
                                : m.mod.empty() ? "edition:" + m.edition
                                                : std::string{"mods"};
        auto it = std::ranges::find(keys, key);
        if (it == keys.end()) {
            char letter = m.own ? 'U' : 'M';  // U: "Own maps" (the editor's maps, #416), Modern only
            if (m.mod.empty() && !m.own) {
                letter = editions == 0 ? 'D' : editions == 1 ? 'C' : static_cast<char>('E' + editions - 2);
                letter = letter >= 'M' && editions >= 2 ? static_cast<char>(letter + 1) : letter;
                ++editions;
            }
            keys.push_back(key);
            drives.push_back({.letter = letter, .maps = {}});
            it = keys.end() - 1;
        }
        drives[static_cast<std::size_t>(it - keys.begin())].maps.push_back(i);
    }
    // Modern always has the own-maps drive, so the list can say how to fill it (#423).
    if (!settings_.extras.classic_canvas && std::ranges::find(keys, std::string{"own"}) == keys.end()) {
        drives.push_back({.letter = 'U', .maps = {}});
    }
    std::ranges::sort(drives, {}, [](const MapDrive& d) { return (d.letter - 'D' + 26) % 26; });
    return drives;
}

namespace {
// The row of the first screen that opens the own maps: the last of the ten places (or after more maps).
std::size_t own_maps_link_row(std::size_t maps) {
    return maps < ui::system_menu::list_rows ? ui::system_menu::list_rows - 1 : maps;
}
}  // namespace

std::vector<std::string> GameApp::list_rows(std::uint16_t item) const {
    std::vector<std::string> rows(ui::system_menu::list_rows);
    const bool de = language() == Language::de;
    if (item == ui::system_menu::new_game) {
        // The maps of the chosen drive as "PLAN <name>", free places "PLAN --------" (captures title/02, 12, 13);
        // more than ten make the list scroll (remake extra, ui.md 5.4).
        const std::vector<MapDrive> drives = map_drives();
        const std::vector<std::size_t> none;
        const std::vector<std::size_t>& maps = drives.empty() ? none : drives[std::min(drive_, drives.size() - 1)].maps;
        const bool own_drive = !drives.empty() && drives[std::min(drive_, drives.size() - 1)].letter == 'U';
        if (own_drive) {
            // #423: only real entries (no free-looking places), then the way back; an empty list says how to fill it.
            rows.clear();
            for (const std::size_t i : maps) {
                std::string name = config_.maps[i].name;  // the list font has capitals only (folder names may not)
                std::ranges::transform(name, name.begin(),
                                       [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                // The separator selects the Modern row layout: the name starts right of the thumbnail (#431).
                rows.push_back((de ? "EIGENE " : "OWN ") + name + std::string(1, ui::kModernRowSep));
            }
            if (maps.empty()) {
                rows = de ? std::vector<std::string>{"NOCH KEINE EIGENE", "KARTE. IM EDITOR", "SPEICHERN UNTER..."}
                          : std::vector<std::string>{"NO OWN MAPS YET.", "SAVE ONE IN THE", "MAP EDITOR."};
            }
            rows.push_back(de ? "<< ORIGINALKARTEN" : "<< ORIGINAL MAPS");
            return rows;
        }
        const std::string prefix = de ? "PLAN " : "MAP ";
        rows.assign(std::max(rows.size(), maps.size()), prefix + "--------");
        for (std::size_t i = 0; i < maps.size(); ++i) {
            const MapEntry& m = config_.maps[maps[i]];
            rows[i] = prefix + (m.name.empty() ? std::format("MAP{:02}", m.scenario) : m.name);
        }
        if (!settings_.extras.classic_canvas && !drives.empty()) {
            // The first screen points at the own maps (#423); the row is the last of the ten places.
            rows.resize(std::max(rows.size(), maps.size() + 1));
            rows[own_maps_link_row(maps.size())] = de ? "EIGENE KARTEN >>" : "OWN MAPS >>";
        }
        return rows;
    }
    if (!settings_.extras.classic_canvas) {
        // Modern (#263): up to kModernSaveSlots player slots (scrolling), on the load list the quick save and the
        // autosaves after them; each row shows the name, the date and the company value, with the thumbnail beside it.
        const std::vector<SlotId> slots = list_slots(item);
        // Both lists have exactly their entries (#334 load: the window shrinks; #367 save: ten at least, then grows).
        rows.assign(slots.size(), std::string{});
        for (std::size_t i = 0; i < slots.size(); ++i) {
            rows[i] = modern_slot_row(slots[i]);
        }
        return rows;
    }
    for (unsigned slot = 1; slot <= kSaveSlots; ++slot) {
        const SlotInfo info = read_slot_info(config_.dirs.slot_folder(slot));
        const std::string month =
            info.month >= 1 && info.month <= 12 ? res_.clock_names.month[info.month - 1U] : std::string{"???"};
        if (de) {
            // 4917:0cf8: "PL", then the map number, the date "TT MMM J JJJ" and the time right-aligned in their
            // fields (tab separated, ui::draw_list_rows); an empty slot prints dashes (captures title/04, system/04).
            rows[slot - 1] = info.used ? std::format("PL\t{}\t{:02} {} J {:03}\t{:02}:00", info.scenario, info.day,
                                                     month, info.year, info.hour)
                                       : std::string{"PL\t-\t-- --- -----\t--:--"};
        } else if (info.used) {
            // Manual 7.4: "MAPn Y 001 MON DD hh:mm".
            rows[slot - 1] = std::format("MAP{} Y {:03} {} {:02} {:02}:{:02}", info.scenario, info.year, month,
                                         info.day, info.hour, info.minute);
        }
    }
    return rows;
}

char GameApp::list_drive(std::uint16_t item) const {
    if (item == ui::system_menu::load_game && !settings_.extras.classic_canvas) {
        return load_view_ == LoadView::players     ? 'C'
               : load_view_ == LoadView::autosaves ? 'A'
               : language() == Language::de        ? 'S'
                                                   : 'Q';
    }
    if (item != ui::system_menu::new_game) {
        return 'C';  // the save folder: the original saves on C:
    }
    const std::vector<MapDrive> drives = map_drives();
    return drives.empty() ? 'D' : drives[std::min(drive_, drives.size() - 1)].letter;
}

void GameApp::on_menu_item(std::uint16_t c) {
    namespace sm = ui::system_menu;
    if (const std::uint16_t item = flow_.list_item(); item != 0) {
        if (c == sm::list_drive && item == sm::load_game && !settings_.extras.classic_canvas) {
            // #372: the drive box switches the kind of saves listed: C: players, A: autosaves, Q / S: the quick save.
            load_view_ = static_cast<LoadView>((static_cast<unsigned>(load_view_) + 1U) % 3U);
            OA4_LOG_DEBUG("app", "load list: drive {}", list_drive(item));
            flow_.refresh_list(*desk_, true);
            return;
        }
        if (c == sm::list_drive) {
            const std::size_t drives = item == sm::new_game ? map_drives().size() : 1;
            if (drives < 2) {
                OA4_LOG_DEBUG("app", "drive box clicked: only one drive (saves in {})", config_.dirs.saves.string());
                return;
            }
            drive_ = (drive_ + 1) % drives;
            OA4_LOG_DEBUG("app", "drive box: drive {}: ({} of {})", list_drive(item), drive_ + 1, drives);
            flow_.refresh_list(*desk_, true);
            return;
        }
        if (c < sm::list_first_row || c >= sm::list_first_row + flow_.list_visible_rows()) {
            return;
        }
        const std::size_t row = flow_.list_top() + (c - sm::list_first_row);
        if (item == sm::new_game) {
            const std::vector<MapDrive> drives = map_drives();
            if (drives.empty()) {
                return;
            }
            const MapDrive& current = drives[std::min(drive_, drives.size() - 1)];
            const std::vector<std::size_t>& maps = current.maps;
            if (current.letter == 'U') {
                if (row + 1 == list_rows(item).size()) {  // the way back to the original's maps
                    drive_ = 0;
                    flow_.refresh_list(*desk_, true);
                } else if (row < maps.size()) {
                    static_cast<void>(new_game(maps[row]));
                }
            } else if (row < maps.size()) {
                static_cast<void>(new_game(maps[row]));
            } else if (!settings_.extras.classic_canvas && row == own_maps_link_row(maps.size())) {
                for (std::size_t d = 0; d < drives.size(); ++d) {
                    if (drives[d].letter == 'U') {
                        drive_ = d;
                    }
                }
                flow_.refresh_list(*desk_, true);
            }
        } else if (settings_.extras.classic_canvas) {
            if (item == sm::load_game) {
                static_cast<void>(load_slot(static_cast<unsigned>(row + 1)));
            } else if (item == sm::save_game) {
                static_cast<void>(save_slot(static_cast<unsigned>(row + 1)));
            }
        } else if (const std::vector<SlotId> slots = list_slots(item); row < slots.size()) {
            if (item == sm::load_game) {
                static_cast<void>(load_from(slot_path(config_.dirs, slots[row]), "slot"));
            } else if (item == sm::save_game) {
                begin_named_save(slots[row].index);  // asks for a name first (#263)
            }
        }
        return;
    }
    // The original's System-menu windows go through the registry (ui.md 17); the remake's own items follow.
    if (const WindowEntry* e = find_window(Trigger::system_menu, c)) {
        open_registered(*e);
        return;
    }
    if (classic_menu() && c >= sm::bug_fixes && c <= sm::replay_view) {
        OA4_LOG_DEBUG("app", "menu event {:#x} ignored: the Classic System menu has no remake rows", c);
        return;
    }
    switch (c) {
        case sm::bug_fixes:
        case sm::gameplay_tweaks:
            flow_.close(*desk_);
            menu_return_ = screen_ == Screen::title;
            open_rules(c == sm::bug_fixes ? RuleMode::fixes : RuleMode::tweaks);
            break;
        case sm::mods:
            open_mods();
            break;
        case sm::vehicle_list:
        case sm::station_list:
        case sm::history_graph:
            if (screen_ == Screen::map && desk_) {
                flow_.close(*desk_);
                static_cast<void>(open_insight(c == sm::vehicle_list   ? InsightKind::vehicles
                                               : c == sm::station_list ? InsightKind::stations
                                                                       : InsightKind::history));
            }
            break;
        case sm::replay_view:
            if (screen_ == Screen::title && desk_) {
                flow_.close(*desk_);
                menu_return_ = true;
                open_replay_list();
            }
            break;
        case sm::map_editor:
            if (screen_ == Screen::title) {
                OA4_LOG_INFO("app", "map editor requested from the title menu");
                editor_requested_ = true;
                quit_ = true;
            }
            break;
        case sm::classic_restart:
            if (screen_ == Screen::title) {
                OA4_LOG_INFO("app", "restart in Classic mode requested from the title menu");
                classic_restart_requested_ = true;
                quit_ = true;
            }
            break;
        default:
            OA4_LOG_DEBUG("app", "menu event {:#x} ignored", c);
            break;
    }
}

// --- commands ---------------------------------------------------------------------------------------------------

bool GameApp::new_game(std::size_t map_index) {
    if (map_index >= config_.maps.size()) {
        OA4_LOG_ERROR("app", "new game: map index {} outside 0..{}", map_index, config_.maps.size());
        return false;
    }
    const MapEntry& m = config_.maps[map_index];
    std::unique_ptr<GameSession> s;
    // The start cash and date of a map are remake-only: Classic starts like the original (#422).
    const save::StartOverrides start = settings_.extras.classic_canvas ? save::StartOverrides{} : m.start;
    try {
        const sim::city::BasePriceSource bases = stock_bases();
        s = m.files ? GameSession::new_game(*m.files, m.folder.generic_string(), m.scenario, res_.tables, new_rules_,
                                            {}, config_.mods.get(), &bases, intro_pending_, start)
                    : GameSession::new_game(m.folder, m.scenario, res_.tables, new_rules_, {}, config_.mods.get(),
                                            &bases, intro_pending_, start);
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("app", "new game on map {:02} '{}' failed: {}", m.scenario, m.name, e.what());
        notify(Text::load_failed);
        return false;
    }
    if (desk_ && flow_.active()) {
        flow_.close(*desk_);
    }
    session_ = std::move(s);
    replay_.reset();
    replay_name_.clear();  // #266: a new recording
    // The Modern run's own construction rules (#141, #142); Classic plays the original's.
    session_->simulation().set_modern_construction(!settings_.extras.classic_canvas);
    // DS:0x255A: the first new game shows the intro; every new game ends with the flag cleared.
    intro_due_ = intro_pending_;
    intro_pending_ = false;
    enter_map_screen();
    report_mod_problems();
    queue_mod_messages();  // scripts that could not start, a suspension in game.init
    return true;
}

bool GameApp::load_slot(unsigned slot) {
    return load_from(config_.dirs.slot_folder(slot), std::format("slot {}", slot));
}

bool GameApp::load_from(const std::filesystem::path& folder, std::string_view what) {
    recover_slot(folder);  // an interrupted write must not hide the previous save
    const SlotInfo slot_info = read_slot_info(folder);
    if (!slot_info.used) {
        OA4_LOG_INFO("app", "load: {} ({}) is empty", what, folder.string());
        notify(Text::slot_empty);
        return false;
    }
    if (settings_.extras.classic_canvas && !slot_info.vanilla) {
        // Classic plays the original's rules only (#87): a game saved with remake rules, mods or extras would
        // run with other rules than it was saved with, so it is refused (the safer choice), with the reason.
        OA4_LOG_WARN("app", "load: {} ({}) uses remake rules, mods or extras; refused in Classic", what,
                     folder.string());
        notify(Text::classic_save_refused);
        return false;
    }
    std::unique_ptr<GameSession> s;
    try {
        const sim::city::BasePriceSource bases = stock_bases();
        s = GameSession::load(folder, res_.tables, {}, {}, config_.mods.get(), &bases);
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("app", "loading {} ({}) failed: {}", what, folder.string(), e.what());
        notify(Text::load_failed);
        return false;
    }
    if (desk_ && flow_.active()) {
        flow_.close(*desk_);
    }
    session_ = std::move(s);
    replay_.reset();
    replay_name_.clear();  // #266: a new recording
    // The Modern run's own construction rules (#141, #142); Classic plays the original's.
    session_->simulation().set_modern_construction(!settings_.extras.classic_canvas);
    // DS:0x255A is still 1 until the first new game of the program run: the 1 April annual report of a game loaded
    // before that does not come (economy.md 7, quirk).
    session_->mark_loaded_before_first_game(intro_pending_ && !session_->rules().fix.report_after_load);
    if (session_->state().new_game_setup) {
        OA4_LOG_INFO("app", "loaded before the first new game of this run: no annual report on 1 April (DS:0x255A)");
    }
    enter_map_screen();
    report_mod_changes();
    report_mod_problems();
    queue_mod_messages();
    return true;
}

SlotMeta GameApp::make_meta(std::string_view label) const {
    SlotMeta meta;
    meta.label = std::string(label);
    meta.map_name = session_->name();
    const sim::GameState& st = session_->state();
    meta.company_value = st.capital[sim::fiscal_column(st.month)];
    meta.saved_at = utc_timestamp();
    return meta;
}

std::vector<std::uint8_t> GameApp::make_thumbnail() const {
    if (res_.tables == nullptr || !res_.palettes) {
        return {};
    }
    try {
        const PaletteChoice pc = screen_palette();
        const formats::Palette* palette = res_.palettes(pc.file, pc.bank);
        if (palette == nullptr) {
            return {};
        }
        const render::SatelliteMap sat(res_.tables->satellite);
        const world::MapData map = session_->map_data();
        return make_thumbnail_png([&](int x, int y) { return sat.cell_colour(map, x, y); }, *palette);
    } catch (const std::exception& e) {
        OA4_LOG_WARN("app", "save: no thumbnail: {}", e.what());  // cosmetic: the save goes on without it
        return {};
    }
}

bool GameApp::write_slot(const std::filesystem::path& folder, SlotMeta meta) {
    std::string error;
    if (!ensure_user_dirs(config_.dirs, &error)) {
        OA4_LOG_ERROR("app", "save: {}", error);
        return false;
    }
    store_view_state();
    if (settings_.extras.classic_canvas) {
        return session_->save(folder).ok();  // the original's way: in place, nothing besides its files
    }
    const bool written = write_slot_atomic(
        folder, [this](const std::filesystem::path& f) { return session_->save(f); }, meta, make_thumbnail(), &error);
    if (written) {
        static_cast<void>(record_replay());  // #266: the replay follows every save, so a crash loses little
    }
    return written;
}

bool GameApp::save_slot(unsigned slot, std::string_view label) {
    const unsigned max = settings_.extras.classic_canvas ? kSaveSlots : kModernSaveSlots;
    if (!session_ || slot < 1 || slot > max) {
        OA4_LOG_ERROR("app", "save: no game running or slot {} outside 1..{}", slot, max);
        return false;
    }
    if (!write_slot(config_.dirs.slot_folder(slot), make_meta(label))) {
        notify(Text::save_failed);
        return false;
    }
    saved_ticks_ = session_->ticks();
    if (desk_ && flow_.active()) {
        flow_.close(*desk_);
    }
    return true;
}

bool GameApp::autosave() {
    if (!session_ || screen_ != Screen::map || settings_.extras.classic_canvas) {
        return false;
    }
    const AutosaveTarget target = next_autosave(config_.dirs);
    SlotMeta meta = make_meta({});
    meta.sequence = target.sequence;
    const std::filesystem::path folder = config_.dirs.autosave_folder(target.index);
    if (!write_slot(folder, std::move(meta))) {
        notify(Text::save_failed);
        return false;
    }
    const sim::GameState& st = session_->state();
    OA4_LOG_INFO("app", "autosave {:03}-{:02}-{:02} into AUTO{:02} (sequence {})", st.year, st.month, st.day,
                 target.index, target.sequence);
    return true;
}

bool GameApp::quick_save() {
    if (!session_ || screen_ != Screen::map || settings_.extras.classic_canvas) {
        OA4_LOG_DEBUG("app", "quick save ignored (game {}, classic {})", session_ != nullptr,
                      settings_.extras.classic_canvas);
        return false;
    }
    if (!write_slot(config_.dirs.quick_folder(), make_meta({}))) {
        notify(Text::save_failed);
        return false;
    }
    saved_ticks_ = session_->ticks();
    OA4_LOG_INFO("app", "quick save written");
    show_quick_note(Text::quick_saved_note);
    return true;
}

bool GameApp::quick_load() {
    if (settings_.extras.classic_canvas || !desk_) {
        return false;
    }
    const std::filesystem::path folder = config_.dirs.quick_folder();
    recover_slot(folder);
    if (!read_slot_info(folder).used) {
        OA4_LOG_INFO("app", "quick load: there is no quick save ({})", folder.string());
        show_quick_note(Text::no_quicksave_note);
        return false;
    }
    if (!game_unsaved()) {
        const bool ok = load_from(folder, "quick save");
        if (ok) {
            show_quick_note(Text::quick_loaded_note);
        }
        return ok;
    }
    const Language lang = language();
    request_question({.lines = {text(Text::quick_load_question, lang), text(Text::quick_load_unsaved, lang)},
                      .on_answer = [this, folder](bool yes) {
                          if (yes) {
                              pending_load_ = folder;  // not now: the answering window is still on the stack
                          }
                      }});
    return open_game_window("question");
}

void GameApp::begin_named_save(unsigned slot) {
    if (!session_ || !desk_ || slot < 1 || slot > kModernSaveSlots) {
        return;
    }
    std::string old;
    if (const std::optional<SlotMeta> meta = read_slot_meta(config_.dirs.slot_folder(slot))) {
        old = meta->label;
    }
    if (flow_.active()) {
        flow_.close(*desk_);
    }
    const auto& w = desk_->resources().fmt->window(19);  // the name entry, window 19 EDIT
    request_text_input(
        {.at = window_position({static_cast<std::int32_t>(w.width), static_cast<std::int32_t>(w.height)}),
         .text = old,
         .max_length = kMaxLabelLength,
         .on_accept = [this, slot](const std::string& name) { static_cast<void>(save_slot(slot, name)); }});
    if (!open_game_window("text_input")) {
        OA4_LOG_WARN("app", "save: the name entry did not open; saving slot {} under its old name", slot);
        static_cast<void>(save_slot(slot, old));
    }
}

std::vector<SlotId> GameApp::list_slots(std::uint16_t item) const {
    std::vector<SlotId> slots;
    if (item == ui::system_menu::load_game) {
        // One kind at a time (#372, the drive box): the players' saves that hold one, the autosaves newest first, or
        // the quick save. No headings.
        const auto used = [&](SlotId id) { return read_slot_info(slot_path(config_.dirs, id)).used; };
        if (load_view_ == LoadView::quick) {
            if (used({SlotKind::quick, 1})) {
                slots.push_back({SlotKind::quick, 1});
            }
        } else if (load_view_ == LoadView::autosaves) {
            std::vector<std::pair<std::uint64_t, unsigned>> autos;
            for (unsigned n = 1; n <= kAutosaveSlots; ++n) {
                if (used({SlotKind::autosave, n})) {
                    const auto meta = read_slot_meta(slot_path(config_.dirs, {SlotKind::autosave, n}));
                    autos.emplace_back(meta ? meta->sequence : 0, n);
                }
            }
            std::ranges::sort(autos, [](const auto& l, const auto& r) { return l.first > r.first; });
            for (const auto& a : autos) {
                slots.push_back({SlotKind::autosave, a.second});
            }
        } else {
            for (unsigned n = 1; n <= kModernSaveSlots; ++n) {  // only slots that hold a save (#334)
                if (used({SlotKind::player, n})) {
                    slots.push_back({SlotKind::player, n});
                }
            }
        }
        return slots;
    }
    // The save list (#367): every shown slot is a target. Ten at first; whenever fewer than five shown slots are free
    // it grows by five, never hiding a used slot, up to kModernSaveSlots.
    unsigned highest_used = 0;
    unsigned used_count = 0;
    for (unsigned n = 1; n <= kModernSaveSlots; ++n) {
        if (read_slot_info(slot_path(config_.dirs, {SlotKind::player, n})).used) {
            highest_used = n;
            ++used_count;
        }
    }
    unsigned shown = kSaveSlots;
    while (shown < kModernSaveSlots && (shown < highest_used || shown - std::min(used_count, shown) < 5)) {
        shown += 5;
    }
    for (unsigned n = 1; n <= shown; ++n) {
        slots.push_back({SlotKind::player, n});
    }
    return slots;
}

std::string GameApp::modern_slot_row(SlotId id) const {
    const Language lang = language();
    const std::filesystem::path folder = slot_path(config_.dirs, id);
    std::string name;
    if (id.kind == SlotKind::quick) {
        name = text(Text::slot_quick, lang);
    } else if (id.kind == SlotKind::autosave) {
        name = text(Text::slot_autosave, lang);
    }
    const SlotInfo info = read_slot_info(folder);
    if (!info.used) {
        return std::format("{}\v\v", name.empty() ? "--" : name + " --");  // the same layout as a used row
    }
    const std::optional<SlotMeta> meta = read_slot_meta(folder);
    name.clear();  // autosaves and the quick save: the drive box names the kind, the row shows the time only
    if (id.kind == SlotKind::player) {
        name = meta && !meta->label.empty() ? meta->label : info.name;
        if (name.empty()) {
            name = std::format("MAP{}", info.scenario);
        }
    }
    return slot_row_text(name, meta ? meta->saved_at : std::string{}, info);
}

std::string GameApp::slot_row_text(std::string_view name, std::string_view saved_at, const SlotInfo& info) {
    // Name | "YYYY-MM-DD hh:mm:ss" in local time (#372; one place, so the stamp can change to the game date). A save
    // of the original has no metadata: its game date stands in.
    std::string stamp = local_timestamp(saved_at);
    if (stamp.empty()) {
        stamp = std::format("{}-{:02}-{:02} {:02}:{:02}", info.year, info.month, info.day, info.hour, info.minute);
    }
    return std::format("{}\v{}", name, stamp);
}

void GameApp::decorate_slot_list(ui::Desktop& desktop, std::uint16_t item, std::size_t first,
                                 std::span<const render::Rect> rows) {
    namespace sm = ui::system_menu;
    const bool own_list = item == sm::new_game && !settings_.extras.classic_canvas;
    if (settings_.extras.classic_canvas || (item != sm::load_game && item != sm::save_game && !own_list) ||
        !res_.palettes) {
        return;
    }
    const PaletteChoice pc = palette();
    const formats::Palette* pal = res_.palettes(pc.file, pc.bank);
    if (pal == nullptr) {
        return;
    }
    // Slots: 24 x 16 save thumbnail; own maps (#431): the generator's 256 x 256 preview shrunk to 16 x 16 and centred
    // in the same 24 px cell.
    const std::uint32_t kW = own_list ? 16 : 24;
    const std::uint32_t kH = 16;
    const std::int32_t pad = own_list ? 8 : 4;
    std::vector<SlotId> slots;
    std::vector<std::size_t> own_maps;
    if (own_list) {
        const std::vector<MapDrive> drives = map_drives();
        if (drives.empty() || drives[std::min(drive_, drives.size() - 1)].letter != 'U') {
            return;
        }
        own_maps = drives[std::min(drive_, drives.size() - 1)].maps;
    } else {
        slots = list_slots(item);
    }
    const std::size_t count = own_list ? own_maps.size() : slots.size();
    for (std::size_t i = 0; i < rows.size() && first + i < count; ++i) {
        if (!own_list && slots[first + i].index == 0) {
            continue;
        }
        const std::filesystem::path folder =
            own_list ? config_.maps[own_maps[first + i]].folder : slot_path(config_.dirs, slots[first + i]);
        std::error_code ec;
        const auto stamp = std::filesystem::last_write_time(folder / std::string(kSlotThumbFile), ec);
        if (ec) {
            continue;  // no thumbnail (an empty slot, a save of the original, a map saved by an older version)
        }
        CachedThumb& cached = thumb_cache_[folder.string()];
        if (cached.stamp != stamp || cached.picture.rgb.empty()) {
            cached = {stamp, own_list ? read_map_thumbnail(folder, kW, kH) : read_thumbnail(folder, kW, kH)};
        }
        if (cached.picture.rgb.size() != std::size_t{kW} * kH * 3) {
            continue;
        }
        for (std::uint32_t y = 0; y < kH; ++y) {
            for (std::uint32_t x = 0; x < kW; ++x) {
                const std::uint8_t* rgb = &cached.picture.rgb[(std::size_t{y} * kW + x) * 3];
                int best = 0;
                int best_d = INT_MAX;
                for (int c = 0; c < 256; ++c) {
                    const formats::Rgb& p = pal->colors[static_cast<std::size_t>(c)];
                    const int dr = p.r - rgb[0];
                    const int dg = p.g - rgb[1];
                    const int db = p.b - rgb[2];
                    if (const int d = dr * dr + dg * dg + db * db; d < best_d) {
                        best_d = d;
                        best = c;
                    }
                }
                desktop.canvas().pixel(rows[i].x + pad + static_cast<std::int32_t>(x),
                                       rows[i].y + 1 + static_cast<std::int32_t>(y), static_cast<std::uint8_t>(best));
            }
        }
    }
}

void GameApp::restore_map_preview() {
    if (preview_backup_.pixels.empty() || !desk_) {
        return;
    }
    const render::Rect a = preview_backup_.area;
    render::Framebuffer8& fb = desk_->canvas().framebuffer();
    std::size_t i = 0;
    for (std::int32_t y = 0; y < a.h; ++y) {
        for (std::int32_t x = 0; x < a.w; ++x) {
            const render::Point p{a.x + x, a.y + y};
            if (p.x >= 0 && p.y >= 0 && p.x < fb.width() && p.y < fb.height()) {
                fb.pixels()[static_cast<std::size_t>(p.y) * static_cast<std::size_t>(fb.width()) +
                            static_cast<std::size_t>(p.x)] = preview_backup_.pixels[i];
            }
            ++i;
        }
    }
    preview_backup_ = {};
}

void GameApp::show_map_preview(std::size_t entry, std::uint16_t item) {
    restore_map_preview();
    if (entry == ui::TitleFlow::kNoEntry || item != ui::system_menu::new_game || settings_.extras.classic_canvas ||
        !desk_ || !res_.palettes) {
        return;
    }
    const std::vector<MapDrive> drives = map_drives();
    if (drives.empty()) {
        return;
    }
    const MapDrive& drive = drives[std::min(drive_, drives.size() - 1)];
    if (drive.letter != 'U' || entry >= drive.maps.size()) {
        return;
    }
    const MapEntry& map = config_.maps[drive.maps[entry]];
    constexpr std::uint32_t kSize = 128;  // 256 / 2: every pixel a clean 2 x 2 average
    const ThumbRgb pic = read_map_thumbnail(map.folder, kSize, kSize);
    const PaletteChoice pc = palette();
    const formats::Palette* pal = res_.palettes(pc.file, pc.bank);
    if (pal == nullptr || pic.rgb.size() != std::size_t{kSize} * kSize * 3) {
        return;
    }
    // Left of the list window (the title canvas is 640 x 480 in every window size), centred in that strip; the
    // caption (name, start money, start date) sits under the picture.
    const render::Point pos = flow_.subwindow_position(ui::system_menu::new_game);
    constexpr std::int32_t kArea = 176;
    const std::int32_t px = (pos.x - static_cast<std::int32_t>(kSize)) / 2;
    if (px < 4) {
        return;
    }
    ui::Canvas& canvas = desk_->canvas();
    render::Framebuffer8& fb = canvas.framebuffer();
    preview_backup_.area = {px - 4, pos.y + 4, static_cast<std::int32_t>(kSize) + 8, kArea};
    for (std::int32_t y = 0; y < preview_backup_.area.h; ++y) {
        for (std::int32_t x = 0; x < preview_backup_.area.w; ++x) {
            const render::Point p{preview_backup_.area.x + x, preview_backup_.area.y + y};
            preview_backup_.pixels.push_back(
                p.x >= 0 && p.y >= 0 && p.x < fb.width() && p.y < fb.height() ? fb.at(p) : std::uint8_t{0});
        }
    }
    const std::int32_t py = pos.y + 8;
    canvas.outline(px - 1, py - 1, px + static_cast<std::int32_t>(kSize), py + static_cast<std::int32_t>(kSize),
                   ui::colour::black);
    for (std::uint32_t y = 0; y < kSize; ++y) {
        for (std::uint32_t x = 0; x < kSize; ++x) {
            const std::uint8_t* rgb = &pic.rgb[(std::size_t{y} * kSize + x) * 3];
            int best = 0;
            int best_d = INT_MAX;
            for (int c = 0; c < 256; ++c) {
                const formats::Rgb& q = pal->colors[static_cast<std::size_t>(c)];
                const int dr = q.r - rgb[0];
                const int dg = q.g - rgb[1];
                const int db = q.b - rgb[2];
                if (const int d = dr * dr + dg * dg + db * db; d < best_d) {
                    best_d = d;
                    best = c;
                }
            }
            canvas.pixel(px + static_cast<std::int32_t>(x), py + static_cast<std::int32_t>(y),
                         static_cast<std::uint8_t>(best));
        }
    }
    if (const formats::BitmapFont* font = desk_->resources().fonts.asc08l) {
        std::int32_t ty = py + static_cast<std::int32_t>(kSize) + 6;
        const auto line = [&](const std::string& text) {
            ui::draw_text8(canvas, *font, text, px, ty, ui::colour::black);
            ty += 11;
        };
        std::string name = map.name;  // capitals only, as in the list row (folder names may not)
        std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        line(name);
        if (map.start.cash) {
            line(std::format("{} DM", compact_money(*map.start.cash)));
        }
        if (map.start.date) {
            const auto& d = *map.start.date;
            line(std::format("{}-{:02}-{:02}", d[0], d[1], d[2]));
        }
    }
}

void GameApp::press(std::uint16_t event_code) {
    if (!desk_) {
        return;
    }
    OA4_LOG_INFO("app", "press {:#x}", event_code);
    // The layout (dialog area, bars) exists only after the first full redraw: a window opened before it would sit at
    // the default zero-size layout, outside the canvas.
    if (screen_ == Screen::map && full_redraw_) {
        draw_full_map_screen();
    }
    if (event_code == code::help) {
        static_cast<void>(open_help());
    } else if (event_code == code::message_log) {
        static_cast<void>(open_message_log());
    } else if (event_code == code::keybindings) {
        static_cast<void>(open_keybindings());
    } else if (event_code == code::vehicle_list) {
        static_cast<void>(open_insight(InsightKind::vehicles));
    } else if (event_code == code::station_list) {
        static_cast<void>(open_insight(InsightKind::stations));
    } else if (event_code == code::history_graph) {
        static_cast<void>(open_insight(InsightKind::history));
    } else if (event_code == code::rule_info) {
        // Screenshots: the Patches page with its first fix pinned in the legend.
        open_rules(RuleMode::fixes);
        if (rules_window_) {
            rules_window_->pin(1);
            windows_.redraw(*desk_);
        }
    } else if (event_code >= ui::system_menu::new_game && event_code <= ui::system_menu::save_game) {
        // NEUES SPIEL / SPIEL LADEN / SPIEL SICHERN: their list windows belong to the System menu, so a game opens
        // it first like a click on SYSTEM (issue #171).
        if (screen_ == Screen::map && !flow_.menu_open() && !modal_open()) {
            flow_.open_menu(*desk_);
        }
        static_cast<void>(flow_.open_list(*desk_, event_code));
    } else if (event_code == code::replay_list) {
        open_replay_list();
    } else if (event_code > ui::system_menu::save_game && event_code <= ui::system_menu::replay_view &&
               event_code != ui::system_menu::quit) {
        on_menu_item(event_code);
    } else if (screen_ == Screen::map && !modal_open()) {
        note_left_panel_event(event_code);
        if (!learning_refuses(event_code) &&
            !game_windows_.offer(*window_ctx_, event_code)) {  // like the poll: an open sub-menu takes its own toggle
            dispatch(event_code);
        }
    }
}

void GameApp::key(const ui::KeyInput& key) {
    // The replay viewer's keys (#266): nothing else is open, so the keys are the viewer's.
    if (replay_ && screen_ == Screen::map && !modal_open() && !video_ && !form_ && replay_key(key)) {
        return;
    }
    // Quick save / load (#260, Modern only): not while a modal window, the help or the key capture holds the keys.
    if (!settings_.extras.classic_canvas && !replay_ && !help_.is_open() && !keybind_.is_open() && !video_ && !form_ &&
        !modal_open()) {
        if (key_matches(KeyAction::quick_save, key)) {
            static_cast<void>(quick_save());
            return;
        }
        if (key_matches(KeyAction::quick_load, key)) {
            static_cast<void>(quick_load());
            return;
        }
    }
    // H types a letter into a name, so there only F1 opens the help (the mods' number fields take digits only).
    const bool typing = game_windows_.top_name() == "text_input";
    if (!help_.is_open() && !keybind_.is_open() && !log_window_.is_open() && !settings_.extras.classic_canvas &&
        key_matches(KeyAction::help, key) && (key.key != ui::Key::character || !typing) && open_help()) {
        return;
    }
    // L, or the player's own key, opens the message log (#262); not while a name is being typed.
    if (!help_.is_open() && !keybind_.is_open() && !log_window_.is_open() && !insight_.is_open() &&
        !settings_.extras.classic_canvas && key_matches(KeyAction::message_log, key) &&
        (key.key != ui::Key::character || !typing) && open_message_log()) {
        return;
    }
    if (overlay_allowed() && !modal_open() && !typing && key_matches(KeyAction::map_overlay, key)) {
        cycle_overlay(overlay_view());  // #261, #354: O steps the view under the pointer to the next map overlay
                                        // (Modern only; overlay_allowed is false in Classic)
        return;
    }
    // I opens the INFORMATION menu (#315), and closes it again while it is open on its menu page.
    if (screen_ == Screen::map && !settings_.extras.classic_canvas && !typing && !video_ && !form_ &&
        !help_.is_open() && !keybind_.is_open() && !log_window_.is_open() && !insight_.is_open() &&
        key_matches(KeyAction::info_menu, key)) {
        if (game_windows_.top_name() == "info") {
            static_cast<void>(game_windows_.close_one(*window_ctx_, "info"));
            return;
        }
        if (!modal_open() && open_info_menu()) {
            return;
        }
    }
    // The lists and the history (#264): plain keys of the map screen with nothing modal open (rebindable).
    if (screen_ == Screen::map && !modal_open() && !typing && !settings_.extras.classic_canvas && !video_ && !form_) {
        for (const InsightKind kind : {InsightKind::vehicles, InsightKind::stations, InsightKind::history}) {
            if (key_matches(insight_key_action(kind), key) && open_insight(kind)) {
                return;
            }
        }
    }
    input().key(key);
}

bool GameApp::open_info_menu() {
    if (!desk_ || settings_.extras.classic_canvas || screen_ != Screen::map || !session_ || video_ || form_ ||
        picture_show_.is_open() || modal_open()) {
        OA4_LOG_DEBUG("app", "INFORMATION menu not opened (classic {}, map screen {}, game {}, modal {})",
                      settings_.extras.classic_canvas, screen_ == Screen::map, session_ != nullptr, modal_open());
        return false;
    }
    if (full_redraw_) {
        draw_full_map_screen();
    }
    armed_tool_ = 0;
    const WindowEntry* entry = find_window("info");
    return entry != nullptr && open_registered(*entry);
}

bool GameApp::open_insight(InsightKind kind) {
    if (!desk_ || settings_.extras.classic_canvas || screen_ != Screen::map || !session_ || video_ || form_ ||
        picture_show_.is_open()) {
        OA4_LOG_DEBUG("app", "insight window {} not opened (classic {}, map screen {}, game {})",
                      static_cast<int>(kind), settings_.extras.classic_canvas, screen_ == Screen::map,
                      session_ != nullptr);
        return false;
    }
    if (insight_.is_open()) {
        insight_.close(*desk_);
    }
    if (help_.is_open()) {
        help_.close(*desk_);
    }
    if (full_redraw_) {
        draw_full_map_screen();
    }
    armed_tool_ = 0;
    return insight_.open(*desk_, language(), kind, session_->state(), session_->network(), session_->insights(),
                         sim::currency_rules(session_->rules().params.currency).id);
}

void GameApp::open_info_tool(int tool) {
    if (!desk_) {
        return;
    }
    if (flow_.menu_open()) {
        flow_.close(*desk_);  // chosen from the System menu: it makes room for the window like its old rows did
    }
    switch (tool) {
        case 0:
            static_cast<void>(open_message_log());
            break;
        case 1:
        case 2:
        case 3:
            static_cast<void>(open_insight(tool == 1   ? InsightKind::vehicles
                                           : tool == 2 ? InsightKind::stations
                                                       : InsightKind::history));
            break;
        default:
            OA4_LOG_WARN("app", "INFORMATION: unknown tool {}", tool);
            break;
    }
}

bool GameApp::open_help() {
    if (!desk_ || settings_.extras.classic_canvas || video_ || form_ || picture_show_.is_open()) {
        OA4_LOG_DEBUG("app", "help not opened (classic {}, video {}, picture show {})", settings_.extras.classic_canvas,
                      video_ != nullptr || form_ != nullptr, picture_show_.is_open());
        return false;
    }
    if (help_.is_open()) {
        return true;
    }
    // The map screen's layout exists only after its first full redraw (as for press()).
    if (screen_ == Screen::map && full_redraw_) {
        draw_full_map_screen();
    }
    armed_tool_ = 0;
    return help_.open(*desk_, language());
}

bool GameApp::open_message_log() {
    if (!desk_ || !session_ || screen_ != Screen::map || settings_.extras.classic_canvas || video_ || form_ ||
        picture_show_.is_open()) {
        OA4_LOG_DEBUG("app", "message log not opened (game {}, classic {}, video {}, picture show {})",
                      session_ != nullptr, settings_.extras.classic_canvas, video_ != nullptr || form_ != nullptr,
                      picture_show_.is_open());
        return false;
    }
    if (log_window_.is_open()) {
        return true;
    }
    if (help_.is_open()) {
        help_.close(*desk_);
    }
    if (screen_ == Screen::map && full_redraw_) {
        draw_full_map_screen();
    }
    armed_tool_ = 0;
    return log_window_.open(*desk_, language(), session_->message_log(),
                            [this](const LogSite& site) { jump_to_site(site); });
}

void GameApp::jump_to_site(const LogSite& site) {
    if (!window_ctx_ || screen_ != Screen::map) {
        return;
    }
    window_ctx_->centre_map(site.x, site.y, site.level);
}

bool GameApp::open_keybindings() {
    if (!desk_ || settings_.extras.classic_canvas || video_ || form_ || picture_show_.is_open()) {
        OA4_LOG_DEBUG("app", "keybindings not opened (classic {}, video {}, picture show {})",
                      settings_.extras.classic_canvas, video_ != nullptr || form_ != nullptr, picture_show_.is_open());
        return false;
    }
    if (keybind_.is_open()) {
        return true;
    }
    if (help_.is_open()) {
        help_.close(*desk_);
    }
    if (screen_ == Screen::map && full_redraw_) {
        draw_full_map_screen();
    }
    armed_tool_ = 0;
    return keybind_.open(*desk_, language(), settings_, [this] { settings_changed(); });
}

void GameApp::apply_key_overrides() const {
    set_key_overrides(settings_.extras.classic_canvas ? KeyOverrideMap{} : settings_.key_overrides);
}

void GameApp::set_speed(int speed) {
    settings_.speed = std::clamp(speed, 0, kSpeedMax);
    OA4_LOG_INFO("app", "game speed {}", settings_.speed);
}

// --- map screen -------------------------------------------------------------------------------------------------

void GameApp::enter_map_screen() {
    screen_ = Screen::map;
    flow_.has_game = true;
    lower_project_ = false;  // DS:0x0EEE of a new or loaded game (the remake does not keep the panels in a save)
    update_menu_items();
    {
        const GameSession::MapWindows m = session_->map_windows();
        for (std::size_t w = 0; w < m.views.size(); ++w) {
            const int step = views_[w].step;  // the movement index is not saved (DS:0x1F0C)
            views_[w] = m.views[w];
            views_[w].step = step;
        }
        // The third view (#187) is not in AV.DAT: a game starts with its panel at stage 1, like window 1's.
        views_[2] = MapWindowView{.stage = 1, .last_stage = 1, .step = views_[2].step};
        dual_ = m.dual;
        triple_ = false;
        split_ = m.split;
        tools::set_building_choices(session_->tool_choices());  // the game's own (AV 0x0106, 0x00C8)
        sats_ = {};
        synced_view_level_ = -1;
        fast_forward_ = false;
    }
    camera_ = session_->start_camera();
    zoom_level_ = {.zoom = views_[0].zoom, .magnify = 1};
    scroller_.set_magnify(1);
    pacer_.reset();
    full_redraw_ = true;
    return_to_title_ = false;
    saved_ticks_ = session_->ticks();
    notices_.clear();
    if (picture_show_.is_open() && desk_) {
        close_picture_show();
    }
    mod_dialogs_.clear();  // dialogs of an earlier game's ui scripts
    shown_mod_dialog_.reset();
    game_windows_.drop();  // the screen is drawn anew: saved backgrounds of open windows are void
    level_peek_.reset();
    quick_note_.clear();
    view_cut_ = 0;
    palette_override_.reset();
    if (intro_due_) {
        intro_due_ = false;
        queue_intro();  // before the news 0x38 the session fired (economy.md 12 step 2)
    }
    handle_events(session_->take_events());
    const sim::GameState& st = session_->state();
    audio_->set_speed(settings_.speed);
    const sim::CurrencyRules& edition = sim::currency_rules(session_->rules().params.currency);
    audio_->set_edition_rules(edition.new_year_rest, edition.holiday_music_slow_only);
    audio_->game_started(st, system_state_.music_mode != 0);  // MUSIK OHNE keeps the music off
    OA4_LOG_INFO("app", "map screen: '{}' {:03}-{:02}-{:02} {:02}:00, cash {} DM, view at cell ({}, {})",
                 session_->name(), st.year, st.month, st.day, st.hour, dm(st.cash), camera_.cell_x, camera_.cell_y);
    session_->notify_mod_ui(scripting::UiEvent::screen_opened, "map");  // its messages follow queue_mod_messages
}

render::CameraBounds GameApp::bounds() const noexcept {
    if (dual_) {
        return window_bounds(0);
    }
    const render::Rect limit = limit_rect(layout_.map_view);
    const render::Size view = zoom_level_.magnify > 1 ? render::Magnifier{limit, zoom_level_.magnify}.source_size()
                                                      : render::Size{limit.w, limit.h};
    return render::camera_bounds(view, zoom_level_.zoom);
}

render::MapViewport GameApp::map_viewport() const noexcept {
    if (zoom_level_.magnify > 1) {
        render::MapViewport vp =
            render::make_viewport(camera_, magnifier().source_rect(), views_[0].level, zoom_level_.zoom);
        vp.world_edge = !settings_.extras.classic_canvas;
        vp.portal_tunnels = !settings_.extras.classic_canvas;  // Modern: portals as tunnel mouths (#133)
        vp.pixel_clip = !settings_.extras.classic_canvas;      // Modern: edges off the 8-pixel grid (#185)
        return vp;
    }
    return window_viewport(0);
}

namespace {

// Ends an HD map draw when the draw ends (also when it throws): the painter's HD target off, the recording off, and
// a recording that did not finish is dropped.
class HdTarget {
public:
    HdTarget(MapPainter* painter, render::MapRenderer* recorder, render::HdMap* map)
        : painter_(painter), recorder_(recorder), map_(map) {}
    HdTarget(const HdTarget&) = delete;
    HdTarget& operator=(const HdTarget&) = delete;
    HdTarget(HdTarget&&) = delete;
    HdTarget& operator=(HdTarget&&) = delete;
    ~HdTarget() {
        if (painter_ != nullptr) {
            painter_->set_hd(nullptr, nullptr);
        }
        if (recorder_ != nullptr) {
            recorder_->record_hd(nullptr);
            if (!done_) {
                map_->abort();
            }
        }
    }
    // The draw ended normally: the recorded picture is brought up to date.
    void finish() {
        if (recorder_ != nullptr) {
            recorder_->record_hd(nullptr);
            done_ = true;
            map_->finish(*recorder_);
        }
    }

private:
    MapPainter* painter_;
    render::MapRenderer* recorder_;
    render::HdMap* map_;
    bool done_ = false;
};

}  // namespace

std::int32_t GameApp::map_art_scale() const noexcept {
    if (!hd_on_ || screen_ != Screen::map || zoom_level_.zoom != ui::kMapZoomFull || sprite_scales_.empty()) {
        return 1;  // the half-size view draws the original sprites (WIDE.DAT shrinks the 1x art)
    }
    return render::choose_art_scale(present_scale_ * magnifier().scale(), sprite_scales_);
}

GameApp::HdDraw GameApp::begin_hd_map(render::Rect area) {
    const std::int32_t k = map_art_scale();
    hd_map_tried_ = k;
    const render::HdSpriteSet* sprites = k > 1 && res_.art != nullptr ? res_.art->hd_sprites(k) : nullptr;
    if (sprites == nullptr || res_.painter == nullptr) {
        hd_map_scale_ = 1;
        return HdDraw::none;
    }
    const render::HdMapKey key{.area = area, .scale = k, .sprites = sprites, .generation = res_.art->generation()};
    try {
        // With the renderer at hand only the changed tiles are drawn again (render/hd_map.hpp); other painters
        // draw the whole HD picture.
        if (render::MapRenderer* r = res_.painter->map_renderer(); r != nullptr) {
            r->record_hd(&hd_map_.begin(key, map_viewport()));
            return HdDraw::recorded;
        }
        hd_map_.reset(key);
    } catch (const std::exception& e) {
        OA4_LOG_WARN("app", "HD map at {}x for {}x{} not possible ({}); the map shows the original art", k, area.w,
                     area.h, e.what());
        hd_map_scale_ = 1;
        return HdDraw::none;
    }
    res_.painter->set_hd(&hd_map_.canvas(), sprites);
    return HdDraw::direct;
}

void GameApp::draw_map_with_hd(render::Framebuffer8& fb, render::Rect area, bool hd_allowed) {
    const HdDraw hd = hd_allowed ? begin_hd_map(area) : HdDraw::none;
    {
        HdTarget target(hd == HdDraw::direct ? res_.painter : nullptr,
                        hd == HdDraw::recorded ? res_.painter->map_renderer() : nullptr, &hd_map_);
        res_.painter->draw(fb, session_->map_data(), map_viewport());
        target.finish();
    }
    if (hd != HdDraw::none) {
        end_hd_map(fb, area);
    }
    tint_overlay(fb, map_viewport(), 0);  // after the HD snapshot: the tinted pixels differ from it and stay visible
}

void GameApp::end_hd_map(const render::Framebuffer8& source, render::Rect area) {
    if (hd_snapshot_.size() != render::Size{area.w, area.h}) {
        hd_snapshot_.resize({area.w, area.h});
    }
    // Columns of the area inside the source; the rest of a row is 0.
    const std::int32_t x0 = std::clamp(-area.x, 0, area.w);
    const std::int32_t x1 = std::clamp(source.width() - area.x, x0, area.w);
    for (std::int32_t y = 0; y < area.h; ++y) {
        if (area.y + y < 0 || area.y + y >= source.height()) {
            continue;
        }
        const auto from = source.row(area.y + y);
        const auto to = hd_snapshot_.row(y);
        std::fill(to.begin(), to.begin() + x0, std::uint8_t{0});
        std::copy_n(from.begin() + (area.x + x0), x1 - x0, to.begin() + x0);
        std::fill(to.begin() + x1, to.end(), std::uint8_t{0});
    }
    hd_magnifier_ = magnifier();
    hd_map_scale_ = hd_map_.canvas().scale();
}

std::vector<render::Rect> GameApp::map_ui_overlay_rects() const {
    if (screen_ != Screen::map || settings_.extras.classic_canvas) {
        return {};
    }
    // Left panel strip only: an open sub-menu is its own window rectangle, not a full-height box (#393).
    return ui::map_ui_rects(layout_, ui::kLeftPanelWidth, game_windows_.rects());
}

void GameApp::paint_map_view(render::Framebuffer8& fb) {
    const auto start = std::chrono::steady_clock::now();
    const bool on_canvas = &fb == &canvas_;
    if (zoom_level_.magnify > 1 && res_.painter != nullptr && session_) {
        // Native picture of view / factor, scaled up into the view (covers it completely).
        const render::Magnifier m = magnifier();
        if (magnified_.size() != m.source_size()) {
            magnified_.resize(m.source_size());
        } else {
            magnified_.fill(0);
        }
        draw_map_with_hd(magnified_, m.source_rect(), on_canvas);
        render::blit_magnified(magnified_, fb, m);
    } else {
        fb.fill_rect(layout_.map_view, 0);
        if (res_.painter != nullptr && session_) {
            draw_map_with_hd(fb, layout_.map_view, on_canvas);
        }
    }
    if (on_canvas && hd_on_) {
        layers_.fill(layout_.map_view, ui::kMapTag);
    }
    if (dual_) {
        fb.fill_rect(window_rect(1), 0);
        if (res_.painter != nullptr && session_) {
            res_.painter->draw(fb, session_->map_data(), window_viewport(1));
            tint_overlay(fb, window_viewport(1), 1);
        }
        if (on_canvas && hd_on_) {
            layers_.fill(window_rect(1), ui::kNoTag);  // window 1 has no HD map: its 8-bit picture shows (#126)
        }
    }
    if (triple_) {  // #187: window 2 likewise
        fb.fill_rect(window_rect(2), 0);
        if (res_.painter != nullptr && session_) {
            res_.painter->draw(fb, session_->map_data(), window_viewport(2));
            tint_overlay(fb, window_viewport(2), 2);
        }
        if (on_canvas && hd_on_) {
            layers_.fill(window_rect(2), ui::kNoTag);
        }
    }
    if (on_canvas) {
        // #388: layout_.map_view is only window 0 in a split; the legend of window 1 or 2 lies outside it.
        draw_overlay_legend({0, 0, canvas_.width(), canvas_.height()});
        draw_replay_hud(layout_.map_view);
        draw_quick_note(layout_.map_view);
    }
    times_.map_ns +=
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
}

void GameApp::paint_map_part(render::Rect part) {
    canvas_.fill_rect(part, 0);
    if (res_.painter != nullptr && session_) {
        const render::Magnifier m = magnifier();
        if (m.scale() > 1) {
            // The whole source picture, then only the canvas pixels of `part` scaled up from it.
            if (magnified_.size() != m.source_size()) {
                magnified_.resize(m.source_size());
            }
            magnified_.fill(0);
            draw_map_with_hd(magnified_, m.source_rect(), true);
            for (std::int32_t y = part.y; y < part.y + part.h; ++y) {
                for (std::int32_t x = part.x; x < part.x + part.w; ++x) {
                    const render::Point s = m.to_source({x, y});
                    if (s.x >= 0 && s.y >= 0 && s.x < magnified_.width() && s.y < magnified_.height()) {
                        canvas_.put({x, y}, magnified_.at(s));
                    }
                }
            }
        } else {
            render::MapViewport view = map_viewport();
            view.redraw = part;
            // The HD map is drawn again only in `part` when it is the picture of this view at the same scale.
            const std::int32_t k = map_art_scale();
            const render::HdSpriteSet* sprites = k > 1 && res_.art != nullptr ? res_.art->hd_sprites(k) : nullptr;
            const bool hd = sprites != nullptr && hd_map_scale_ == k && hd_map_.key().sprites == sprites &&
                            hd_map_.key().generation == res_.art->generation() &&
                            hd_map_.canvas().area() == layout_.map_view &&
                            hd_snapshot_.size() == render::Size{layout_.map_view.w, layout_.map_view.h};
            if (hd) {
                hd_map_.canvas().fill(part, 0);
                res_.painter->set_hd(&hd_map_.canvas(), sprites);
            } else if (k > 1) {
                map_dirty_ = true;  // no HD picture of this view yet: the whole view is drawn at the next frame
            }
            {
                const HdTarget target(hd ? res_.painter : nullptr, nullptr, nullptr);
                res_.painter->draw(canvas_, session_->map_data(), view);
            }
            const bool overlaid = overlays_[0].active();
            if (hd) {
                // Drawn with this repaint's clipping, not the full view's; terrain clips in 8-pixel columns and may
                // reach up to 7 pixels left of the part (maps.md "Terrain" step 6).
                const render::Rect touched =
                    render::intersect({part.x - 7, part.y, part.w + 7, part.h}, layout_.map_view);
                hd_map_.drawn_directly(touched);
                const render::Rect& v = layout_.map_view;
                for (std::int32_t y = touched.y; y < touched.y + touched.h; ++y) {
                    for (std::int32_t x = touched.x; x < touched.x + touched.w; ++x) {
                        hd_snapshot_.put({x - v.x, y - v.y}, canvas_.at({x, y}));
                    }
                }
            }
            if (overlaid) {
                tint_overlay(canvas_, view, 0);  // after the snapshot (see draw_map_with_hd)
            }
        }
    }
    if (hd_on_) {
        layers_.fill(part, ui::kMapTag);
    }
    draw_overlay_legend(part);
    draw_replay_hud(part);
    draw_quick_note(part);
}

ui::MapFrameState GameApp::frame_state() const {
    ui::MapFrameState f;
    f.satellite_stage = views_[0].stage;
    f.hour12 = settings_.hour12;
    f.quick_panel = settings_.quick_menu;
    f.demolish_tool = !settings_.extras.classic_canvas;  // Modern only (#81)
    f.lower_alt = lower_project_;
    if (session_) {
        const sim::GameState& s = session_->state();
        f.time = {.weekday = s.weekday % 7, .day = s.day, .month = s.month, .year = s.year, .hour = s.hour};
    }
    return f;
}

std::vector<ui::HitTable> GameApp::map_tables() const {
    using ui::make_box;
    const auto abs = ui::kHitAbsolute;
    std::vector<ui::HitTable> t;
    // Top bar (DS:0x2A8A): the System button, hit box 250..389 x 4..12 (verified headless 2026-12-06). Modern (#99,
    // before an Optionen comfort option; never in Classic): the rest of its picture MENUSYS1 (144 x 16 from y 0) reacts
    // too, without a highlight of its own, so the original box keeps its look.
    ui::HitTable top{make_box(abs, code::system, layout_.system.x + 2, 4, layout_.system.x + 141, 12, kHoverInvert)};
    if (!settings_.extras.classic_canvas) {
        top.push_back(make_box(abs, code::system, layout_.system.x, 0, layout_.system.x + 143, 15));
    }
    top.push_back(ui::HitEntry{});
    t.push_back(std::move(top));
    // Bottom bar (DS:0x2AB6), centred: Umsatz .. Bank.
    const render::Point bar = layout_.bottom_bar.at;
    constexpr std::array<std::pair<std::int32_t, std::int32_t>, 6> kBottom{
        {{16, 110}, {119, 213}, {222, 316}, {325, 420}, {428, 522}, {531, 625}}};
    ui::HitTable bottom;
    for (std::size_t i = 0; i < kBottom.size(); ++i) {
        bottom.push_back(make_box(abs, code::sales + static_cast<std::int32_t>(i), bar.x + kBottom[i].first, bar.y + 3,
                                  bar.x + kBottom[i].second, bar.y + 28, kHoverInvert));
    }
    if (!settings_.extras.classic_canvas) {
        // #311 (full edge hit areas, Modern only): the buttons also take the bar's last rows down to the window's
        // bottom edge (the original's boxes end at bar.y + 28), the outer ones reach the bar's corners; no highlight of
        // their own. A bar that does not touch the window's left / right edge ends at the bar picture (the gap fill
        // beside it belongs to the corner button).
        const ui::Extension& b = layout_.bottom_bar;
        const std::int32_t left = layout_.bottom_left_gap.w > 0 ? 0 : bar.x;
        const std::int32_t right = bar.x + ui::kBottomBarWidth + b.extra.w - 1;
        for (std::size_t i = 0; i < kBottom.size(); ++i) {
            const std::int32_t x1 = i == 0 ? left : bar.x + kBottom[i].first;
            const std::int32_t x2 = i + 1 == kBottom.size() ? right : bar.x + kBottom[i].second;
            bottom.push_back(make_box(abs, code::sales + static_cast<std::int32_t>(i), x1, bar.y + 3, x2,
                                      bar.y + ui::kBottomBarHeight - 1));
        }
    }
    bottom.push_back(ui::HitEntry{});
    t.push_back(std::move(bottom));
    // Left panel: DS:0x3102, or DS:0x3140 for the MENUQK icon cells with SYMBOLLEISTE EIN (main loop 4.3).
    const render::Rect mv = layout_.map_view;
    t.push_back(ui::left_panel_hits(layout_, settings_.quick_menu, !settings_.extras.classic_canvas,
                                    !settings_.extras.classic_canvas));
    // Right panels (DS:0x2B30, in dual mode DS:0x2DEE too).
    t.push_back(panel_hit_table(0, panel_geometry(0)));
    if (dual_) {
        t.push_back(panel_hit_table(1, panel_geometry(1)));
    }
    if (triple_) {
        t.push_back(panel_hit_table(2, panel_geometry(2)));
    }
    // Map view (DS:0x2AA0). In the dual view the original picks with window 1's camera (1e54:04a6 reads window
    // 5c31:0326 = 1): a click on window 0's map finds nothing there (verified in DOSBox, COMO: a station opens its
    // window from window 1 only), so the box covers window 1. Modern (#187): every view, picking in the one under the
    // mouse.
    ui::HitTable map;
    const bool every = dual_ && !settings_.extras.classic_canvas;
    for (int w = 0; w < (every ? map_views() : 1); ++w) {
        const render::Rect pick = every ? window_rect(w) : (dual_ ? window_rect(1) : mv);
        map.push_back(make_box(abs, code::map_view, pick.x, pick.y, pick.x + pick.w - 1, pick.y + pick.h - 1));
    }
    map.push_back(ui::HitEntry{});
    t.push_back(std::move(map));
    return t;
}

void GameApp::draw_full_map_screen() {
    full_redraw_ = false;
    if (hd_on_) {
        layers_.reset(canvas_.size());  // everything is drawn again: old tags would name pictures that are gone
    }
    layout_ = compute_layout();
    static_cast<void>(fit_third_view());  // #187: a smaller canvas may leave no room for three views
    if (dual_) {
        layout_.map_view = window_rect(0);
    }
    flow_.menu_x = layout_.system.x;  // the System menu opens under the (centred) System button
    camera_ = render::clamp_camera(camera_, bounds());
    if (dual_) {
        views_[1].camera = render::clamp_camera(views_[1].camera, window_bounds(1));
    }
    if (triple_) {
        views_[2].camera = render::clamp_camera(views_[2].camera, window_bounds(2));
    }
    map_hits_ = map_tables();
    quick_drawn_ = settings_.quick_menu;
    sats_ = {};
    level_peek_.reset();  // the whole screen is drawn anew
    ui::draw_map_screen(
        *desk_, layout_, frame_state(), res_.clock_names, [&](ui::Canvas& c) { paint_map_view(c.framebuffer()); },
        [&](ui::Canvas& /*c*/) {
            draw_panel(0, false);
            if (dual_) {
                draw_panel(1, true);
            }
            if (triple_) {
                draw_panel(2, true);
            }
        });
    draw_overlay_button(true);
    draw_picture_label(true);  // window 0's panel comes with the frame: its BMP label (and the #364 "c") goes on now
    sync_view_level();
    if (!fast_forward_ && !desk_->cursor().visible()) {  // turbo keeps the pointer hidden (#356)
        desk_->show_cursor();
    }
    // The right panel's vehicle grid and info (G13) lie over the panel pictures: open once, redraw with the screen.
    if (session_ && !game_windows_.contains("vehicle_panel")) {
        if (const WindowEntry* e = find_window("vehicle_panel")) {
            open_registered(*e);
        }
    } else {
        game_windows_.screen_redrawn(*window_ctx_);
    }
    drawn_hour_ = session_ ? session_->state().hour : 0;
    drawn_ticks_ = session_ ? session_->ticks() : 0;
    map_dirty_ = false;
}

void GameApp::redraw_map_view() {
    map_dirty_ = false;
    drawn_ticks_ = session_ ? session_->ticks() : 0;
    const ui::CursorPause pause(*desk_);
    const bool hovered = desk_->hover().suspend(desk_->canvas());
    if (level_peek_ && window_ctx_) {
        level_peek_->lift(*window_ctx_);  // #346: its saved background must not contain the window
    }
    paint_map_view(canvas_);
    if (layout_.map_view.y + layout_.map_view.h > layout_.bottom_row.y) {
        ui::draw_bottom_bar(*desk_, layout_);  // widescreen: the view runs under the bar
    }
    if (scroller_.options().any_extra()) {
        move_marker(0);  // remake extras (edge, wheel, drag, smooth): the marker follows every move
    }
    if (window_ctx_) {
        game_windows_.map_redrawn(*window_ctx_);  // non-modal windows over the map view (Umsatz, left sub-menus)
        if (level_peek_) {
            level_peek_->refresh(*window_ctx_);  // #325: the repaint wiped it and made its saved background stale
        }
    }
    desk_->hover().resume(desk_->canvas(), hovered);  // a resting cursor keeps its button highlighted
}

void GameApp::frame(std::int64_t elapsed_us, bool mouse_inside) {
    const auto start = std::chrono::steady_clock::now();
    times_ = {};
    frame_inner(elapsed_us, mouse_inside);
    if (desk_ && !modal_open()) {
        modal_base_ = desk_->stack().next_sequence();  // the windows saved after this belong to a modal dialog
    }
    times_.total_ns =
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
}

void GameApp::frame_inner(std::int64_t elapsed_us, bool mouse_inside) {
    // Outside Classic a money field abbreviates a number that does not fit (12,345 MRD, #152); Classic keeps the
    // original printer, which cuts the digits off on the left.
    ui::set_compact_money(classic_menu()               ? nullptr
                          : language() == Language::de ? &ui::kMoneySuffixesDe
                                                       : &ui::kMoneySuffixesEn);
    sync_texts();  // the menu language or Classic may have changed (#169)
    audio_->set_speed(settings_.speed);
    audio_->update(elapsed_us);
    tick_display_confirm(elapsed_us);
    if (!desk_) {
        return;
    }
    if (!exit_wipe_.done && !exit_wipe_.active && flow_.quit_requested() && !editor_requested_ &&
        !classic_restart_requested_) {
        exit_wipe_.active = true;  // the quit was confirmed: play the original's closing animation first
        desk_->hide_cursor();      // the original switches the cursor off (1107(0)) for the whole sequence
        // The original wipes the picture together with the confirm window (it stays up); the window has closed in the
        // UI by now, so the frame as it was when OK was pressed comes back.
        render::Framebuffer8& fb = desk_->canvas().framebuffer();
        if (exit_snapshot_.size().w == fb.width() && exit_snapshot_.size().h == fb.height()) {
            std::copy(exit_snapshot_.pixels().begin(), exit_snapshot_.pixels().end(), fb.pixels().begin());
        }
    }
    if (exit_wipe_.active) {
        step_exit_wipe(elapsed_us);
        return;
    }
    update_screen_area();
    if (pending_replay_) {
        const std::filesystem::path folder = std::move(*pending_replay_);
        pending_replay_.reset();
        static_cast<void>(open_replay(folder));
    }
    if (pending_load_) {
        const std::filesystem::path folder = std::move(*pending_load_);
        pending_load_.reset();
        if (load_from(folder, "quick save")) {
            show_quick_note(Text::quick_loaded_note);
        }
    }
    if (video_ || form_) {
        update_video(elapsed_us);
        return;
    }
    if (keybind_.is_open()) {
        keybind_.update(*desk_);  // like the help: it takes every input; nothing else runs meanwhile
        return;
    }
    if (help_.is_open()) {
        help_.update(*desk_);  // the help takes every input; nothing else runs meanwhile
        return;
    }
    if (log_window_.is_open()) {
        log_window_.update(*desk_);  // so does the message log
        return;
    }
    if (insight_.is_open()) {
        if (const std::optional<InsightJump> jump = insight_.update(*desk_)) {
            // A click on a row: the window has closed, the map goes to the vehicle or station.
            window_context().centre_map(jump->x, jump->y, jump->level);
        }
        return;  // the lists stand still like the help
    }
    if (const Language menu = language(); res_.art != nullptr && text_language_ != menu) {
        // The mods' replacements of the game's texts follow the menu language (the remake's own texts switch alone).
        text_language_ = menu;
        if (res_.art->set_text_language(menu)) {
            art_dirty_ = true;
        }
    }
    if (art_dirty_ && !windows_.is_open() && !game_windows_.modal_open()) {
        art_dirty_ = false;
        art_changed();
    }
    if (picture_job_ && screen_ == Screen::map) {
        poll_map_picture();  // BESSERE BILDER (#125): label, message when done
    }
    if (screen_ == Screen::title) {
        if (flow_.active() && !flow_.covered()) {
            flow_.update(*desk_);
        } else if (windows_.is_open()) {
            windows_.update(*desk_);
        } else if (game_windows_.modal_open()) {
            game_windows_.update(*window_ctx_);
        } else if (flow_.covered()) {
            flow_.uncover();  // the sub-window closed: back to the menu under it
        } else {
            flow_.open_menu(*desk_);  // the title always shows the menu
        }
    } else {
        update_map_screen(elapsed_us, mouse_inside);
    }
    quit_ = quit_ || (flow_.quit_requested() && (exit_wipe_.done || editor_requested_ || classic_restart_requested_));
}

void GameApp::snapshot_exit_frame() {
    if (desk_) {
        desk_->hide_cursor();  // the picture is shown without the cursor (and the button's hover highlight)
        desk_->hover().clear(desk_->canvas());
        exit_snapshot_ = desk_->canvas().framebuffer();
    }
}

constexpr std::int64_t kExitFadeUs = 500000;  // palette_fade_to_black(0x14): ~0.5 s measured

namespace {
constexpr std::int32_t kWipeTile = 40;

// Start value of the tile counter (21 + 3 * ring, the two centre rows continue towards the middle). On 640x480
// (16 x 12 tiles) the largest is 42; a larger canvas has more rings and so a larger maximum.
std::int32_t wipe_start(std::int32_t r, std::int32_t c, std::int32_t cols, std::int32_t rows) {
    const std::int32_t edge_c = std::min(c, cols - 1 - c);
    const std::int32_t edge_r = std::min(r, rows - 1 - r);
    const std::int32_t mid = rows / 2;
    const bool centre_row = (r == mid - 1 || r == mid) && edge_c >= edge_r;
    return 21 + 3 * (centre_row ? edge_c : std::min(edge_c, edge_r));
}

// Wall time of every pass. The original has no timer: a pass costs what its drawing costs. Fitted to a 70 Hz capture of
// the original (headless DOSBox, 25,000 cycles/ms, #425): about 1.29 ms per pass plus 1.39 us per black pixel drawn
// (a tile outline of half-size s adds 8 s - 4 pixels), which makes the black share grow almost linearly: 0.47 s on
// 640x480. A larger canvas has more tiles and more passes; it is sped up so the whole wipe never takes longer than the
// 640x480 one (every tile finishes its shrink before the fade starts).
std::vector<std::int64_t> wipe_pass_times(std::int32_t cols, std::int32_t rows, bool scale_to_reference) {
    constexpr double kPassOverheadUs = 1290.0;
    constexpr double kPixelUs = 1.39;
    std::int32_t passes = 0;
    for (std::int32_t r = 0; r < rows; ++r) {
        for (std::int32_t c = 0; c < cols; ++c) {
            passes = std::max(passes, wipe_start(r, c, cols, rows));
        }
    }
    std::vector<double> us(static_cast<std::size_t>(passes));
    double total = 0.0;
    for (std::int32_t p = 1; p <= passes; ++p) {
        double pixels = 0.0;
        for (std::int32_t r = 0; r < rows; ++r) {
            for (std::int32_t c = 0; c < cols; ++c) {
                const std::int32_t s = wipe_start(r, c, cols, rows) - p;
                if (s >= 1 && s <= 20) {
                    pixels += 8 * s - 4;
                }
            }
        }
        us[static_cast<std::size_t>(p - 1)] = kPassOverheadUs + kPixelUs * pixels;
        total += us[static_cast<std::size_t>(p - 1)];
    }
    double scale = 1.0;
    if (scale_to_reference) {
        double ref_total = 0.0;
        for (const std::int64_t v : wipe_pass_times(16, 12, false)) {
            ref_total += static_cast<double>(v);
        }
        scale = std::min(1.0, ref_total / total);
    }
    std::vector<std::int64_t> out(us.size());
    for (std::size_t i = 0; i < us.size(); ++i) {
        out[i] = std::max<std::int64_t>(1, std::llround(us[i] * scale));
    }
    return out;
}
}  // namespace

// #407: the original's quit animation (picture_tile_wipe mode 1, 2767:045e): a grid of 40 px tiles, every tile's
// picture shrinks to its centre; per pass each running tile counter drops by one and, at 20 or less, a rectangle
// outline of half-size = counter is drawn in black. Then the original fades the palette to black (~0.5 s measured),
// here a palette_layers() fade. Modern: a key or click skips it. Pacing and the larger-canvas rule: wipe_pass_times.
void GameApp::step_exit_wipe(std::int64_t elapsed_us) {
    constexpr std::int32_t kTile = kWipeTile;
    ExitWipe& w = exit_wipe_;
    ui::Canvas& canvas = desk_->canvas();
    const std::int32_t cols = (canvas.framebuffer().width() + kTile - 1) / kTile;
    const std::int32_t rows = (canvas.framebuffer().height() + kTile - 1) / kTile;
    if (w.pass_us.empty()) {
        w.pass_us = wipe_pass_times(cols, rows, true);
        w.passes = static_cast<std::int32_t>(w.pass_us.size());
    }
    if (!settings_.extras.classic_canvas && input().has_pending()) {
        input().discard_pending();  // Modern: any key or click ends the animation (Classic is not skippable)
        w.active = false;
        w.done = true;
        quit_ = true;
        return;
    }
    w.carry_us += elapsed_us;
    while (w.pass < w.passes && w.carry_us >= w.pass_us[static_cast<std::size_t>(w.pass)]) {
        w.carry_us -= w.pass_us[static_cast<std::size_t>(w.pass)];
        ++w.pass;
        for (std::int32_t c = 0; c < cols; ++c) {
            for (std::int32_t r = 0; r < rows; ++r) {
                const std::int32_t s = wipe_start(r, c, cols, rows) - w.pass;
                if (s < 0 || s > 20) {
                    continue;
                }
                canvas.outline(kTile * c + 20 - s, kTile * r + 20 - s, kTile * c + 19 + s, kTile * r + 19 + s, 0);
            }
        }
    }
    if (w.pass >= w.passes) {
        w.fade_us += w.carry_us;
        w.carry_us = 0;
        if (w.fade_us >= kExitFadeUs) {
            w.active = false;
            w.done = true;
            quit_ = true;
        }
    }
}

void GameApp::update_map_screen(std::int64_t elapsed_us, bool mouse_inside) {
    if (full_redraw_) {
        draw_full_map_screen();
    }
    update_pick_view();
    update_overlay_legend();
    if (!quick_note_.empty() && (quick_note_left_us_ -= elapsed_us) <= 0) {
        hide_quick_note();  // about 1.5 s of wall-clock time, also while the game is paused (#331)
    }
    reopen_settings_page();
    if (modal_open()) {
        armed_tool_ = 0;  // a pressed tool cell is dropped when something else takes the input
    }
    if (update_picture_show(elapsed_us)) {
        return;
    }
    if (flow_.active() && !flow_.covered()) {
        flow_.update(*desk_);
        return;
    }
    if (!notices_.empty()) {
        show_next_message();
        return;
    }
    if (windows_.is_open()) {
        windows_.update(*desk_);
        return;
    }
    if (game_windows_.modal_open()) {
        // The window's own event loop (ui.md 2.5): the game stands still; a message it queues is shown next frame.
        for (int i = 0; i < kPollsPerFrame && game_windows_.modal_open() && notices_.empty() &&
                        (!flow_.active() || flow_.covered());
             ++i) {
            game_windows_.update(*window_ctx_);
        }
        if (!game_windows_.modal_open() && pending_ != Pending::none) {
            window_closed();  // Spielinfo asked for a rule page: it opens now that the window has closed
            return;
        }
        if (!game_windows_.modal_open() && map_dirty_ && !modal_open()) {
            redraw_map_view();
        }
        if (const int tool = std::exchange(pending_info_tool_, -1); tool >= 0 && !game_windows_.modal_open()) {
            open_info_tool(tool);
        }
        return;
    }
    if (!mod_dialogs_.empty() && !return_to_title_) {
        open_next_mod_dialog();
        return;
    }
    if (flow_.covered() && !return_to_title_) {
        flow_.uncover();  // the System menu's sub-window closed: the menu has the input again (ui.md 5.3)
        return;
    }
    if (return_to_title_) {
        return_to_title_ = false;
        session_.reset();
        enter_title_screen();
        if (pending_video_) {
            const VideoEvent event = *pending_video_;
            pending_video_.reset();
            play_videos(event);
        }
        return;
    }
    if (fast_forward_ && !session_->state().fast_forward) {
        end_fast_forward();  // the game end cancelled it (economy.md 11)
    }
    // SCHNELLGANG: the empty table DS:0x0DF4, no shortcuts; Esc or a right click ends it. Modern (#204) polls the
    // hourglass boxes too: a click there, or anywhere (#337), raises the time multiplier.
    const ui::HitTable turbo_hits = fast_forward_ ? fast_forward_hits() : ui::HitTable{};
    const std::array<const ui::HitTable*, 1> turbo_tables{&turbo_hits};
    for (int i = 0; i < kPollsPerFrame && fast_forward_ && !modal_open(); ++i) {
        const std::uint16_t c =
            desk_
                ->poll({.fast_forward = true,
                        .any_left_click = !settings_.extras.classic_canvas,  // #337: the pointer may be hidden
                        .tables = turbo_hits.size() > 1 ? std::span<const ui::HitTable* const>{turbo_tables}
                                                        : std::span<const ui::HitTable* const>{}})
                .code;
        if (c == ui::event::escape) {
            end_fast_forward();
        } else if (c != 0) {
            raise_turbo();
        }
    }
    const auto map_screen_tables = [this] {
        // Non-modal windows (the Umsatz bar) first: they lie over the map view (ui.md 11).
        std::vector<const ui::HitTable*> tables;
        game_windows_.collect_tables(tables);
        for (const ui::HitTable& h : map_hits_) {
            tables.push_back(&h);
        }
        return tables;
    };
    if (!fast_forward_ && !modal_open() && (dual_ || split_drag_)) {
        static_cast<void>(split_drag(map_screen_tables()));  // Modern: drag window 1's panel column (#127)
    }
    for (int i = 0; i < kPollsPerFrame && !fast_forward_ && !modal_open(); ++i) {
        if (right_click_on_picture_button()) {
            cycle_picture_mode();  // #364: Modern; the right click is not the Esc of the poll below
            continue;
        }
        const std::vector<const ui::HitTable*> tables = map_screen_tables();
        const ui::PollResult r = desk_->poll({.tables = tables});
        if (r.map_scroll) {
            map_dirty_ = scroller_.scroll_code(camera_, *r.map_scroll, bounds()) || map_dirty_;
        }
        const std::uint16_t c = release_tool_click(r);
        note_left_panel_event(c);
        if (c != 0 && !learning_refuses(c) && !game_windows_.offer(*window_ctx_, c)) {
            dispatch(c);
        }
    }
    if (modal_open()) {
        bar_drag_ = -1;
        return;
    }
    update_bar_drag();
    update_satellite_hover();
    map_dirty_ = scroller_.update(camera_, elapsed_us / 1000, desk_->input().position(), mouse_inside, canvas_.size(),
                                  bounds()) ||
                 map_dirty_;
    run_ticks(elapsed_us);
    if (!session_ || flow_.active() || windows_.is_open()) {
        return;
    }
    if (session_->state().hour != drawn_hour_ && res_.ui.fonts.asc16s != nullptr) {
        const ui::CursorPause pause(*desk_);
        const bool hovered = desk_->hover().suspend(desk_->canvas());
        ui::draw_status_clock(desk_->canvas(), *res_.ui.fonts.asc16s, res_.clock_names, frame_state().time,
                              settings_.hour12, true, 0, layout_.clock_dx);
        desk_->hover().resume(desk_->canvas(), hovered);
        drawn_hour_ = session_->state().hour;
    }
    if (any_overlay_active() && refresh_overlays()) {
        map_dirty_ = true;  // #261: the levels changed (new game hour, another station)
    }
    if (replay_) {  // #266: the viewer's overlay changed (speed, pause, a command ran): the map is drawn again under it
        std::string hud;
        for (const auto& line : replay_hud_lines()) {
            hud += line.first + '\n';
        }
        if (hud != replay_hud_drawn_) {
            replay_hud_drawn_ = std::move(hud);
            map_dirty_ = true;
        }
    }
    if (map_dirty_ || session_->ticks() != drawn_ticks_) {
        redraw_map_view();
    }
}

std::uint16_t GameApp::release_tool_click(const ui::PollResult& r) {
    std::uint16_t c = r.code;
    if (c >= code::tool_first && c <= code::tool_last) {
        // The press only arms the cell; the tool opens on the release (ui.md 9).
        armed_tool_ = c;
        c = 0;
    }
    if (armed_tool_ == 0 || desk_->input().left_down()) {
        return c;
    }
    const std::uint16_t armed = std::exchange(armed_tool_, 0);
    if (r.hover && r.hover->id == armed) {
        OA4_LOG_TRACE("app", "tool cell {:#x} released", armed);
        return armed;
    }
    OA4_LOG_DEBUG("app", "tool cell {:#x}: released off the cell, nothing opened", armed);
    return c;
}

void GameApp::dispatch(std::uint16_t c) {
    if (panel_event(c)) {
        return;
    }
    switch (c) {
        case code::system:
            flow_.open_menu(*desk_);
            return;
        case ui::event::escape:
            // Remake comfort option (issue #34): the original keeps the sub-menus open on a right click (ui.md 9).
            if (settings_.extras.right_click_closes_menu) {
                close_last_submenu();
            }
            return;
        case code::map_view:
            OA4_LOG_TRACE("app", "map click at {},{}", desk_->input().position().x, desk_->input().position().y);
            if (const WindowEntry* e = find_window(Trigger::map_click, c)) {
                open_registered(*e);
            }
            return;
        default:
            break;
    }
    if (settings_.quick_menu && c >= code::trains && c <= code::project) {
        // command_button_dispatch 1177:0580 ignores 0x80..0x83 while SYMBOLLEISTE is on (also Alt-1..; ui.md 9).
        OA4_LOG_TRACE("app", "left panel event {:#x} ignored (Symbolleiste on)", c);
        return;
    }
    if (c >= code::sales && c <= code::growth) {
        static_cast<void>(audio_->play_clip(audio::clip::turn_page));  // command_button_dispatch 1177:05c0
    }
    // Bottom bar, left sub-menus and tools: the window registry (windows/registry.hpp).
    for (const Trigger trigger : {Trigger::bottom_bar, Trigger::left_panel, Trigger::tool}) {
        if (const WindowEntry* e = find_window(trigger, c)) {
            open_registered(*e);
            return;
        }
    }
    OA4_LOG_TRACE("app", "map screen event {:#x} ignored", c);
}

void GameApp::run_ticks(std::int64_t elapsed_us) {
    if (!session_ || modal_open() || return_to_title_) {
        return;
    }
    if (replay_) {
        auto_pause_pending_ = false;   // #267 pauses the player's game only, never a replay
        run_replay_ticks(elapsed_us);  // #266: the recording's pace, never the player's
        return;
    }
    if (auto_pause_pending_) {
        // #267: the message was read; the game stays paused until a click (the programmed pause's banner).
        auto_pause_pending_ = false;
        OA4_LOG_INFO("app", "auto-pause after a message");
        open_game_window("pause_banner");
        return;
    }
    // Modern turbo (#204): the multiplier only makes more of the same ticks due per real second.
    const int tenths = fast_forward_ ? turbo_tenths(turbo_step_) : 10;
    const std::uint32_t due = pacer_.advance(elapsed_us, settings_.speed, kMaxTicksPerFrame, tenths);
    const auto start = std::chrono::steady_clock::now();
    // Modern fast-forward caps the frame's tick work in real time, so the next poll (Esc, a right click) comes in
    // time on any PC; the ticks that did not fit are dropped. Classic keeps the plain tick count cap.
    const bool capped = fast_forward_ && !settings_.extras.classic_canvas;
    const std::uint32_t done =
        run_due_ticks(due, capped ? start + tick_time_budget_ : std::chrono::steady_clock::time_point::max());
    if (done < due && capped) {
        OA4_LOG_TRACE("app", "turbo x{}.{}: {} of {} ticks fit in the frame", tenths / 10, tenths % 10, done, due);
    }
    times_.sim_ns +=
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
}

std::uint32_t GameApp::run_due_ticks(std::uint32_t due, std::chrono::steady_clock::time_point deadline) {
    const std::int64_t deadline_ns =
        deadline == std::chrono::steady_clock::time_point::max()
            ? std::numeric_limits<std::int64_t>::max()
            : std::chrono::duration_cast<std::chrono::nanoseconds>(deadline.time_since_epoch()).count();
    return run_ticks_capped(
        due, deadline_ns,
        [] {
            return std::chrono::duration_cast<std::chrono::nanoseconds>(
                       std::chrono::steady_clock::now().time_since_epoch())
                .count();
        },
        [this] { return run_one_tick(); });
}

bool GameApp::run_one_tick() {
    const std::uint16_t day = session_->state().day;
    const std::uint16_t hour = session_->state().hour;
    const std::uint16_t month = session_->state().month;
    const sim::Outcome outcome = session_->tick();
    audio_->on_tick(session_->state());
    if (const sim::GameState& now = session_->state();
        now.month != month && !settings_.extras.classic_canvas && autosave_due(settings_.autosave, now.month)) {
        static_cast<void>(autosave());  // #260: the start of a new month (or quarter)
    }
    if (!game_windows_.empty() && desk_) {  // refresh of non-modal windows (the Umsatz bar, ui.md 11)
        if (session_->state().hour != hour) {
            game_windows_.hour(*window_ctx_);
        }
        if (session_->state().day != day) {
            game_windows_.day(*window_ctx_);
        }
    }
    sim::Events events = session_->take_events();
    if (!events.empty()) {
        handle_events(events);
    }
    queue_mod_messages();
    if (outcome != sim::Outcome::running) {
        // check_game_end (or a mod's game.end_check) pushed the game_lost event with the reason in b.
        std::int32_t reason = -1;
        for (const sim::Event& e : events) {
            if (e.kind == sim::EventKind::game_lost) {
                reason = e.b;
            }
        }
        end_game(outcome == sim::Outcome::won, reason);
        return false;
    }
    if (const sim::GameState& now = session_->state(); system_state_.pause.due(now.year, now.month, now.day)) {
        // Programmed pause (Pause Prog.): the game stops until a click (banner 15, ui.md 8.1).
        OA4_LOG_INFO("app", "programmed pause reached at {:03}-{:02}-{:02}", now.year, now.month, now.day);
        system_state_.pause.on = false;
        open_game_window("pause_banner");
        return false;
    }
    // The original's picture show and message box stop the game inside the tick.
    return notices_.empty();
}

void GameApp::handle_events(const sim::Events& events) {
    for (const sim::Event& e : events) {
        OA4_LOG_INFO("app", "event {} (a {}, b {})", static_cast<int>(e.kind), e.a, e.b);
        switch (e.kind) {
            case sim::EventKind::loan_reminder:
                log_kind_ = LogKind::bank;
                queue_message(kAdvisor, 9);  // economy.md 9.4
                break;
            case sim::EventKind::annual_report:
                log_kind_ = LogKind::advisor;
                queue_message(kAdvisor, e.b);  // economy.md 7: text 0x6D / 0x6E / 0x6F
                break;
            case sim::EventKind::market_message:
                // city-and-market.md 4.7: a = broker text id, b = speaker (PNAME 0x1F). An id outside DIAL is logged
                // with its values by queue_message and shows nothing.
                log_kind_ = LogKind::stock;
                queue_message(e.b, e.a);
                break;
            case sim::EventKind::news: {
                // city-and-market.md 6.2 / 6.8: b holds the portrait flags DS:0x2556..0x2559 before the effect.
                const auto flags = static_cast<std::uint32_t>(e.b);
                queue_news(static_cast<unsigned>(e.a), {.f2557 = (flags & 2U) != 0,
                                                        .f2559 = (flags & 8U) != 0,
                                                        .f2558 = (flags & 4U) != 0,
                                                        .f2556 = (flags & 1U) != 0});
                break;
            }
            case sim::EventKind::takeover_warning:
                // 4.5: 403b:04d6(0x23, 4, text DS:0x5884), an own text of the EXE.
                log_kind_ = LogKind::stock;
                if (const std::string text = exe_text(kTakeoverWarningText); !text.empty()) {
                    session_->message_text(text);
                    queue_message(kTakeoverSpeaker, kTakeoverDialog, text);
                }
                break;
            case sim::EventKind::milestone:
            case sim::EventKind::milestone2: {
                // economy.md 11: 58e8:0008(kind, n) prints n into the EXE format and shows it as an own text. The
                // track machine prints the threshold it passed (200, 500, 1000, 2000).
                const bool cash = e.kind == sim::EventKind::milestone;
                log_kind_ = LogKind::advisor;
                std::int64_t value = e.a;
                if (!cash) {
                    const sim::RuleParams params = session_ ? session_->rules().params : sim::RuleParams{};
                    const auto& t = params.milestone2_length;
                    value = e.a >= 1 && static_cast<std::size_t>(e.a) <= t.size()
                                ? static_cast<std::int64_t>(t[static_cast<std::size_t>(e.a - 1)])
                                : e.b;
                }
                const std::string format = exe_text(cash ? kMilestoneCashText : kMilestoneTrackText);
                if (format.find("%ld") != std::string::npos) {
                    const std::string text = fill_exe_format(format, std::to_string(value));
                    session_->message_text(text);  // 58e8:0008 prints into the message buffer
                    queue_message(kMilestoneSpeaker, kMilestoneDialog, text);
                } else if (!format.empty()) {
                    OA4_LOG_WARN("app", "milestone text without %ld; not shown");
                }
                break;
            }
            case sim::EventKind::holiday_greeting: {
                // ui.md 3.3: 403b:04d6(0x87, dialog, text) copies the text into the message buffer (also with
                // messages off), then show_message(0x87 + 1000, dialog + 10) with the flags of that moment.
                log_kind_ = LogKind::news;
                const std::uint32_t ds = e.a == 2 ? kChristmasText : kNewYearText;
                const std::string text = exe_text(ds);
                if (text.empty()) {
                    OA4_LOG_WARN("app", "greeting {} not shown: no text DS:{:#06x} in the executable tables", e.a, ds);
                    break;
                }
                session_->message_text(text);
                const auto flags = static_cast<std::uint32_t>(e.b);
                queue_message(kGreetingSpeaker, e.a + 10, text, false,
                              ui::PortraitRemap{.f2557 = (flags & 2U) != 0,
                                                .f2559 = (flags & 8U) != 0,
                                                .f2558 = (flags & 4U) != 0,
                                                .f2556 = (flags & 1U) != 0});
                break;
            }
            default:
                // transport_news: the city model fires it as news 3 (EventKind::news); takeover offers have no
                // message in the specs yet.
                break;
        }
        log_kind_.reset();
    }
}

void GameApp::queue_news(unsigned n, ui::PortraitRemap remap) {
    Notice notice;
    notice.news = n;
    notice.picture = news_picture(n);
    notice.palette = {.file = news_palette(n), .bank = PaletteChoice::kPalFile};
    // The English floppy has no NEWS<n>.256: its page is JOURNAL<k> + TITRE<n> + PHOTO<m> over PLTJ.COL bank k,
    // k = bit 7 of the event's A byte (news_notices.hpp, #274).
    if (res_.ui.pictures != nullptr && res_.ui.pictures->picture(notice.picture) == nullptr &&
        res_.ui.pictures->picture(kFloppyNewsPage) != nullptr) {
        const sim::city::City* city = session_ ? session_->city() : nullptr;
        const unsigned k = city != nullptr && n >= 1 && n <= 149 ? city->state.news.a(n) >> 7U : 0U;
        notice.picture = floppy_news_picture(n, k);
        notice.palette = {.file = kFloppyNewsPalette, .bank = static_cast<int>(k)};
    }
    notice.clip = std::string{audio::clip::news};
    const unsigned dialog = news_dialog(n);
    bool logged = false;
    if (dialog != 0) {
        auto m = resolve(kSecretary, static_cast<int>(dialog), {}, settings_.messages || log_active(), remap);
        if (m && log_active()) {
            record_log(*m, LogKind::news);
            logged = true;
        }
        if (settings_.messages) {
            notice.message = std::move(m);
        }
    }
    if (!logged && log_active()) {
        // A picture-only event: the log names it, the picture shows the rest.
        const sim::GameState& now = session_->state();
        const bool de = language() == Language::de;
        session_->message_log().add({.year = now.year,
                                     .month = static_cast<std::uint8_t>(now.month),
                                     .day = static_cast<std::uint8_t>(now.day),
                                     .hour = static_cast<std::uint8_t>(now.hour),
                                     .kind = LogKind::news,
                                     .speaker = log_kind_name(LogKind::news, language()),
                                     .text = news_title(n, de),
                                     .site = std::nullopt,
                                     .news = static_cast<std::uint8_t>(n)});
    }
    // 2767:08ae: with video on (not /NV) and n != 3, an existing RE_<n>.256 turns the show into the animated variant
    // (ui.md 3.2): that picture over PLTJ.COL bank 3 with RE_<n>.FLC playing inside it.
    if (settings_.news_videos && config_.news_videos && n != kNewsNeverAnimated && res_.ui.pictures != nullptr &&
        res_.ui.pictures->picture(news_animation_picture(n)) != nullptr) {
        notice.picture = news_animation_picture(n);
        notice.palette = {.file = kNewsAnimationPalette, .bank = kNewsAnimationBank};
        notice.animation = news_animation(n);
    }
    OA4_LOG_INFO("app", "news {:#04x}: picture {}{}, message {}", n, notice.picture,
                 notice.animation.empty() ? std::string{} : " with " + notice.animation,
                 notice.message ? std::format("{:#04x}", news_dialog(n)) : std::string{"none"});
    notices_.push_back(std::move(notice));
}

void GameApp::queue_intro() {
    Notice notice;
    notice.picture = kIntroPicture;
    notice.palette = {.file = "PLTI.COL", .bank = 3};
    notice.wait = false;
    if (const std::string text = exe_text(kIntroText); !text.empty()) {
        notice.message = resolve(kIntroSpeaker, kIntroDialog, text, settings_.messages || log_active(), std::nullopt);
        if (notice.message && log_active()) {
            record_log(*notice.message, LogKind::advisor);
        }
        if (!settings_.messages) {
            notice.message.reset();
        }
    }
    if (!notice.message) {
        return;  // messages off: the picture would only flash before the newspaper
    }
    OA4_LOG_INFO("app", "first new game of this run: intro picture and the secretary's greeting");
    notices_.push_back(std::move(notice));
}

void GameApp::drain_events() {
    if (!session_) {
        return;
    }
    if (sim::Events events = session_->take_events(); !events.empty()) {
        handle_events(events);
    }
}

ui::PortraitRemap GameApp::portrait_remap() const {
    const sim::city::City* city = session_ ? session_->city() : nullptr;
    if (city == nullptr) {
        return {};
    }
    const std::uint32_t f = sim::city::news_portrait_flags(*city);
    return {.f2557 = (f & 2U) != 0, .f2559 = (f & 8U) != 0, .f2558 = (f & 4U) != 0, .f2556 = (f & 1U) != 0};
}

std::string GameApp::exe_text(std::uint32_t ds) const {
    if (res_.tables == nullptr) {
        OA4_LOG_DEBUG("app", "no executable tables: the EXE text at DS:{:#06x} is not shown", ds);
        return {};
    }
    if (auto text = world::dgroup_text(res_.tables->text_windows, ds)) {
        return *text;
    }
    OA4_LOG_WARN("app", "the executable tables hold no text at DS:{:#06x}; its message is not shown", ds);
    return {};
}

void GameApp::queue_mod_messages() {
    for (const scripting::UiMessage& m : session_->take_mod_messages()) {
        OA4_LOG_INFO("mods", "message of mod '{}' ({}): {}", m.mod, log::untrusted(m.key), log::untrusted(m.text));
        queue_message(1000 + kAdvisor, 0, to_game_text(m.text), true);
    }
    // Dialogs of the ui scripts: shown one after another once no message or window is open (update_map_screen).
    for (scripting::UiDialog& d : session_->take_mod_dialogs()) {
        OA4_LOG_INFO("mods", "dialog {} of mod '{}' queued: '{}', {} field(s), {} button(s)", d.id, d.mod,
                     log::untrusted(d.title), d.fields.size(), d.buttons.size());
        mod_dialogs_.push_back(std::move(d));
    }
    // Suspensions and scripts that could not start (D5): always shown, also with messages off.
    for (const ModNotice& n : session_->take_mod_notices()) {
        const std::string text = mod_notice_text(n, language());
        OA4_LOG_INFO("mods", "mod notice shown: {}", log::untrusted(text));
        queue_message(1000 + kAdvisor, 0, text, true);
    }
}

void GameApp::report_mod_problems() {
    if (!config_.mods || config_.mods.get() == reported_mods_) {
        return;
    }
    reported_mods_ = config_.mods.get();
    for (const ModNotice& n : config_.mods->load_problems()) {
        const std::string text = mod_notice_text(n, language());
        OA4_LOG_INFO("mods", "mod notice shown: {}", log::untrusted(text));
        queue_message(1000 + kAdvisor, 0, text, true);
    }
}

void GameApp::report_mod_changes() {
    const save::ModComparison changes = session_->mod_changes();
    if (changes.empty()) {
        return;
    }
    std::string text = t(Text::mods_changed);
    for (std::size_t i = 0; i < changes.differences.size(); ++i) {
        if (i == 3) {
            text += " ...";
            break;
        }
        text += (i == 0 ? " " : ", ") + to_game_text(changes.differences[i].id);
    }
    OA4_LOG_INFO("app", "loaded game: {} mod difference(s) shown", changes.differences.size());
    queue_message(1000 + kAdvisor, 0, text, true);
}

bool GameApp::game_unsaved() const noexcept {
    return session_ != nullptr && screen_ == Screen::map && session_->ticks() != saved_ticks_;
}

void GameApp::end_to_main_menu() {
    if (!session_ || screen_ != Screen::map) {
        return;
    }
    OA4_LOG_INFO("app", "game ended to the main menu: '{}' ({})", session_->name(),
                 game_unsaved() ? "unsaved" : "saved or unchanged");
    static_cast<void>(record_replay());  // #266
    // No game-end music here: the player left on purpose, the title is as after a program start (#107).
    system_state_.pause = PauseProgram{};  // the programmed pause belongs to the game
    notices_.clear();
    mod_dialogs_.clear();
    return_to_title_ = true;  // update_map_screen drops the session once the Beenden window is gone
}

void GameApp::end_game(bool won, std::int32_t reason) {
    static_cast<void>(record_replay());  // #266: the whole game, up to its end
    const sim::GameState& s = session_->state();
    if (won) {
        OA4_LOG_INFO("app", "game won: '{}' cash {} DM", session_->name(), dm(s.cash));
        queue_own_text(Text::game_won);
    } else {
        // The original names no reason in a text: the takeover shows news 0x17, bankruptcy news 0x1F, then the CODES
        // ending. The remake's closing message (an own text) names the reason and, for a takeover, the share counts
        // the way the exchange shows them (x 10, city-and-market.md 4.1 / ui.md).
        Text id = Text::game_lost;
        std::vector<std::string> args;
        std::string why = "unknown (a mod's game.end_check)";
        if (reason == 0) {
            id = Text::game_lost_bankrupt;
            why = "bankrupt: cash <= 0";
        } else if (reason == 1) {
            id = Text::game_lost_year;
            why = "year 999 rolled over";
        } else if (reason == 2) {
            why = "hostile takeover";
            if (const sim::city::City* city = session_->simulation().city(); city != nullptr) {
                const std::int64_t holder = city->state.market.outside_holder;
                const std::int64_t total = city->tables.outstanding(0);
                id = Text::game_lost_takeover;
                args = {format_count(holder * 10, language()), format_count(total * 10, language())};
                why = std::format("hostile takeover: outside holder {} > half of the {} A-IV shares, player holds {}",
                                  holder, total, s.shares_held[0]);
            }
        }
        OA4_LOG_INFO("app", "game lost: '{}' {:03}-{:02}-{:02} {:02}:00, cash {} DM, reason {} = {}", session_->name(),
                     s.year, s.month, s.day, s.hour, dm(s.cash), reason, why);
        queue_message(1000 + kAdvisor, 0, fill_text(t(id), args), true);
    }
    audio_->game_end();
    return_to_title_ = true;
    // The launcher plays the win / lose video after the game has ended (A4.BAT: __ /PWIN, /PLOS).
    if (config_.videos) {
        pending_video_ = won ? VideoEvent::game_won : VideoEvent::game_lost;
    }
}

// --- videos -----------------------------------------------------------------------------------------------------

void GameApp::play_videos(VideoEvent event) {
    if (!res_.find_media || screen_ != Screen::title || !desk_) {
        return;
    }
    // Optionen VIDEOS off (Classic always plays): as if the player had skipped them, the title screen stays.
    if (!settings_.mux_videos && !settings_.extras.classic_canvas) {
        OA4_LOG_INFO("app", "videos are switched off in Optionen");
        return;
    }
    const bool german = language() == Language::de;
    std::vector<VideoStage> stages = resolve_stages(event, german, res_.find_media);
    const bool any_video =
        std::ranges::any_of(stages, [](const VideoStage& stage) { return !stage.form && !stage.videos.empty(); });
    if (!any_video) {
        OA4_LOG_INFO("app", "no videos for this event in the data folder");
        return;
    }
    OA4_LOG_INFO("app", "videos: {} step(s), {} voices", stages.size(), german ? "German" : "English");
    desk_->hide_cursor();
    audio_->interrupt_music(audio::music::off);
    stages_.assign(std::make_move_iterator(stages.begin()), std::make_move_iterator(stages.end()));
    if (!advance_stage()) {
        finish_videos();
    }
}

bool GameApp::advance_stage() {
    while (!stages_.empty()) {
        VideoStage stage = std::move(stages_.front());
        stages_.pop_front();
        if (!stage.form) {
            std::vector<std::vector<std::filesystem::path>> lists;
            lists.push_back(std::move(stage.videos));
            video_ = std::make_unique<VideoPlayer>(std::move(lists));
            return true;
        }
        if (config_.skip_registration) {
            OA4_LOG_INFO("app", "identification form (ACCRED) skipped: --skip-registration");
            continue;
        }
        // ACCRED.EXE: the identification form (data of the CD editions; skipped without them).
        std::optional<AccredAssets> assets = load_accred_assets(res_.find_media);
        if (!assets) {
            continue;
        }
        try {
            form_ = std::make_unique<AccredForm>(std::move(*assets), res_.cursor);
        } catch (const std::exception& e) {
            OA4_LOG_WARN("app", "identification form skipped: {}", e.what());
            continue;
        }
        // Classic is exact (only OK leaves it); Modern may skip it with Esc or a right click.
        form_->set_skippable(!settings_.extras.classic_canvas);
        OA4_LOG_INFO("app", "identification form (ACCRED)");
        return true;
    }
    return false;
}

void GameApp::finish_videos() {
    OA4_LOG_INFO("app", "videos done");
    video_.reset();
    form_.reset();
    stages_.clear();
    audio_->restore_music();
    desk_->hide_cursor();
    enter_title_screen();
}

const formats::Palette* GameApp::video_palette() const noexcept {
    if (form_) {
        return &form_->palette();
    }
    return video_ ? &video_->palette() : nullptr;
}

void GameApp::update_form(std::int64_t elapsed_us) {
    // The form reads the keys itself (its arrow keys move the pointer like the original's, Enter / Space click).
    ui::InputRouter& in = desk_->input();
    std::vector<ui::KeyInput> keys;
    while (const std::optional<ui::KeyInput> key = in.take_key()) {
        keys.push_back(*key);
    }
    const bool left = in.left_pressed_pending();
    const bool right = in.right_pressed_pending();
    in.clear_presses();
    const render::Point origin{(canvas_.width() - AccredForm::kSize.w) / 2,
                               (canvas_.height() - AccredForm::kSize.h) / 2};
    const render::Point at = in.position();
    form_->update(
        elapsed_us,
        {.keys = keys, .pointer = {at.x - origin.x, at.y - origin.y}, .left_pressed = left, .right_pressed = right});
    if (const std::optional<render::Point> to = form_->take_pointer_request()) {
        in.set_position({to->x + origin.x, to->y + origin.y});
    }
    if (form_->finished()) {
        if (form_->completed() && config_.persist_settings) {
            // The original leaves NAME.DAT (gender word, personal-save code, NUL) in the game folder; the remake never
            // reads it, so it goes to the player's data folder.
            const std::filesystem::path file = config_.dirs.root / "NAME.DAT";
            const std::string bytes = form_->name_dat();
            std::error_code ec;
            std::filesystem::create_directories(config_.dirs.root, ec);
            if (std::ofstream out(file, std::ios::binary); out) {
                out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
                OA4_LOG_INFO("app", "wrote {} ({} bytes)", file.string(), bytes.size());
            } else {
                OA4_LOG_WARN("app", "cannot write {}", file.string());
            }
        }
        form_.reset();
        if (advance_stage()) {
            update_video(0);
        } else {
            finish_videos();
        }
        return;
    }
    form_->draw(canvas_, in.position());
}

void GameApp::update_video(std::int64_t elapsed_us) {
    if (form_) {
        update_form(elapsed_us);
        return;
    }
    // NETMUX keys (spec "Where the original plays them"): Esc ends the list, S the video; the remake adds Space,
    // Enter and the mouse buttons (right = Esc, left = S).
    ui::InputRouter& in = desk_->input();
    const bool clicked = in.left_pressed_pending();
    bool list = false;
    bool one = clicked;
    for (int i = 0; i < kPollsPerFrame; ++i) {
        const ui::PollResult r = in.poll({});
        if (r.code == ui::event::escape) {
            list = true;
        } else if (r.code == ' ' || r.code == 's') {
            one = true;
        } else if (r.code == 0) {
            break;
        }
    }
    one = (in.take_input_flag() || one) && !list;
    if (list) {
        video_->skip_list(audio_.get());
    } else if (one) {
        video_->skip_video(audio_.get());
    }
    if (video_->update(elapsed_us, audio_.get())) {
        video_->draw(canvas_, settings_.extras.classic_canvas ? VideoStretch::canvas : VideoStretch::presentation);
        return;
    }
    video_.reset();
    if (advance_stage()) {
        update_video(0);  // the next step draws in this frame, like one list that goes on
    } else {
        finish_videos();
    }
}

std::optional<ui::ResolvedMessage> GameApp::resolve(int speaker, int dialog, const std::string& own_text, bool force,
                                                    std::optional<ui::PortraitRemap> remap) const {
    if (res_.ui.dial == nullptr || res_.ui.pname == nullptr) {
        OA4_LOG_WARN("app", "message speaker {} dialog {} not shown: no DIAL/PNAME texts", speaker, dialog);
        return std::nullopt;
    }
    try {
        // Messages off (Optionen NACHRICHT) or record 0xA0: show_message returns at once (ui.md 3 step 1).
        return ui::resolve_message({.speaker = speaker, .dialog = dialog, .own_text = own_text}, *res_.ui.dial,
                                   *res_.ui.pname, force || settings_.messages, remap.value_or(portrait_remap()));
    } catch (const std::exception& e) {
        OA4_LOG_WARN("app", "message speaker {} dialog {} not shown: {}", speaker, dialog, e.what());
        return std::nullopt;
    }
}

bool GameApp::log_active() const noexcept {
    return session_ != nullptr && !settings_.extras.classic_canvas;
}

void GameApp::record_log(const ui::ResolvedMessage& m, std::optional<LogKind> kind) {
    auto_pause_pending_ = settings_.extras.auto_pause_messages && settings_.messages;  // log_active(): Modern only
    const sim::GameState& now = session_->state();
    std::string text;
    for (const std::string& line : m.lines) {
        text += (text.empty() ? "" : " ") + line;
    }
    if (!kind) {
        kind = log_kind_;
    }
    if (!kind) {
        // Not named by an event handler: the window the player works in, else the advisor.
        const std::string_view top = game_windows_.top_name();
        if (top == "bank") {
            kind = LogKind::bank;
        } else if (top == "stock_market") {
            kind = LogKind::stock;
        } else if (top.starts_with("tool_")) {
            kind = LogKind::construction;
        } else {
            kind = m.portrait == 0x1C ? LogKind::bank : LogKind::advisor;
        }
    }
    LogEntry entry{.year = now.year,
                   .month = static_cast<std::uint8_t>(now.month),
                   .day = static_cast<std::uint8_t>(now.day),
                   .hour = static_cast<std::uint8_t>(now.hour),
                   .kind = *kind,
                   .speaker = m.title,
                   .text = std::move(text),
                   .site = std::nullopt};
    if (*kind == LogKind::construction) {
        entry.site = pending_site_;
    }
    pending_site_.reset();
    OA4_LOG_DEBUG("app", "message log: {:03}-{:02}-{:02} {} '{}'{}", entry.year, entry.month, entry.day,
                  log_kind_id(entry.kind), entry.text, entry.site ? " with a place" : "");
    session_->message_log().add(std::move(entry));
}

void GameApp::queue_message(int speaker, int dialog, const std::string& own_text, bool force,
                            std::optional<ui::PortraitRemap> remap) {
    // The log records the message whether the box is shown or not (Optionen NACHRICHT off); Classic has no log.
    const bool shown = force || settings_.messages;
    if (auto m = resolve(speaker, dialog, own_text, shown || log_active(), remap)) {
        if (log_active()) {
            record_log(*m);
        }
        if (shown) {
            notices_.push_back({.message = std::move(m)});
        }
    }
}

void GameApp::queue_plain_message(const std::string& own_text) {
    if (auto m = resolve(1000 + kAdvisor, 0, own_text, true, std::nullopt)) {
        m->title.clear();
        notices_.push_back({.message = std::move(m)});
    }
}

void GameApp::queue_own_text(Text text_id, bool force, int speaker) {
    queue_message(1000 + speaker, 0, t(text_id), force);
}

void GameApp::notify(Text text_id) {
    queue_own_text(text_id);
    if (desk_ && (screen_ == Screen::title || flow_.active()) && !notices_.empty() && notices_.back().message) {
        flow_.show_message(*desk_, *notices_.back().message);
        notices_.pop_back();
    }
}

void GameApp::show_next_message() {
    Notice n = std::move(notices_.front());
    notices_.pop_front();
    update_screen_area();
    if (n.picture.empty() || (!n.wait && !n.message)) {
        if (n.message) {
            flow_.show_message(*desk_, *n.message);
        }
        return;
    }
    const formats::IndexedImage* image = res_.ui.pictures != nullptr ? res_.ui.pictures->picture(n.picture) : nullptr;
    if (image == nullptr) {
        // The CD build stops with a file error here; the standalone build (its picture path is not at C:\ in a normal
        // install) goes on with the message alone, as does the remake, Classic and Modern alike (#301). Logged once.
        if (!news_picture_gap_logged_) {
            news_picture_gap_logged_ = true;
            OA4_LOG_INFO("app",
                         "news {:#04x}: picture {} is not in the data folder (import a CD edition for the news "
                         "pictures); news show their message only",
                         n.news, n.picture);
        } else {
            OA4_LOG_DEBUG("app", "news {:#04x}: picture {} missing; message only", n.news, n.picture);
        }
        if (n.message) {
            flow_.show_message(*desk_, *n.message);
        }
        return;
    }
    // 2767:08ae: the picture fills the 640x480 area with its own palette; the music stops while it is up.
    picture_saved_override_ = palette_override_;
    palette_override_ = n.palette;
    picture_music_ = !n.clip.empty();
    if (picture_music_) {
        audio_->interrupt_music(audio::music::off);
    }
    const render::Point origin =
        screen_ == Screen::map ? render::Point{layout_.dialog_area.x, layout_.dialog_area.y} : render::Point{};
    ui::PictureShow::Options options{.clip = n.clip, .wait = n.wait, .aborted_before = voice_aborted_};
    if (!n.animation.empty()) {
        options.animation = news_animation_options(n.animation);
    }
    picture_show_.open(*desk_, *image, origin, &picture_voice_, options);
    picture_message_ = std::move(n.message);
    picture_under_message_ = !n.wait;
    if (screen_ == Screen::map) {
        cover_outside(*image, n.palette, picture_under_message_);
    }
    update_screen_area();  // the intro's greeting opens over the picture, inside its area
    if (picture_under_message_ && picture_message_) {
        flow_.show_message(*desk_, *picture_message_);  // the intro's greeting over the still picture
        picture_message_.reset();
    }
}

void GameApp::cover_outside(const formats::IndexedImage& image, const PaletteChoice& palette, bool intro) {
    const render::Rect area{layout_.dialog_area.x, layout_.dialog_area.y, static_cast<std::int32_t>(image.width),
                            static_cast<std::int32_t>(image.height)};
    render::Framebuffer8& canvas = desk_->canvas().framebuffer();
    if (canvas.size() == render::Size{area.w, area.h}) {
        return;  // the Classic canvas: the picture is the whole screen
    }
    std::uint8_t black = 0;
    if (const formats::Palette* pal = res_.palettes ? res_.palettes(palette.file, palette.bank) : nullptr) {
        int best = 1 << 30;  // the darkest colour: palette index 0 is not black in every bank
        for (std::size_t i = 0; i < pal->colors.size(); ++i) {
            const int sum = pal->colors[i].r + pal->colors[i].g + pal->colors[i].b;
            if (sum < best) {
                best = sum;
                black = static_cast<std::uint8_t>(i);
            }
        }
    }
    const formats::IndexedImage* fill = intro && !settings_.extras.classic_canvas ? &image : nullptr;  // Modern (#102)
    outside_saved_ = canvas;
    outside_area_ = area;
    outside_saved_tags_.clear();
    if (hd_on_ && layers_.size() == canvas.size()) {
        outside_saved_tags_.assign(layers_.tags().begin(), layers_.tags().end());
    }
    intro_outside_ = render::fill_canvas_outside(fill, canvas, area, kTitleEdgeBand, black);
    outside_edge_fill_ = intro_outside_ && fill != nullptr;
    outside_picture_ = outside_edge_fill_ ? fill : nullptr;
    if (!intro_outside_) {
        outside_saved_ = {};
        outside_saved_tags_ = {};
    }
    if (intro_outside_ && hd_on_) {
        // The fill bypasses the canvas primitives, so the tags still name the map and the panel pictures: untag the
        // four strips around the picture, else their HD art would show wherever a fill pixel equals what they drew.
        const render::Size size = canvas.size();
        layers_.fill({0, 0, size.w, area.y}, ui::kNoTag);
        layers_.fill({0, area.y + area.h, size.w, size.h - area.y - area.h}, ui::kNoTag);
        layers_.fill({0, area.y, area.x, area.h}, ui::kNoTag);
        layers_.fill({area.x + area.w, area.y, size.w - area.x - area.w, area.h}, ui::kNoTag);
    }
    OA4_LOG_DEBUG("app", "picture: outside the {}x{} area {} (canvas {}x{})", area.w, area.h,
                  fill ? "edge fill" : "black", canvas.width(), canvas.height());
}

ui::PictureShow::Animation GameApp::news_animation_options(const std::string& file) {
    ui::PictureShow::Animation a;
    picture_flic_.reset();
    const std::vector<std::uint8_t> bytes =
        res_.ui.pictures != nullptr ? res_.ui.pictures->data_file(file) : std::vector<std::uint8_t>{};
    if (bytes.empty()) {
        // The original's 2767:024e fails the same way: the picture stays still, no clip, the two waits.
        OA4_LOG_ERROR("app", "news animation {} is missing; its picture is shown still", file);
    } else {
        try {
            picture_flic_ = std::make_unique<formats::Flic>(formats::read_flic(bytes, file));
            a.flic = picture_flic_.get();
            a.frame_us = ui::PictureShow::frame_us(*picture_flic_);
        } catch (const formats::FormatError& e) {
            OA4_LOG_ERROR("app", "news animation {} cannot be read ({}); its picture is shown still", file, e.what());
        }
    }
    const formats::Palette* base = res_.palettes ? res_.palettes(kNewsAnimationPalette, kNewsAnimationBank) : nullptr;
    if (base != nullptr) {
        a.palette = *base;
    } else {
        OA4_LOG_WARN("app", "{} bank {} is not available; the news animation starts from a grey palette",
                     kNewsAnimationPalette, kNewsAnimationBank);
        a.palette = formats::greyscale_palette();
    }
    return a;
}

bool GameApp::update_picture_show(std::int64_t elapsed_us) {
    if (!picture_show_.is_open()) {
        return false;
    }
    if (picture_under_message_) {
        if (flow_.active()) {
            flow_.update(*desk_);
        } else {
            close_picture_show();
            redraw_after_picture();
        }
        return true;
    }
    if (picture_show_.update(*desk_, elapsed_us)) {
        close_picture_show();
        redraw_after_picture();
        if (picture_message_) {
            flow_.show_message(*desk_, *picture_message_);  // news_event step 5, over the map screen again
            picture_message_.reset();
        }
    }
    return true;
}

void GameApp::close_picture_show() {
    voice_aborted_ = picture_show_.voice_aborted();
    {
        // Both restores with the pointer off: one drawn over the cover or the picture would put their pixels back
        // when it moves next.
        const ui::CursorPause pause(*desk_);
        if (std::exchange(intro_outside_, false) && !restore_outside()) {
            full_redraw_ = true;  // the map screen outside the picture's area was overwritten
        }
        picture_show_.close(*desk_);
    }
    palette_override_ = picture_saved_override_;
    picture_saved_override_.reset();
    picture_under_message_ = false;
    update_screen_area();  // news step 5's message opens over the map screen again
    if (picture_music_) {
        audio_->restore_music();  // 2767:0bb9
        picture_music_ = false;
    }
}

bool GameApp::restore_outside() {
    const render::Framebuffer8 saved = std::exchange(outside_saved_, {});
    const std::vector<std::uint16_t> tags = std::exchange(outside_saved_tags_, {});
    if (saved.size() != canvas_.size() || saved.size().w <= 0) {
        OA4_LOG_DEBUG("app", "picture: canvas {}x{} changed since the cover ({}x{}); the map screen is drawn anew",
                      canvas_.width(), canvas_.height(), saved.width(), saved.height());
        return false;
    }
    const render::Rect a = outside_area_;
    const bool with_tags = hd_on_ && layers_.size() == canvas_.size() && tags.size() == saved.pixels().size();
    for (std::int32_t y = 0; y < canvas_.height(); ++y) {
        const std::span<const std::uint8_t> from = saved.row(y);
        const std::span<std::uint8_t> to = canvas_.row(y);
        const bool inside = y >= a.y && y < a.y + a.h;
        const auto copy = [&](std::int32_t x0, std::int32_t x1) {
            if (x1 <= x0) {
                return;
            }
            std::copy(from.begin() + x0, from.begin() + x1, to.begin() + x0);
            if (with_tags) {
                const auto first = tags.begin() + static_cast<std::ptrdiff_t>(y) * canvas_.width() + x0;
                std::copy(first, first + (x1 - x0), layers_.row_from(x0, y).begin());
            }
        };
        if (inside) {
            copy(0, std::clamp(a.x, 0, canvas_.width()));
            copy(std::clamp(a.x + a.w, 0, canvas_.width()), canvas_.width());
        } else {
            copy(0, canvas_.width());
        }
    }
    if (with_tags) {
        layers_.mark_dirty({0, 0, canvas_.width(), canvas_.height()});
    }
    return true;
}

void GameApp::redraw_after_picture() {
    // A wider canvas: the cover outside the picture's area has to go before anything opens over the map screen again.
    // Deferred to the next frame, the redraw painted over the message box of news step 5, whose saved background was
    // the black cover: the box showed black and closing it left a black bar (#121).
    if (full_redraw_ && screen_ == Screen::map && desk_) {
        draw_full_map_screen();
    }
}

// --- scroll extras ----------------------------------------------------------------------------------------------

void GameApp::apply_scroll_options() {
    ui::ScrollOptions o = ui::ScrollOptions::classic();
    o.step = views_[0].step;
    o.smooth = settings_.extras.smooth_scrolling || force_smooth_;
    o.edge = settings_.extras.edge_scrolling;
    o.wheel = settings_.extras.wheel == WheelMode::scroll;
    // The Classic canvas is the original's view; magnified levels only while the wheel zooms, up to the setting.
    ui::MapZoom level = zoom_level_;
    if (settings_.extras.classic_canvas) {
        level.magnify = 1;  // the zoom stays: NORMAL / BREIT is the original's own (window 20)
    } else if (level.magnify > 1) {
        level.magnify =
            settings_.extras.wheel == WheelMode::zoom
                ? std::clamp(level.magnify, 1, std::clamp(settings_.extras.max_magnify, 1, render::kMaxMagnify))
                : 1;
    }
    if (level != zoom_level_) {
        set_zoom_level(level, {layout_.map_view.w / 2, layout_.map_view.h / 2});
    }
    o.drag = settings_.extras.drag_scrolling;
    scroller_.set_options(o);
}

void GameApp::force_smooth_scrolling() {
    force_smooth_ = true;
    apply_scroll_options();
}

void GameApp::scroll_key_held(render::ScrollDir dir, bool held) {
    if (held && (help_.is_open() || keybind_.is_open() || log_window_.is_open() || insight_.is_open())) {
        return;  // the arrows scroll the help; a release still reaches the scroller
    }
    scroller_.set_key_held(dir, held);
}

bool GameApp::map_arrows_ready() const {
    return !settings_.extras.classic_canvas && screen_ == Screen::map && !windows_.is_open() && !help_.is_open() &&
           !keybind_.is_open() && !game_windows_.modal_open() && !(flow_.active() && !flow_.covered());
}

bool GameApp::arrow_scroll(render::ScrollDir dir, bool down, bool repeat) {
    const bool ready = map_arrows_ready();
    if (scroller_.options().smooth) {
        if (!repeat) {
            scroller_.set_key_held(dir, down && ready);  // a release always reaches the scroller
        }
        return ready;
    }
    if (ready && down) {
        using ui::event::scroll_down;
        std::uint16_t code = 0;
        switch (dir) {
            case render::ScrollDir::up:
                code = ui::event::scroll_up;
                break;
            case render::ScrollDir::down:
                code = scroll_down;
                break;
            case render::ScrollDir::left:
                code = ui::event::scroll_left;
                break;
            default:
                code = ui::event::scroll_right;
                break;
        }
        map_dirty_ = scroller_.scroll_code(camera_, code, bounds()) || map_dirty_;
    }
    return ready;
}

void GameApp::release_scroll_keys() {
    scroller_.release_keys();
}

void GameApp::wheel(float dx, float dy, bool shift, render::Point at) {
    if (!desk_) {
        return;
    }
    if (help_.is_open() || keybind_.is_open() || log_window_.is_open() || insight_.is_open()) {
        if (const int notches = ui::take_wheel_notches(modal_rest_, dy); notches != 0) {
            help_.wheel(*desk_, notches);
            log_window_.wheel(*desk_, notches);
            keybind_.wheel(*desk_, notches);
            insight_.wheel(*desk_, notches);
        }
        return;
    }
    // A window with a scrolling list takes the wheel first (also on the title screen: Patches, Mods, the
    // Neues Spiel list with more than ten maps).
    if (flow_.list_window_open() && !windows_.is_open()) {
        if (const int notches = ui::take_wheel_notches(modal_rest_, dy); notches != 0) {
            static_cast<void>(flow_.scroll_list(*desk_, -notches));
        }
        return;
    }
    if (alt_held_ && !settings_.extras.classic_canvas && screen_ == Screen::map && !windows_.is_open() &&
        !(flow_.active() && !flow_.covered()) && wheel_over_map(at) && wheel_level(dy, at)) {
        return;
    }
    if (shift && !settings_.extras.classic_canvas && screen_ == Screen::map && !windows_.is_open() &&
        game_windows_.modal_open() && wheel_build_height(dy)) {
        return;
    }
    if (windows_.is_open() || game_windows_.modal_open()) {
        const int notches = ui::take_wheel_notches(modal_rest_, dy);
        if (notches == 0) {
            return;
        }
        if (windows_.is_open()) {
            windows_.wheel(*desk_, notches, at);
        } else {
            game_windows_.wheel(*window_ctx_, notches, at);
        }
        return;
    }
    // Below this point nothing modal is open. The topmost element under the pointer gets the wheel (#106, #130):
    // the System menu (Spieltakt row, remake extra #76), else the map view; panels, bars, tool windows and the
    // satellite ignore it.
    if (flow_.active() && !flow_.covered()) {
        if (!settings_.extras.classic_canvas && flow_.menu_item_at(at) == ui::system_menu::speed) {
            if (const int notches = ui::take_wheel_notches(modal_rest_, dy); notches != 0) {
                set_speed(settings_.speed + 2 * notches);
                settings_changed();
            }
        }
        return;
    }
    if (screen_ != Screen::map || modal_open() || !wheel_over_map(at)) {
        return;
    }
    if (dual_ && !settings_.extras.classic_canvas) {
        if (const std::optional<int> w = view_at(at)) {
            wheel_view(*w, dx, dy, shift, at);  // #187: the view under the mouse, each with its own zoom
        }
        return;
    }
    if (settings_.extras.wheel == WheelMode::zoom && !settings_.extras.classic_canvas) {
        const int notches = ui::take_wheel_notches(zoom_rest_, dy);
        const ui::MapZoom level = ui::step_map_zoom(zoom_level_, notches, settings_.extras.max_magnify);
        if (level != zoom_level_) {
            const render::Rect view = layout_.map_view;
            // Around the mouse over the map view.
            set_zoom_level(level, {at.x - view.x, at.y - view.y});
        }
        return;
    }
    map_dirty_ = scroller_.wheel(camera_, dx, dy, shift, bounds()) || map_dirty_;
}

bool GameApp::wheel_level(float dy, render::Point at) {
    const int window = dual_ ? view_at(at).value_or(1) : 0;  // #336: the view under the mouse
    if (level_peek_ && peek_window_ != window) {
        hide_level_peek();  // #347: it follows the view under the pointer, before this view's map is repainted
    }
    const bool manual = game_windows_.contains("view_level");
    int notches = ui::take_wheel_notches(level_rest_, dy);
    int level = views_[static_cast<std::size_t>(window)].level;
    bool handled = !game_windows_.modal_open() || manual;
    for (; notches != 0; notches += notches > 0 ? -1 : 1) {
        const int dir = notches > 0 ? 1 : -1;
        if (game_windows_.modal_open()) {
            // The topmost modal window decides: a map tool or the EBENE window steps; any other keeps the wheel.
            const std::optional<int> stepped = game_windows_.level_wheel(*window_ctx_, dir);
            if (!stepped) {
                return false;
            }
            level = *stepped;
            handled = true;
        } else {
            std::optional<WindowContext::MapViewSettings> s = window_ctx_->map_view_settings(window);
            if (!s) {
                return false;
            }
            s->level = std::clamp(s->level + dir, 0, 15);
            set_view_settings(window, *s);
            level = s->level;
        }
    }
    if (!handled) {
        return false;
    }
    if (!manual) {
        show_level_peek(window, level);
    }
    return true;
}

bool GameApp::wheel_build_height(float dy) {
    // The tool decides at the first notch whether it has a build height; without one the wheel goes on as before (the
    // rest is not taken then).
    if (!game_windows_.build_height(*window_ctx_, 0)) {
        return false;
    }
    for (int notches = ui::take_wheel_notches(modal_rest_, dy); notches != 0; notches += notches > 0 ? -1 : 1) {
        const std::optional<int> h = game_windows_.build_height(*window_ctx_, notches > 0 ? 1 : -1);
        OA4_LOG_DEBUG("app", "Shift + wheel: build height {}", h.value_or(0));
    }
    return true;
}

void GameApp::show_level_peek(int window, int level) {
    if (!level_peek_) {
        panel_window_ = peek_window_ = window;
        level_peek_ = std::make_unique<LevelPeek>();
        const ui::CursorPause pause(*desk_);
        level_peek_->open(*window_ctx_);
    }
    level_peek_->set_level(*window_ctx_, level);
    OA4_LOG_DEBUG("app", "level window shown for Alt + wheel: window {}, level {}", window, level);
}

void GameApp::set_alt_held(bool held) {
    alt_held_ = held;
    if (!held) {
        hide_level_peek();  // #326: the level window stays while Alt is held
    }
}

render::Point GameApp::level_peek_at() const noexcept {
    return level_peek_ ? level_peek_->at() : render::Point{};
}

void GameApp::hide_level_peek() {
    if (level_peek_ && desk_) {
        const ui::CursorPause pause(*desk_);
        level_peek_->close(*window_ctx_);
    }
    level_peek_.reset();
}

void GameApp::show_quick_note(Text id) {
    if (!desk_ || screen_ != Screen::map || settings_.extras.classic_canvas) {
        return;  // Classic has no quick save
    }
    quick_note_ = to_small_text(text(id, language()));
    quick_note_left_us_ = 1'500'000;
    quick_note_rect_ = {};
    const ui::CursorPause pause(*desk_);
    const bool hovered = desk_->hover().suspend(desk_->canvas());
    draw_quick_note({0, 0, canvas_.width(), canvas_.height()});
    desk_->hover().resume(desk_->canvas(), hovered);
    OA4_LOG_DEBUG("app", "quick note shown: '{}' at ({}, {})", quick_note_, quick_note_rect_.x, quick_note_rect_.y);
}

void GameApp::hide_quick_note() {
    if (quick_note_.empty()) {
        return;
    }
    quick_note_.clear();
    map_dirty_ = true;  // the map picture brings the covered pixels back (also after a window that is open now)
    OA4_LOG_DEBUG("app", "quick note hidden");
}

void GameApp::draw_quick_note(render::Rect clip) {
    // #366: the same box as the turbo message (#204): FMT window frame with a white 16-row text field, 8 pixels of
    // margin around it, a clear gap below the 16-pixel System menu bar.
    constexpr std::int32_t kBarHeight = 16;
    constexpr std::int32_t kGap = 8;
    constexpr std::int32_t kMargin = 8;
    constexpr std::int32_t kHeight = 40;
    if (quick_note_.empty() || !desk_) {
        return;
    }
    const std::int32_t text_w = 8 * static_cast<std::int32_t>(quick_note_.size());
    const std::int32_t w = text_w + 4 * kMargin;
    const std::int32_t x = std::clamp(layout_.system.x + (144 - w) / 2, 0, std::max(0, canvas_.width() - w));
    const render::Rect box{x, kBarHeight + kGap, w, kHeight};
    quick_note_rect_ = box;
    if (render::intersect(box, clip).empty()) {
        return;
    }
    formats::FmtRecord field;
    field.type = 'D';
    field.kind = formats::fmt_kind_of('D');
    field.numbers = {kMargin, 10, w - 2 * kMargin, 20};
    field.text = quick_note_;
    const formats::A4Fmt fmt(std::vector<formats::FmtWindow>{{.id = 0,
                                                              .width = static_cast<std::uint32_t>(w),
                                                              .height = static_cast<std::uint32_t>(kHeight),
                                                              .offset = 0,
                                                              .records = {std::move(field)}}});
    ui::FmtRenderer(fmt, desk_->resources().fonts).draw(desk_->canvas(), 0, box.x, box.y);
}

bool GameApp::wheel_over_map(render::Point at) const {
    const render::Rect view = dual_ ? window_rect(1) : layout_.map_view;
    const render::Rect view0 = layout_.map_view;
    const auto inside = [at](const render::Rect& r) {
        return at.x >= r.x && at.y >= r.y && at.x < r.x + r.w && at.y < r.y + r.h;
    };
    // The view reaches under the bottom bar row in widescreen; the bar (gaps included) is on top. Modern (#187):
    // every split view.
    const bool over =
        dual_ && !settings_.extras.classic_canvas ? view_at(at).has_value() : (inside(view) || inside(view0));
    if (!over || inside(layout_.bottom_row)) {
        return false;
    }
    // Something drawn over the view (a non-modal window, a panel) is hit first in the tables the clicks use.
    std::vector<const ui::HitTable*> tables;
    game_windows_.collect_tables(tables);
    for (const ui::HitTable& h : map_hits_) {
        tables.push_back(&h);
    }
    const std::optional<ui::HitResult> hit = ui::hit_test(tables, at, {0, 0});
    return !hit || hit->id == code::map_view;
}

void GameApp::set_zoom_level(ui::MapZoom level, render::Point anchor) {
    OA4_LOG_DEBUG("app", "map zoom {}/{}x -> {}/{}x around ({}, {})", zoom_level_.zoom, zoom_level_.magnify, level.zoom,
                  level.magnify, anchor.x, anchor.y);
    const ui::MapZoom old = std::exchange(zoom_level_, level);
    views_[0].zoom = level.zoom;  // the wheel's half size is BREIT of window 20
    camera_ = ui::zoom_camera(camera_, anchor, old, level, bounds(), settings_.extras.smooth_scrolling);
    scroller_.set_magnify(level.magnify);
    map_dirty_ = true;
}

void GameApp::drag_begin(render::Point canvas) {
    if (screen_ == Screen::map && !modal_open()) {
        // Modern (#187): the drag scrolls the view it starts in, wherever the mouse goes; Classic window 0.
        drag_view_ = 0;
        if (dual_ && !settings_.extras.classic_canvas) {
            drag_view_ = view_at(canvas).value_or(0);
        }
        scroller_.drag_begin(canvas);
    }
}

void GameApp::drag_move(render::Point canvas) {
    if (scroller_.dragging() && screen_ == Screen::map && !modal_open()) {
        const int w = drag_view_ < map_views() ? drag_view_ : 0;
        if (w == 0) {
            map_dirty_ = scroller_.drag_move(camera_, canvas, bounds()) || map_dirty_;
        } else if (scroller_.drag_move(window_camera(w), canvas, window_bounds(w))) {
            map_dirty_ = true;
            move_marker(w);
        }
    }
}

void GameApp::drag_end() {
    scroller_.drag_end();
}

PaletteChoice GameApp::palette() const {
    if (palette_override_) {
        return *palette_override_;
    }
    return palette_layers().screen;
}

GameApp::PaletteLayers GameApp::palette_layers() const {
    PaletteLayers out = unfaded_palette_layers();
    if (exit_wipe_.active && exit_wipe_.fade_us > 0) {
        out.fade_percent = std::max(0, 100 - static_cast<int>(exit_wipe_.fade_us * 100 / kExitFadeUs));
    }
    return out;
}

GameApp::PaletteLayers GameApp::unfaded_palette_layers() const {
    PaletteLayers out;
    out.screen = screen_palette();
    if (!palette_override_) {
        return out;
    }
    out.window = palette_override_;
    if (const formats::Palette* live = picture_show_.is_open() ? picture_show_.palette() : nullptr) {
        out.window_palette = *live;  // the news animation's palette as it is now (ui.md 3.2)
    }
    // The Börse picture fills the centred 640x480 area (WindowContext::dialog_origin); its broker messages open at
    // the original's x = screen width - 416 and belong to it too.
    // A wider canvas under a full-screen picture: the title edge fill is the picture's (the whole screen in its
    // palette); a black cover is shown true black whatever its palette index is in the picture's palette (#135: index
    // 0 or the darkest entry of PLTJ.COL is bright green once the news animation has changed the colours).
    const bool black_outside = intro_outside_ && !outside_edge_fill_;
    if (intro_outside_ && outside_edge_fill_) {
        out.window_areas.push_back({0, 0, canvas_.width(), canvas_.height()});
    }
    out.window_areas.push_back(screen_ == Screen::map ? layout_.dialog_area : render::Rect{0, 0, 640, 480});
    if (flow_.message_open() && desk_ && desk_->resources().fmt != nullptr) {
        try {
            const formats::FmtWindow& box = desk_->resources().fmt->window(ui::MessageBox::kWindowId);
            const render::Point o = flow_.message_origin();
            out.window_areas.push_back(
                {o.x, o.y, static_cast<std::int32_t>(box.width), static_cast<std::int32_t>(box.height)});
        } catch (const std::exception& e) {
            OA4_LOG_DEBUG("app", "message box size unknown ({}): its area keeps the screen palette", e.what());
        }
    }
    out.outside_percent = black_outside ? 0 : kOutsideBrightness;
    return out;
}

std::optional<render::FocusView> GameApp::focus_view() const {
    if (settings_.extras.classic_canvas || !desk_) {
        return std::nullopt;
    }
    if (video_) {
        // The video's picture at the window height in the 4:3 of the original's monitor; a 320x200 one doubled on the
        // canvas, its rows stretched evenly by the presentation (#95).
        const render::Size drawn = VideoPlayer::drawn_size(video_->frame_size(), VideoStretch::presentation);
        if (drawn.w <= 0 || drawn.h <= 0) {
            return std::nullopt;
        }
        const render::Rect area{(canvas_.width() - drawn.w) / 2, (canvas_.height() - drawn.h) / 2, drawn.w, drawn.h};
        const bool mode13h = drawn != video_->frame_size() && drawn.w == ui::kClassicScreen.w;
        return render::FocusView{.area = area,
                                 .display = mode13h ? render::Size{ui::kClassicScreen.w, ui::kClassicScreen.h} : drawn};
    }
    const render::Rect area = layout_.dialog_area;
    if (screen_ != Screen::map || area.empty() || canvas_.size() == render::Size{area.w, area.h}) {
        return std::nullopt;
    }
    // News pictures and clips and the intro picture fill the original's whole screen (ui.md 3.1, 3.2; #110). Of the
    // bottom bar's screens only the Börse does (STOCK.256 over the whole 640x480 screen, ui.md 15.1; #131); Umsatz,
    // Bericht, Filialen, Wachstum and Bank are windows over the map screen.
    if (picture_show_.is_open() || game_windows_.contains("stock_market")) {
        return render::FocusView{.area = area, .display = {area.w, area.h}};
    }
    return std::nullopt;
}

void GameApp::update_screen_area() {
    if (desk_) {
        const std::optional<render::FocusView> focus = focus_view();
        desk_->set_screen_area(focus ? std::optional<render::Rect>{focus->area} : std::nullopt);
    }
}

PaletteChoice GameApp::screen_palette() const {
    if (screen_ == Screen::title || !session_) {
        return {"PLTI.COL", 3};
    }
    const sim::GameState& s = session_->state();
    const render::MapPaletteChoice c = render::map_palette_for(s.month, s.hour, settings_.day_night);
    return {std::string{c.file}, c.bank};
}

// --- windows ----------------------------------------------------------------------------------------------------

render::Point GameApp::window_position(render::Size size) const {
    const render::Rect area = screen_ == Screen::map ? layout_.dialog_area : render::Rect{0, 0, 640, 480};
    return {area.x + (area.w - size.w) / 2, area.y + (area.h - size.h) / 2};
}

void GameApp::open_window(ModalWindow window) {
    window.on_closed = [this, own = std::move(window.on_closed)] {
        if (own) {
            own();
        }
        window_closed();
    };
    windows_.open(*desk_, std::move(window));
}

bool GameApp::open_registered(const WindowEntry& entry) {
    if (!desk_) {
        return false;
    }
    if (entry.trigger == Trigger::left_panel && !settings_.extras.classic_canvas) {
        // Remake (#206, Modern only): one left sub-menu at a time. The original leaves the other one open.
        for (const std::string_view name : {"submenu_trains", "submenu_build", "submenu_project"}) {
            if (name != entry.name) {
                static_cast<void>(game_windows_.close_one(*window_ctx_, name));
            }
        }
    }
    // #325: the passive level window goes first; a window opened over it would save its picture as background and
    // bring it back (stale level number, old map patch) when it closes.
    hide_level_peek();
    return game_windows_.open(*window_ctx_, entry);
}

bool GameApp::open_game_window(std::string_view name) {
    if (!desk_) {
        return false;
    }
    if (screen_ == Screen::map && full_redraw_) {
        draw_full_map_screen();
    }
    if (!window_ctx_->open_window(name)) {
        return false;
    }
    if (session_) {
        session_->notify_mod_ui(scripting::UiEvent::window_opened, name);
        queue_mod_messages();
    }
    return true;
}

void GameApp::open_legacy_window(LegacyWindow window) {
    switch (window) {
        case LegacyWindow::bank:
            open_bank();
            break;
        case LegacyWindow::report:
            open_report();
            break;
        case LegacyWindow::info:
            flow_.close(*desk_);
            menu_return_ = false;
            open_info();
            break;
        case LegacyWindow::rules_fixes:
        case LegacyWindow::rules_tweaks:
            // Spielinfo's PATCHES / SPIELREGELN: the page opens when the Spielinfo window has closed
            // (update_map_screen).
            pending_ = Pending::rules_from_info;
            pending_mode_ = window == LegacyWindow::rules_fixes ? RuleMode::fixes : RuleMode::tweaks;
            break;
    }
}

void GameApp::window_closed() {
    if (mods_page_) {
        close_mods();
    }
    if (const int id = std::exchange(pending_extras_, 0); id != 0) {
        run_mod_extras(id);
        return;
    }
    if (std::exchange(pending_support_, false) && desk_) {
        open_support_bundle();
        return;
    }
    if (std::exchange(support_return_, false) && desk_) {
        open_mods();
        return;
    }
    if (const Pending p = std::exchange(pending_, Pending::none); p != Pending::none && desk_) {
        open_rules(pending_mode_);
        return;
    }
    if (menu_return_ && desk_) {
        menu_return_ = false;
        flow_.open_menu(*desk_);
    }
}

void GameApp::refresh_window(const ModalWindow& fresh) {
    if (ModalWindow* w = windows_.mutable_window()) {
        w->caption = fresh.caption;
        w->buttons = fresh.buttons;
        w->layout = fresh.layout;
    }
}

void GameApp::open_note(Text caption) {
    OA4_LOG_WARN("app", "window '{}' is not implemented yet", text(caption, Language::en));
    const render::Size size{320, 104};
    ModalWindow w;
    w.name = text(caption, Language::en);
    w.save_id = kNoteId;
    const render::Point at = window_position(size);
    w.rect = {at.x, at.y, size.w, size.h};
    w.caption = t(caption);
    w.buttons = {{.id = 1000, .rect = {112, 70, 96, 22}, .label = t(Text::ok)}};
    const std::string note = t(Text::not_implemented);
    w.paint = [note](ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
        draw_label(c, f, {o.x + 16, o.y + 40}, note);
    };
    open_window(std::move(w));
}

void GameApp::open_report() {
    if (!session_) {
        return;
    }
    const render::Size size{480, 392};
    ModalWindow w;
    w.name = "report";
    w.save_id = kReportId;
    const render::Point at = window_position(size);
    w.rect = {at.x, at.y, size.w, size.h};
    w.caption = t(Text::balance_sheet);
    w.buttons = {{.id = 1000, .rect = {192, 362, 96, 22}, .label = t(Text::ok)}};
    const Language lang = language();
    const sim::GameState* s = &session_->state();
    w.paint = [s, lang](ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
        const unsigned col = sim::fiscal_column(s->month);
        struct Row {
            Text label;
            std::int64_t units;  // 64-bit: cash and the values holding it (#152)
            bool gap_after;
        };
        const std::array<Row, 18> rows{{{Text::cash, s->cash, false},
                                        {Text::land, s->land, false},
                                        {Text::buildings, s->buildings, false},
                                        {Text::vehicles, s->vehicles, false},
                                        {Text::subsidiaries, s->subsidiaries, false},
                                        {Text::shares, s->shares, false},
                                        {Text::total_assets, s->aktiva[col], true},
                                        {Text::loans, s->loans, false},
                                        {Text::income_tax, s->income_tax, false},
                                        {Text::wealth_tax, s->wealth_tax, false},
                                        {Text::liabilities, s->liabilities[col], true},
                                        {Text::share_capital, s->stammkapital, false},
                                        {Text::retained_profit, s->profit, false},
                                        {Text::equity, s->capital[col], true},
                                        {Text::revenue_ytd, s->revenue_col[col], false},
                                        {Text::expenses_ytd, s->expenses_col[col], false},
                                        {Text::profit_ytd, s->ytd_profit, false},
                                        {Text::tax_due, std::max(s->tax_due, 0), false}}};
        std::int32_t y = o.y + 32;
        for (const Row& r : rows) {
            draw_label(c, f, {o.x + 16, y}, text(r.label, lang));
            draw_label_right(c, f, o.x + 464, y, format_dm(dm(r.units), lang));
            y += 17;
            if (r.gap_after) {
                c.line(o.x + 16, y + 2, o.x + 463, y + 2, ui::colour::grey);
                y += 6;
            }
        }
    };
    open_window(std::move(w));
}

void GameApp::open_bank() {
    if (!session_) {
        return;
    }
    // Opening the window is a player command (the opening check fixes the visit's rate, economy.md 9.1-9.2); the
    // simulation stands still while the window is open, so it runs at once (Simulation::execute_now).
    const sim::cmd::Result opening = session_->simulation().execute_now(sim::cmd::BankOpen{});
    if (!opening.ok()) {
        OA4_LOG_INFO("app", "bank refused: {} message ({:#x}, {:#x})", sim::cmd::reason_name(opening.reason),
                     opening.message_a, opening.message_b);
        if (opening.message_a == 0) {
            queue_own_text(Text::bank_closed, true, kBanker);  // the original's message 0x404 is not in the spec
        } else {
            queue_message(kBanker, opening.message_b);
        }
        return;
    }
    const sim::GameState& st = session_->state();
    OA4_LOG_INFO("app", "bank open: rate {} %, limit {} units, loans {} units", opening.code,
                 sim::bank::loan_limit(st, session_->rules()), st.loans);
    static_cast<void>(audio_->play_clip(audio::clip::enter_bank));  // 58ff:0060 (G9: into windows/bank.cpp)
    open_window(bank_window());
}

ModalWindow GameApp::bank_window() {
    const render::Size size{432, 300};
    ModalWindow w;
    w.name = "bank";
    w.save_id = kBankId;
    const render::Point at = window_position(size);
    w.rect = {at.x, at.y, size.w, size.h};
    w.caption = t(Text::bank);
    w.buttons = {{.id = kBankTerm1, .rect = {200, 98, 28, 20}, .label = "1"},
                 {.id = kBankTerm1 + 1, .rect = {232, 98, 28, 20}, .label = "2"},
                 {.id = kBankTerm1 + 2, .rect = {264, 98, 28, 20}, .label = "3"},
                 {.id = kBankLeft, .rect = {330, 74, 20, 20}, .label = "<"},
                 {.id = kBankRight, .rect = {352, 74, 20, 20}, .label = ">"},
                 {.id = kBankUp, .rect = {378, 74, 20, 20}, .label = "+"},
                 {.id = kBankDown, .rect = {400, 74, 20, 20}, .label = "-"},
                 {.id = kBankOk, .rect = {104, 270, 104, 22}, .label = t(Text::ok)},
                 {.id = kBankClose, .rect = {224, 270, 104, 22}, .label = t(Text::close)}};
    w.on_click = [this](std::int32_t id) { return bank_click(id) ? WindowAction::close : WindowAction::redraw; };
    w.paint = [this](ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
        const sim::GameState& s = session_->state();
        const Language lang = language();
        draw_label(c, f, {o.x + 16, o.y + 34}, t(Text::rate));
        draw_label(c, f, {o.x + 200, o.y + 34}, std::format("{} %", s.bank_rate));
        // Limit as the window shows it (economy.md 9.2): clamped to 0..999,999,999, 0 when cash > 1e9 units.
        std::int32_t limit = std::clamp(sim::bank::loan_limit(s, session_->rules()), 0, 999'999'999);
        if (s.cash > session_->rules().params.bank_rich_cash) {
            limit = 0;
        }
        draw_label(c, f, {o.x + 16, o.y + 54}, t(Text::credit_limit));
        draw_value_box(c, {o.x + 200, o.y + 50, 216, 20});
        draw_label_right(c, f, o.x + 412, o.y + 52, format_dm(dm(limit), lang));
        // Amount: nine digits of units (entered digit by digit) and the fixed last DM digit.
        draw_label(c, f, {o.x + 16, o.y + 78}, t(Text::amount));
        draw_value_box(c, {o.x + 200, o.y + 74, 120, 20});
        draw_label(c, f, {o.x + 204, o.y + 76}, std::format("{:09}0 DM", bank_amount_));
        c.line(o.x + 204 + 8 * bank_cursor_, o.y + 91, o.x + 211 + 8 * bank_cursor_, o.y + 91, ui::colour::black);
        draw_label(c, f, {o.x + 16, o.y + 102}, t(Text::term));
        draw_label(c, f, {o.x + 300, o.y + 102},
                   bank_term_ == 1 ? t(Text::year_one) : std::format("{} {}", bank_term_, t(Text::years)));
        draw_label(c, f, {o.x + 16, o.y + 126}, t(Text::interest));
        draw_value_box(c, {o.x + 200, o.y + 122, 216, 20});
        draw_label_right(
            c, f, o.x + 412, o.y + 124,
            format_dm(dm(sim::bank::loan_interest(s, bank_amount_, s.bank_rate, bank_term_, session_->rules().params)),
                      lang));
        draw_label(c, f, {o.x + 16, o.y + 152}, t(Text::loans));
        for (std::size_t k = 0; k < s.loan_slots.size(); ++k) {
            const sim::Loan& l = s.loan_slots[k];
            const std::int32_t y = o.y + 170 + 18 * static_cast<std::int32_t>(k);
            if (l.empty()) {
                continue;
            }
            const unsigned month = (l.due >> 8U) & 0xFFU;
            const std::string mon = month >= 1 && month <= 12 ? res_.clock_names.month[month - 1] : "???";
            draw_label_right(c, f, o.x + 192, y, format_dm(dm(l.amount), lang));
            draw_label(c, f, {o.x + 200, y},
                       std::format("{} {:03} {} {:02}  {} %", t(Text::due), l.due >> 16U, mon, l.due & 0xFFU, l.rate));
        }
    };
    return w;
}

bool GameApp::bank_click(std::int32_t id) {
    const sim::GameState& s = session_->state();  // read-only: the loan goes through LoanTake
    if (id == kBankClose) {
        return true;
    }
    if (s.cash > session_->rules().params.bank_rich_cash) {
        queue_message(kBanker, 0x5A);  // no loans for rich companies (economy.md 9.2)
        return false;
    }
    const std::int32_t place = pow10(kBankDigits - 1 - bank_cursor_);
    const std::int32_t digit = (bank_amount_ / place) % 10;
    switch (id) {
        case kBankTerm1:
        case kBankTerm1 + 1:
        case kBankTerm1 + 2:
            bank_term_ = static_cast<unsigned>(id - kBankTerm1 + 1);
            return false;
        case kBankLeft:
            bank_cursor_ = std::max(0, bank_cursor_ - 1);
            return false;
        case kBankRight:
            bank_cursor_ = std::min(kBankDigits - 1, bank_cursor_ + 1);
            return false;
        case kBankUp:  // wrap 9 -> 0, no carry
            bank_amount_ += digit == 9 ? -9 * place : place;
            return false;
        case kBankDown:
            bank_amount_ += digit == 0 ? 9 * place : -place;
            return false;
        case kBankOk:
            break;
        default:
            return false;
    }
    // Banker portrait 0x1C + size class by the digit count of loans + amount (economy.md 9.3 step 1).
    const std::int64_t total = static_cast<std::int64_t>(s.loans) + bank_amount_;
    const std::size_t digits = std::to_string(total < 0 ? -total : total).size();
    const int speaker = kBanker + (digits < 5 ? 0 : (digits <= 7 ? 1 : 2));
    const sim::cmd::Result out = session_->simulation().execute_now(
        sim::cmd::LoanTake{.amount = bank_amount_, .term = static_cast<std::int32_t>(bank_term_)});
    OA4_LOG_INFO("app", "loan of {} units for {} year(s) at {} %: {}, slot {}, interest {}", bank_amount_, bank_term_,
                 s.bank_rate, sim::cmd::reason_name(out.reason), out.index, out.amount);
    switch (out.reason) {
        case sim::cmd::Reason::none:
            drain_events();  // big-loan news 0x32: its picture show comes over the bank window (economy.md 9.3)
            break;
        case sim::cmd::Reason::no_loan_slot:
            if (out.message_a != 0) {  // English floppy: the banker's dialogue line (#274)
                queue_message(out.message_a, out.message_b);
                break;
            }
            queue_own_text(Text::no_loan_slot, true, speaker);  // the original's message 0x404 is not in the spec
            break;
        default:
            if (out.message_a != 0) {
                queue_message(out.message_a, out.message_b);
            } else {
                OA4_LOG_WARN("app", "loan refused without a banker text: {}", sim::cmd::reason_name(out.reason));
            }
            break;
    }
    return false;
}

// --- rule options -----------------------------------------------------------------------------------------------

void GameApp::open_rules(RuleMode mode) {
    const bool running = screen_ == Screen::map && session_ != nullptr;
    if (running) {
        rules_view_ = session_->rules();
    }
    // The rule-changing remake extras sit on the tweaks page (#101), switchable also in a running game; never in
    // Classic.
    Extras* extras = settings_.extras.classic_canvas ? nullptr : &settings_.extras;
    rules_page_ = std::make_unique<RulePage>(running ? rules_view_ : new_rules_, language(), running, mode,
                                             running ? nullptr : &new_fixes_profile_, extras);
    if (running) {
        // #148: a rule is locked when set_rule to another value would be refused now (Classic, its class, the state).
        rules_page_->set_lock_check([this](const sim::OptionInfo& info) -> std::optional<Text> {
            if (!session_) {
                return std::nullopt;
            }
            const sim::RuleOptions& now = session_->rules();
            if (!now.modern_construction) {
                return Text::rule_lock_classic;
            }
            std::int32_t other = 0;
            if (info.is_switch()) {
                other = sim::option_flag(now, info) ? 0 : 1;
            } else {
                other = sim::option_number(now, info) == info.min ? info.max : info.min;
            }
            return rule_lock_text(session_->simulation().rule_lock(sim::cmd::make_set_rule(info.id, other)));
        });
    }
    rules_window_ = std::make_unique<RuleWindow>(*rules_page_);
    OA4_LOG_INFO("app", "{} page, {}", mode == RuleMode::fixes ? "bug fixes" : "gameplay tweaks",
                 running ? "running game (locked rules dimmed)" : "new game");
    open_window(rules_window());
}

// The rule page in the look of Optionen (#103, rule_window.hpp): it draws itself; the events go to the RuleWindow,
// and every change is remembered at once.
ModalWindow GameApp::rules_window() {
    const render::Size size = rules_window_->fit(desk_->canvas().framebuffer().size());
    ModalWindow w;
    w.name = "rules";
    w.save_id = kRulesId;
    render::Point at = window_position(size);
    at.y = settings_page_y(at.y, desk_->canvas().framebuffer().height(), size.h);  // above the bottom bar (#158)
    w.rect = {at.x, at.y, size.w, size.h};
    w.caption = t(rules_page_->mode() == RuleMode::fixes ? Text::bug_fixes : Text::gameplay_tweaks);
    w.draw_all = [this](render::Point origin) {
        // Modern: locked rules at 30 % opacity (#209); Classic keeps the dark grey look.
        const PaletteChoice pc = palette();
        const bool modern = !settings_.extras.classic_canvas && res_.palettes;
        rules_window_->set_palette(modern ? res_.palettes(pc.file, pc.bank) : nullptr);
        return rules_window_->draw(*desk_, desk_->window_defaults, origin);
    };
    const auto act = [](RuleWindow::Action a) {
        if (a == RuleWindow::Action::close) {
            return WindowAction::close;
        }
        return a == RuleWindow::Action::redraw ? WindowAction::redraw : WindowAction::keep;
    };
    w.on_click = [this, act](std::int32_t id) {
        const Extras before = settings_.extras;
        const WindowAction a = act(rules_window_->click(id));
        rules_remember();
        if (rules_page_->read_only() && settings_.extras != before) {
            settings_changed();  // a remake extra in a running game: stored at once like Optionen
        }
        return a;
    };
    w.on_hover = [this, act](std::int32_t id) { return act(rules_window_->hover(id)); };
    w.on_wheel = [this, act](int notches, render::Point /*at*/) { return act(rules_window_->wheel(notches)); };
    w.on_key = [this, act](std::uint16_t code) { return act(rules_window_->key(code)); };
    w.on_poll = [this, act, at](ui::Desktop& desk) { return act(rules_window_->track(desk.input(), at)); };
    // A value field being typed: Enter commits it, Esc restores it (#104); otherwise Enter clicks and Esc closes.
    w.on_enter = [this] {
        if (!rules_page_->editing()) {
            return false;
        }
        rules_page_->finish_edit();
        rules_remember();
        return true;
    };
    w.on_escape = [this] {
        if (!rules_page_->editing()) {
            return false;
        }
        rules_page_->cancel_edit();
        OA4_LOG_INFO("app", "rule value edit cancelled");
        return true;
    };
    return w;
}

// The choice becomes the default of the next run (openA4.json), not part of any save.
void GameApp::rules_remember() {
    if (rules_page_->read_only()) {
        // A running game (#148): every changed option becomes a set_rule command (journaled, so replays carry it); the
        // view then shows what the game took, so a refused change springs back.
        if (!session_) {
            return;
        }
        const sim::RuleOptions before = session_->rules();
        bool changed = false;
        for (const sim::OptionInfo& info : sim::option_catalogue()) {
            const auto value = [&info](const sim::RuleOptions& r) {
                return info.is_switch() ? std::int32_t{sim::option_flag(r, info) ? 1 : 0} : sim::option_number(r, info);
            };
            if (value(rules_view_) != value(before)) {
                changed = session_->change_rule(info, value(rules_view_)).ok() || changed;
            }
        }
        rules_view_.fix = session_->rules().fix;
        rules_view_.tweak = session_->rules().tweak;
        if (changed) {
            saved_ticks_ = std::numeric_limits<std::uint64_t>::max();  // the game changed since its last save
        }
        return;
    }
    settings_.rules = new_rules_;
    settings_.fixes_profile = new_fixes_profile_;
    settings_changed();
}
// --- mods -------------------------------------------------------------------------------------------------------

std::vector<std::size_t> GameApp::new_game_maps() const {
    std::vector<std::string> loaded;
    const bool know_mods = config_.mods && config_.mods->loaded() != nullptr;
    if (know_mods) {
        loaded = config_.mods->loaded()->resolution().load_order_ids();
    }
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < config_.maps.size(); ++i) {
        const std::string& mod = config_.maps[i].mod;
        if (config_.maps[i].own) {
            // Own maps (#416) are a Modern feature; Classic lists the original's slots only.
            if (!settings_.extras.classic_canvas) {
                out.push_back(i);
            }
        } else if (mod.empty() || !know_mods || std::ranges::find(loaded, mod) != loaded.end()) {
            out.push_back(i);
        }
    }
    return out;
}

void GameApp::open_mods() {
    if (!desk_) {
        return;
    }
    flow_.close(*desk_);
    menu_return_ = screen_ == Screen::title;
    mods_page_ =
        std::make_unique<ModsPage>(config_.mods, settings_.mods, language(), screen_ == Screen::map && session_);
    OA4_LOG_INFO("app", "mod manager opened: {} entries{}", mods_page_->rows().size(),
                 mods_page_->running() ? " (running game: game-changing mods locked)" : "");
    ModsHooks hooks;
    hooks.changed = [this](const ModChoices& choices) {
        settings_.mods = choices;
        settings_changed();
    };
    hooks.open_folder = [this] { return config_.open_folder && config_.open_folder(config_.dirs.mods); };
    hooks.refresh = [this](const ModalWindow& fresh) { refresh_window(fresh); };
    hooks.activate_extras = [this](int id) { pending_extras_ = id; };
    hooks.support_bundle = [this] { pending_support_ = true; };
    if (screen_ == Screen::map && session_ && session_->mods() != nullptr && session_->mods()->ui() != nullptr) {
        mods_page_->set_extras(session_->mods()->ui()->extras_entries());
    }
    open_window(build_mods_window(*mods_page_, hooks, window_position(kModsWindowSize)));
}

void GameApp::open_next_mod_dialog() {
    if (!desk_ || mod_dialogs_.empty()) {
        return;
    }
    const auto state = std::make_shared<ModDialogState>();
    state->dialog = std::move(mod_dialogs_.front());
    mod_dialogs_.pop_front();
    OA4_LOG_INFO("mods", "dialog {} of mod '{}' shown", state->dialog.id, state->dialog.mod);
    ModalWindow w = build_mod_dialog_window(state, language(), window_position(mod_dialog_size(state->dialog)));
    w.on_closed = [this, state] { finish_mod_dialog(*state); };
    shown_mod_dialog_ = state;
    open_window(std::move(w));
}

void GameApp::finish_mod_dialog(ModDialogState& state) {
    if (shown_mod_dialog_.get() != &state) {
        return;  // dropped with the canvas (set_canvas queued it again) or with the game
    }
    shown_mod_dialog_.reset();
    const std::string button = state.chosen.empty() ? mod_dialog_cancel_button(state.dialog) : state.chosen;
    std::vector<std::pair<std::string, std::int64_t>> values;
    for (const scripting::UiDialogField& f : state.dialog.fields) {
        values.emplace_back(f.id, f.value);
    }
    scripting::ModsUi* ui = session_ && session_->mods() != nullptr ? session_->mods()->ui() : nullptr;
    if (ui == nullptr) {
        OA4_LOG_WARN("mods", "dialog {} of mod '{}' closed without a ui context", state.dialog.id, state.dialog.mod);
        return;
    }
    OA4_LOG_INFO("mods", "dialog {} of mod '{}' closed with '{}'{}", state.dialog.id, state.dialog.mod,
                 log::untrusted(button), state.chosen.empty() ? " (cancelled)" : "");
    static_cast<void>(ui->close_dialog(state.dialog.id, button, values));
    queue_mod_messages();  // on_close may show messages or open the next dialog
}

void GameApp::run_mod_extras(int id) {
    scripting::ModsUi* ui = session_ && session_->mods() != nullptr ? session_->mods()->ui() : nullptr;
    if (ui == nullptr) {
        OA4_LOG_WARN("mods", "Extras entry {} chosen without a ui context", id);
        return;
    }
    OA4_LOG_INFO("mods", "Extras entry {} runs", id);
    static_cast<void>(ui->activate_extras(id));
    queue_mod_messages();
}

void GameApp::open_support_bundle() {
    const SupportBundleResult r = write_game_support_bundle(config_.dirs, config_.mods.get(), settings_.mods);
    support_return_ = true;
    open_window(build_support_bundle_window(r, language(), config_.open_folder, window_position(kSupportWindowSize)));
}

// The selection is stored while the page changes it; new games and loads use the rebuilt set (D3 (c): a running game
// keeps its own copies of the mods).
void GameApp::close_mods() {
    mods_page_.reset();
    if (!config_.mods || config_.mods->choices() == settings_.mods) {
        return;
    }
    OA4_LOG_INFO("app", "mod selection changed: loading the installed mods again");
    config_.mods = std::make_shared<const GameMods>(config_.dirs.mods, config_.mods->language(), settings_.mods);
    // Cosmetic content follows the selection at once, also in a running game (D3 (c)).
    if (res_.art != nullptr) {
        res_.art->apply_mods(config_.mods.get());
        art_dirty_ = true;  // drawn again once the window stack is free
    }
}

void GameApp::art_changed() {
    OA4_LOG_INFO("app", "cosmetic mods changed: the {} is drawn again with the new art",
                 screen_ == Screen::title ? "title screen" : "map screen");
    hd_on_ = false;  // update_hd_mode attaches the plane again if the new art has HD files
    if (desk_) {
        desk_->canvas().set_layers(nullptr);
    }
    update_hd_mode();
    rebuild_desktop();
}

void GameApp::set_presentation_scale(std::int32_t scale) {
    present_scale_ = scale;
    update_hd_mode();
}

void GameApp::update_hd_mode() {
    if (res_.art != nullptr && res_.art->generation() != art_generation_) {
        art_generation_ = res_.art->generation();
        sprite_scales_ = res_.art->sprite_scales();
        picture_scales_ = res_.art->picture_scales();
    }
    const bool want = res_.art != nullptr && !settings_.extras.classic_canvas && present_scale_ >= 2 &&
                      (!sprite_scales_.empty() || !picture_scales_.empty());
    if (want != hd_on_) {
        hd_on_ = want;
        OA4_LOG_INFO("app", "HD art {} (presentation scale {}, sprite scales {}, picture scales {})",
                     hd_on_ ? "on" : "off", present_scale_, sprite_scales_.size(), picture_scales_.size());
        if (desk_) {
            if (!hd_on_) {
                desk_->canvas().set_layers(nullptr);
            }
            rebuild_desktop();  // the tags of what is on the screen
        }
    }
    if (hd_on_ && screen_ == Screen::map && session_ && map_art_scale() != hd_map_tried_) {
        map_dirty_ = true;  // a new art scale (zoom, magnifier, window size): a new HD map picture
    }
}

HdFrame GameApp::hd_frame() {
    HdFrame f;
    if (!hd_on_ || !desk_) {
        return f;
    }
    f.plane = &layers_;
    f.picture_scale = render::choose_art_scale(present_scale_, picture_scales_);
    if (screen_ == Screen::map && session_ && hd_map_scale_ > 1 && res_.art != nullptr) {
        const render::HdSpriteSet* set = res_.art->hd_sprites(hd_map_scale_);
        f.map = {.canvas = &hd_map_.canvas(),
                 .snapshot = &hd_snapshot_,
                 .magnifier = hd_magnifier_,
                 .reference = set != nullptr ? set->reference : nullptr,
                 .version = hd_map_.version(),
                 .history = &hd_map_};
    }
    return f;
}

// --- info -------------------------------------------------------------------------------------------------------

void GameApp::open_info() {
    if (screen_ != Screen::map || !session_) {
        open_note(Text::info);
        return;
    }
    open_window(info_window());
}

ModalWindow GameApp::info_window() {
    const render::Size size{464, 168};
    ModalWindow w;
    w.name = "info";
    w.save_id = kInfoId;
    const render::Point at = window_position(size);
    w.rect = {at.x, at.y, size.w, size.h};
    w.caption = t(Text::info);
    w.buttons = {{.id = 1000, .rect = {16, 134, 152, 22}, .label = t(Text::bug_fixes)},
                 {.id = 1002, .rect = {176, 134, 136, 22}, .label = t(Text::gameplay_tweaks)},
                 {.id = 1001, .rect = {320, 134, 120, 22}, .label = t(Text::ok)}};
    const sim::GameState& s = session_->state();
    const std::string month = s.month >= 1 && s.month <= 12 ? res_.clock_names.month[s.month - 1U] : "???";
    const std::string date = std::format("Y {:03} {} {:02}", s.year, month, s.day);
    const std::string name = session_->name();  // already in the game encoding
    // The marker: shown whenever any rule option is on (a game with original rules says so too).
    const bool modified = !session_->rules().vanilla();
    const std::string rules = t(modified ? Text::modified_rules : Text::original_rules);
    const std::array<std::string, 3> labels{t(Text::info_map), t(Text::info_date), t(Text::info_rules)};
    w.paint = [labels, name, date, rules, modified](ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
        draw_label(c, f, {o.x + 16, o.y + 38}, labels[0]);
        draw_label(c, f, {o.x + 120, o.y + 38}, name);
        draw_label(c, f, {o.x + 16, o.y + 64}, labels[1]);
        draw_label(c, f, {o.x + 120, o.y + 64}, date);
        draw_label(c, f, {o.x + 16, o.y + 90}, labels[2]);
        draw_value_box(c, {o.x + 120, o.y + 86, 328, 22});
        if (modified) {
            c.box(o.x + 121, o.y + 87, o.x + 446, o.y + 106, ui::colour::hover_yellow);
        }
        draw_label(c, f, {o.x + 128, o.y + 89}, rules);
    };
    w.on_click = [this](std::int32_t id) {
        if (id == 1000 || id == 1002) {
            pending_ = Pending::rules_from_info;
            pending_mode_ = id == 1000 ? RuleMode::fixes : RuleMode::tweaks;
        }
        return WindowAction::close;
    };
    return w;
}

sim::city::BasePriceSource GameApp::stock_bases() const {
    sim::city::BasePriceSource bases;
    bases.day_night = settings_.day_night;
    ui::PictureSource* files = res_.ui.pictures;
    if (files == nullptr) {
        return bases;
    }
    const std::array<std::vector<std::uint8_t>, 3> palettes{files->data_file("PLT1.COL"), files->data_file("PLT2.COL"),
                                                            files->data_file("PLT3.COL")};
    const std::vector<std::uint8_t> base_dat = files->data_file("BASE.DAT");
    const unsigned used = sim::city::set_base_inputs(bases, {palettes[0], palettes[1], palettes[2]}, base_dat);
    if (used != palettes.size() || base_dat.size() < 2 * sim::kCompanyCount) {
        OA4_LOG_WARN("app",
                     "stock base prices: {} of 3 palette files and {} bytes of BASE.DAT (72 expected); the rest "
                     "stays 0",
                     used, base_dat.size());
    }
    return bases;
}

void GameApp::close_last_submenu() {
    const std::vector<std::string_view> open = game_windows_.names();
    for (auto it = open.rbegin(); it != open.rend(); ++it) {
        if (it->starts_with("submenu_")) {
            OA4_LOG_DEBUG("app", "right click closes the sub-menu '{}'", *it);
            // Only the sub-menu: a non-modal window opened after it (the Umsatz bar) stays.
            static_cast<void>(game_windows_.close_one(*window_ctx_, *it));
            return;
        }
    }
}

bool GameApp::learning_refuses(std::uint16_t code) {
    if (!session_ || code == 0) {
        return false;
    }
    const int line = sim::learning_refusal(session_->rules().params.currency, session_->scenario(), code);
    if (line == 0) {
        return false;
    }
    OA4_LOG_DEBUG("app", "learning mode: event {:#x} refused with line {:#x}", code, line);
    queue_message(sim::kLearningSpeaker, line);
    return true;
}

void GameApp::tool_chosen(int tool) {
    const sim::city::City* city = session_ ? session_->city() : nullptr;
    if (city != nullptr && sim::city::low_cash_warning_due(*city, session_->state(), tool)) {
        queue_message(sim::kLowCashSpeaker, sim::kLowCashLine);
    }
}

void GameApp::note_left_panel_event(std::uint16_t c) {
    if (!settings_.quick_menu && (c == code::build || c == code::project)) {
        lower_project_ = c == code::project;
    }
}

std::int32_t GameApp::left_menu_right() const {
    std::int32_t right = ui::kLeftPanelWidth;
    if (!desk_ || settings_.quick_menu || desk_->resources().pictures == nullptr) {
        return right;
    }
    const std::array<std::pair<std::string_view, const char*>, 3> menus{
        {{"submenu_trains", "MENUC1B.256"}, {"submenu_build", "MENUC3B.256"}, {"submenu_project", "MENUC4B.256"}}};
    for (const auto& [window, picture] : menus) {
        if (!game_windows_.contains(window)) {
            continue;
        }
        if (const formats::IndexedImage* image = desk_->resources().pictures->picture(picture)) {
            right = std::max(right, static_cast<std::int32_t>(image->width));
        }
    }
    return right;
}

void GameApp::apply_quick_menu() {
    if (!desk_ || screen_ != Screen::map || full_redraw_ || quick_drawn_ == settings_.quick_menu) {
        return;  // the next full redraw draws the panels as the setting says
    }
    if (settings_.quick_menu) {
        // 270c:0000: each open sub-menu gets its own toggle event (0x80..0x83) while DS:0x0EE4 is still 0. They lie
        // left of Optionen and under it in the window stack, so only they close (WindowManager::close_one).
        for (const std::string_view name : {"submenu_trains", "submenu_build", "submenu_project"}) {
            static_cast<void>(game_windows_.close_one(*window_ctx_, name));
        }
    }
    quick_drawn_ = settings_.quick_menu;
    OA4_LOG_INFO("app", "Symbolleiste {}: left panels redrawn", quick_drawn_ ? "on" : "off");
    {
        const ui::CursorPause pause(*desk_);
        desk_->hover().clear(desk_->canvas());
        ui::draw_left_panels(*desk_, layout_, frame_state());  // ui_draw_left_panels(0), 1177:1276
    }
    map_hits_ = map_tables();
}

void GameApp::apply_accessibility() {
    const bool modern = !settings_.extras.classic_canvas;
    const bool safe = modern && settings_.extras.colour_blind;
    if (render::overlay_colour_blind() != safe) {
        OA4_LOG_INFO("app", "overlay colours: {}", safe ? "colour-blind set" : "standard");
        render::set_overlay_colour_blind(safe);
        if (any_overlay_active() && overlay_allowed()) {
            map_dirty_ = true;
            for (int w = 0; w < map_views(); ++w) {
                draw_overlay_button(false, w);
            }
        }
    }
    if (!modern || !settings_.extras.auto_pause_messages) {
        auto_pause_pending_ = false;
    }
    const std::string pack = modern ? settings_.language_pack : std::string{};
    if (pack != applied_pack_) {
        applied_pack_ = pack;
        apply_language_pack(config_.dirs.languages, pack);
    }
}

void GameApp::settings_changed() {
    apply_key_overrides();
    if (session_) {
        session_->set_day_night(settings_.day_night);
    }
    apply_quick_menu();
    apply_scroll_options();
    audio_->set_volumes(settings_.music_volume, settings_.effects_volume);
    apply_accessibility();
    audio_->set_music_source(settings_.music_source, settings_.extras.classic_canvas);
    update_menu_items();
    drawn_hour_ = 0xFFFF;      // clock format may have changed
    draw_picture_label(true);  // the BMP button shows the picture format (#125)
    sync_texts();
    announce_missing_texts();
    if (!config_.persist_settings) {
        return;
    }
    Settings stored = settings_;
    if (display_confirm_) {
        // A graphics change is stored only when the player keeps it (BEHALTEN?): a picture the screen cannot show
        // must not come back at the next start.
        set_display(stored, display_confirm_->previous);
    }
    if (settings_.extras.classic_canvas) {
        // Classic is per launch (--classic, KLASSISCH, Optionen): the file keeps the remake's presets.
        bool found = false;
        keep_stored_classic_choice(stored, load_settings(config_.dirs.config_file(), found));
    }
    std::string error;
    if (!save_settings(config_.dirs.config_file(), stored, &error)) {
        OA4_LOG_WARN("app", "settings not saved: {}", error);
    }
}

// --- graphics (issue #180) ------------------------------------------------------------------------------------------

void GameApp::set_display_info(std::vector<render::Size> fullscreen_modes, render::Size usable) {
    display_modes_ = std::move(fullscreen_modes);
    display_usable_ = usable;
    OA4_LOG_INFO("app", "display: {} fullscreen modes, usable area {}x{}", display_modes_.size(), usable.w, usable.h);
}

std::vector<render::Size> GameApp::resolutions(const DisplaySettings& d) const {
    if (d.fullscreen && !display_modes_.empty()) {
        return resolution_choices(display_modes_, d.format);
    }
    return resolution_choices(window_sizes(display_usable_), d.format);
}

void GameApp::toggle_fullscreen() {
    settings_.fullscreen = !settings_.fullscreen;
    // A display mode is no window size (and the reverse): a resolution the other mode does not offer becomes AUTO.
    settings_.resolution = listed_resolution(settings_.resolution, resolutions(display_of(settings_)));
    if (display_confirm_) {
        display_confirm_->previous.fullscreen = settings_.fullscreen;  // F11 is its own answer for this part
    }
    OA4_LOG_INFO("app", "F11: {}", settings_.fullscreen ? "fullscreen" : "window");
    ++display_generation_;
    settings_changed();
}

void GameApp::apply_display(const DisplaySettings& next) {
    const DisplaySettings now = display_of(settings_);
    if (next == now) {
        return;
    }
    if (!display_confirm_) {
        display_confirm_ = DisplayConfirm{.previous = now, .remaining_us = 0};
    }
    display_confirm_->remaining_us = kDisplayConfirmUs;
    OA4_LOG_INFO("app", "graphics: {} {} {} -> {} {} {}; waiting {} s for BEHALTEN?",
                 now.fullscreen ? "fullscreen" : "window", format_key(now.format), resolution_key(now.resolution),
                 next.fullscreen ? "fullscreen" : "window", format_key(next.format), resolution_key(next.resolution),
                 kDisplayConfirmUs / 1'000'000);
    set_display(settings_, next);
    ++display_generation_;
    settings_changed();
}

std::optional<int> GameApp::display_confirm_seconds() const {
    if (!display_confirm_) {
        return std::nullopt;
    }
    return confirm_seconds(display_confirm_->remaining_us);
}

void GameApp::confirm_display(bool keep) {
    if (!display_confirm_) {
        return;
    }
    const DisplaySettings previous = display_confirm_->previous;
    display_confirm_.reset();
    if (!keep) {
        set_display(settings_, previous);
    }
    OA4_LOG_INFO("app", "graphics: {} ({} {} {})", keep ? "kept" : "undone",
                 settings_.fullscreen ? "fullscreen" : "window", format_key(settings_.display_format),
                 resolution_key(settings_.resolution));
    ++display_generation_;
    settings_changed();
}

void GameApp::tick_display_confirm(std::int64_t elapsed_us) {
    if (!display_confirm_) {
        return;
    }
    const int before = confirm_seconds(display_confirm_->remaining_us);
    display_confirm_->remaining_us -= std::max<std::int64_t>(elapsed_us, 0);
    if (display_confirm_->remaining_us <= 0) {
        OA4_LOG_WARN("app", "graphics: no answer to BEHALTEN? within {} s, the change is undone",
                     kDisplayConfirmUs / 1'000'000);
        confirm_display(false);
    } else if (confirm_seconds(display_confirm_->remaining_us) != before) {
        ++display_generation_;  // the countdown in Optionen
    }
}

}  // namespace oa4::app
