#pragma once
// The game's screens and their flow, without SDL (the executable feeds input and presents the framebuffer):
//
//   title (OVER05, System menu)  --Neues Spiel / Spiel laden-->  map screen  --System menu--> save / load / options ...
//
// Map screen (docs/spec/ui.md 1, 4.3): the frame pictures, the map view (camera, widescreen layout, season/hour
// palette), the clock in the date bar, the bottom-bar and left-panel buttons, Right Shift + arrows scrolling. The
// simulation runs at the pace of the game speed (pacing.hpp) whenever no window, menu or message is open (the
// original runs modal windows inside a tick, so the game stands still: main-loop.md "What a tick is"). Simulation
// events become message boxes (DIAL/PNAME texts and portraits) where the specs name the text.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/accred_form.hpp"
#include "oa4/app/app_window.hpp"
#include "oa4/app/audio/sound_board.hpp"
#include "oa4/app/game_data.hpp"
#include "oa4/app/game_mods.hpp"
#include "oa4/app/hd_layers.hpp"
#include "oa4/app/help_window.hpp"
#include "oa4/app/insight_window.hpp"
#include "oa4/app/keybind_window.hpp"
#include "oa4/app/log_window.hpp"
#include "oa4/app/map_overlay.hpp"
#include "oa4/app/mod_dialog.hpp"
#include "oa4/app/mods_page.hpp"
#include "oa4/app/original_texts.hpp"
#include "oa4/app/pacing.hpp"
#include "oa4/app/picture_job.hpp"
#include "oa4/app/replay.hpp"
#include "oa4/app/rule_page.hpp"
#include "oa4/app/rule_window.hpp"
#include "oa4/app/save_store.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/app/video_player.hpp"
#include "oa4/app/windows/game_window.hpp"
#include "oa4/app/windows/level_peek.hpp"
#include "oa4/app/windows/map_panel.hpp"
#include "oa4/app/windows/registry.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/app/windows/window_manager.hpp"
#include "oa4/render/camera.hpp"
#include "oa4/render/dialog_zoom.hpp"
#include "oa4/render/edge_fill.hpp"
#include "oa4/render/focus_view.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/hd_canvas.hpp"
#include "oa4/render/hd_map.hpp"
#include "oa4/render/magnify.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/ui/clock.hpp"
#include "oa4/ui/cursor.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/layer_plane.hpp"
#include "oa4/ui/map_frame.hpp"
#include "oa4/ui/map_layout.hpp"
#include "oa4/ui/map_scroll.hpp"
#include "oa4/ui/message.hpp"
#include "oa4/ui/picture_show.hpp"
#include "oa4/ui/title_flow.hpp"

namespace oa4::app {

// Draws the map view (the executable's MapRenderer; tests use none).
class MapPainter {
public:
    MapPainter() = default;
    MapPainter(const MapPainter&) = delete;
    MapPainter& operator=(const MapPainter&) = delete;
    MapPainter(MapPainter&&) = delete;
    MapPainter& operator=(MapPainter&&) = delete;
    virtual ~MapPainter() = default;
    virtual void draw(render::Framebuffer8& fb, const world::MapData& map, const render::MapViewport& view) = 0;
    // The same with an own view state (the Spielinfo overview draws without the mesh); default: draw().
    virtual void draw_with(render::Framebuffer8& fb, const world::MapData& map, const render::MapViewport& view,
                           const render::MapViewState& /*state*/) {
        draw(fb, map, view);
    }
    // HD target of the following draw() calls (render::MapRenderer::set_hd; nullptr = off). Default: no HD.
    virtual void set_hd(render::HdCanvas* /*canvas*/, const render::HdSpriteSet* /*sprites*/) {}
    // The renderer behind draw() (null: none). With it the HD map is recorded and only its changed tiles are drawn
    // again (render/hd_map.hpp); without it every HD map picture is drawn in full through set_hd.
    [[nodiscard]] virtual render::MapRenderer* map_renderer() noexcept { return nullptr; }
    // Copies of what the renderer draws with, for a renderer of its own on a worker thread (BESSERE BILDER, #125);
    // null: none (the whole-map picture is not available).
    [[nodiscard]] virtual std::shared_ptr<const MapRenderKit> render_kit() const { return nullptr; }
};

struct AppResources {
    ui::UiResources ui{};
    ui::CursorImage cursor{};
    ui::ClockNames clock_names{};
    VehicleTexts vehicle_texts{};               // right panel vehicle info (windows/vehicle_texts.hpp)
    const world::GameTables* tables = nullptr;  // null: sessions without the transport model
    MapPainter* painter = nullptr;              // null: the map view stays black
    audio::SoundLibrary sounds{};               // clips and CD tracks of the data folder (G12)
    audio::AudioSink* audio_out = nullptr;      // null: no sound (tests); must outlive the GameApp
    // Cosmetic mod art (pictures, sprites, palettes) and HD art (D6 (b)); null: the originals, no HD layers. Must
    // outlive the GameApp; `ui.pictures` and `palettes` should be the same art.
    ArtSource* art = nullptr;
    // Sounds and music of the enabled cosmetic mods (issue #26); null: the originals. Must outlive the GameApp.
    audio::ModSounds* mod_sounds = nullptr;
    // Palette of a .COL file and bank from the data folder (null: unknown); empty in tests.
    std::function<const formats::Palette*(const std::string& file, int bank)> palettes{};
    // A file of the data folder by name (the CD's MUXS*.CFG lists and *.MUX videos); empty: no videos.
    FindMediaFile find_media{};
    // The original texts in the language other than the data's (#169: an imported edition of that language or the
    // own English labels); shown while the menus are in that language outside Classic. Null: none. Must outlive the
    // GameApp.
    const OriginalTexts* other_texts = nullptr;
};

struct AppConfig {
    std::vector<MapEntry> maps;
    UserDirs dirs;
    Language edition_language = Language::de;
    bool persist_settings = true;  // write openA4.json when a setting changes
    // The CD's videos (docs/spec/formats/mux-video.md): `videos` plays the win/lose videos after a game end,
    // `intro_videos` the intro before the first title screen (both off in tests and headless runs).
    bool videos = false;
    bool intro_videos = false;
    // --skip-registration: the launcher's identification form (ACCRED) is left out, in Modern and Classic.
    bool skip_registration = false;
    // Installed mods (M8.10): new games use them, loads compare with them. nullptr = no mods.
    std::shared_ptr<const GameMods> mods{};
    // "Open mods folder" of the mod manager (the executable passes platform::open_folder); empty = not available.
    std::function<bool(const std::filesystem::path&)> open_folder{};
    // false: the news show only the newspaper, like the original started with /NV (--no-news-anims, this run).
    bool news_videos = true;
};

enum class Screen : std::uint8_t { title, map };

// The outer strip of OVER05 that is mirrored into the bars (source pixels): the logo spans x 191..450, y 175..373, so
// min(191, 639 - 450) - 10 = 179 columns and min(175, 479 - 373) - 10 = 96 rows keep 10 pixels away from it (the A2
// mockup, owner decision 2026-12-06).
inline constexpr render::EdgeBand kTitleEdgeBand{179, 96};

// Map-screen event codes (ui.md 1, 4.3).
namespace code {
inline constexpr std::uint16_t trains = 0x80;
inline constexpr std::uint16_t build = 0x82;
inline constexpr std::uint16_t project = 0x83;
inline constexpr std::uint16_t system = 0x88;
inline constexpr std::uint16_t sales = 0x89;
inline constexpr std::uint16_t report = 0x8A;
inline constexpr std::uint16_t subsidiaries = 0x8B;
inline constexpr std::uint16_t growth = 0x8C;
inline constexpr std::uint16_t stocks = 0x8D;
inline constexpr std::uint16_t bank = 0x8E;
inline constexpr std::uint16_t satellite = 0x94;  // Ctrl-S
inline constexpr std::uint16_t map_view = 0xA0;
inline constexpr std::uint16_t tool_first = 0x100;     // + k: tool k of the left sub-menus (ui.md 9, 16)
inline constexpr std::uint16_t tool_last = 0x11B;      // tool 27, the remake's demolish tool (#81, Modern only)
inline constexpr std::uint16_t rule_info = 0x1F2;      // the Patches page with an info box open (--press)
inline constexpr std::uint16_t help = 0x1F3;           // the in-game help (--press, Modern only)
inline constexpr std::uint16_t keybindings = 0x1F4;    // the keybindings window (--press, Modern only)
inline constexpr std::uint16_t message_log = 0x1F5;    // the message log window (--press, Modern only)
inline constexpr std::uint16_t overlay = 0x1F6;        // the right panel's overlay button (#261, --press, Modern only)
inline constexpr std::uint16_t vehicle_list = 0x1F7;   // the vehicle list (--press, Modern only)
inline constexpr std::uint16_t station_list = 0x1F8;   // the station list (--press, Modern only)
inline constexpr std::uint16_t history_graph = 0x1F9;  // the history graphs (--press, Modern only)
inline constexpr std::uint16_t replay_list = 0x1FA;    // the list of recorded games (--press, Modern only, #266)
}  // namespace code

class AppWindowContext;
class AppSystemServices;

class GameApp {
public:
    GameApp(AppResources resources, AppConfig config, Settings settings);
    GameApp(const GameApp&) = delete;
    GameApp& operator=(const GameApp&) = delete;
    GameApp(GameApp&&) = delete;
    GameApp& operator=(GameApp&&) = delete;
    ~GameApp();

    // The title screen is always the Classic 640x480 canvas; the map screen too with the Classic extra.
    [[nodiscard]] bool wants_classic_canvas() const noexcept;
    // The picture whose edges fill the bars around the canvas (Modern only, no option since #102; render/edge_fill.hpp,
    // band kTitleEdgeBand, converted through palette_layers().window, else .screen): OVER05 while the title screen
    // shows it, the System menu, its windows and messages included, and while the first game's intro shows it alone
    // on the map screen (focus_view()). Null (black bars) in Classic, on the map screen otherwise, while a
    // video plays, during a picture show or a window with its own palette on the title, and when the picture is not
    // 640x480.
    [[nodiscard]] const formats::IndexedImage* edge_fill_picture();
    [[nodiscard]] bool on_title_screen() const noexcept { return screen_ == Screen::title; }
    // Modern only (#150): the title's game pointer may leave the 4:3 canvas and move over the whole window (the window
    // draws it there, render/pointer_overlay.hpp); the input router keeps its clamped position, hit areas stay. The
    // Classic extra keeps the pointer in the 640x480 picture, and no pointer is drawn while a video plays.
    [[nodiscard]] bool free_title_pointer() const noexcept {
        return screen_ == Screen::title && !settings_.extras.classic_canvas && video_ == nullptr;
    }
    [[nodiscard]] const ui::CursorImage& cursor_image() const noexcept { return res_.cursor; }
    // Sets the canvas size (at least 640x480). The first call shows the title screen; a change rebuilds the screen
    // (open menus and windows are closed).
    void set_canvas(render::Size size);
    // Larger text (#286): the modal dialog on the screen and where its enlarged picture goes (render/dialog_zoom.hpp);
    // nullopt when the option is off, in Classic, or the dialog would not fit enlarged. The presentation applies it and
    // the pointer mapping undoes it. Valid after frame().
    static constexpr std::int32_t kLargerTextScale = 2;
    [[nodiscard]] std::optional<render::DialogZoom> dialog_zoom() const;
    [[nodiscard]] render::Framebuffer8& framebuffer() noexcept { return canvas_; }
    // The window system (tests hide the pointer with it to get a reference picture); null before the first set_canvas.
    [[nodiscard]] ui::Desktop* desktop() noexcept { return desk_.get(); }
    // Input of the current screen (keys, mouse position and buttons in canvas pixels).
    [[nodiscard]] ui::InputRouter& input();

    // A key of the executable (after its own keys F11 and Ctrl+F1): Modern opens the help on F1, or on H when no name
    // is being typed (keymap.hpp, issue #211); everything else goes to input(). Classic passes every key on.
    void key(const ui::KeyInput& key);
    // Opens the in-game help over whatever is on the screen (F1 / H, --press help). False in Classic, while a video,
    // the identification form or a picture show is up, or when it could not open.
    bool open_help();
    [[nodiscard]] const HelpWindow& help() const noexcept { return help_; }
    // The map overlay state (#261; tests).
    // Each map view has its own overlay (#354); `window` 0 is the main view.
    // The overlay legend: the view that shows it (-1 none) and its rectangle (#355; tests).
    [[nodiscard]] int overlay_legend_view() const noexcept { return legend_view_; }
    [[nodiscard]] render::Rect overlay_legend_rect() const noexcept {
        return legend_view_ < 0 ? render::Rect{} : legend_rect_;
    }
    // The rectangles of the open game windows (tests).
    [[nodiscard]] std::vector<render::Rect> open_window_rects() const { return game_windows_.rects(); }
    [[nodiscard]] const MapOverlay& map_overlay(int window = 0) const noexcept { return overlays_[view_slot(window)]; }
    // The overlay button of window 0's panel (Modern, where the BMP button's neighbour space is free).
    [[nodiscard]] render::Rect overlay_button_rect(int window = 0) const noexcept;
    // Optionen > TASTENBELEGUNG (#212, Modern only): the window to give the rebindable actions another key. False in
    // Classic, while a video, the form or a picture show is up, or when it could not open.
    bool open_keybindings();
    // The vehicle list, the station list or the history graphs (#264; System menu rows or the keys V / T / G, --press
    // vehicles / stations / history). Modern only, map screen with a running game. False when it could not open.
    bool open_insight(InsightKind kind);
    [[nodiscard]] const InsightWindow& insight() const noexcept { return insight_; }
    [[nodiscard]] const KeybindWindow& keybindings() const noexcept { return keybind_; }
    // The message log window (#262, Modern only; L, Optionen > NACHRICHTEN-LOG, --press): the messages and news items
    // of the running game. False in Classic, without a game, while a video, the form or a picture show is up, or when
    // it could not open.
    bool open_message_log();
    // The INFORMATION menu (#315; the key I, Modern only, a running game): GESAMTPLAN, LINIEN, FAHRPLAENE and the log
    // and the lists (#314). False in Classic, without a game or while something modal is open.
    bool open_info_menu();
    void open_info_tool(int tool);  // log 0, vehicles 1, stations 2, history 3 (#314)
    [[nodiscard]] const LogWindow& message_log_window() const noexcept { return log_window_; }
    // The keybindings window waits for a key: the executable's own keys (F11, Ctrl+F1) must reach it, not act.
    [[nodiscard]] bool key_capture_active() const noexcept { return keybind_.capturing(); }

    // Remake scroll extras (all off by default): forwarded to the map scroller.
    void scroll_key_held(render::ScrollDir dir, bool held);
    // --bench-scenario scroll (#468): held keys only scroll in smooth mode, so the bench turns it on for the run
    // without touching the saved setting.
    void force_smooth_scrolling();
    // True when the plain arrow keys scroll the map (#256): Modern, the map screen, nothing modal open.
    [[nodiscard]] bool map_arrows_ready() const;
    // An arrow key of the table's map_arrow_* rows went down / up (`repeat`: auto-repeat). Smooth scrolling holds the
    // direction, otherwise every press (and repeat) steps by the movement index like Right Shift + arrow. Returns true
    // when the key was used (the caller must not move the pointer with it).
    bool arrow_scroll(render::ScrollDir dir, bool down, bool repeat);
    void release_scroll_keys();
    // The mouse wheel at canvas pixel `at`: scrolls the list of an open window, else zooms the map or scrolls it
    // (Optionen: MAUSRAD; zoom is off in the Classic canvas).
    void wheel(float dx, float dy, bool shift, render::Point at = {});
    // A Shift key is held (the building tools' build-over extra reads it at the click and the price preview).
    void set_shift_held(bool held) noexcept { shift_held_ = held; }
    // A Ctrl key is held (Modern: the build tools work in remove mode while it is, #120).
    void set_ctrl_held(bool held) noexcept { ctrl_held_ = held; }
    // An Alt key is held (Modern: the wheel over the map steps the view level instead of zooming, #210; the
    // building tools' reserve extra reads it at the click and the ghost, #230).
    // Releasing Alt closes the EBENE window that Alt + wheel showed (#326).
    void set_alt_held(bool held);
    void drag_begin(render::Point canvas);
    void drag_move(render::Point canvas);
    void drag_end();

    // Whole-number factor the canvas is shown at (render::Presentation::scale; 0 = not a whole number). HD art
    // (D6 (b)) is shown only at 2 and more, never with the Classic canvas extra. Call before set_canvas each frame.
    void set_presentation_scale(std::int32_t scale);
    // The HD layers of the current picture (app/hd_layers.hpp); plane null without HD art.
    [[nodiscard]] HdFrame hd_frame();

    // Graphics rows of Optionen (issue #180). What the platform offers: the fullscreen display modes of the window's
    // display and its usable area, in pixels (main.cpp at start; without them, e.g. in tests, AUFLÖSUNG lists the usual
    // window sizes in both modes).
    void set_display_info(std::vector<render::Size> fullscreen_modes, render::Size usable);
    // F11: fullscreen on / off, stored at once (no confirmation: F11 again undoes it).
    void toggle_fullscreen();
    // A graphics change waits for BEHALTEN? (Optionen): the seconds left before it is undone; nullopt when none waits.
    [[nodiscard]] std::optional<int> display_confirm_seconds() const;

    // One frame: UI, simulation ticks for `elapsed_us` of real time, redraw. `mouse_inside`: the pointer is over the
    // canvas (edge scrolling).
    void frame(std::int64_t elapsed_us, bool mouse_inside = true);

    // The palette of the whole screen: a window's own palette while one is set (Börse), else the screen's.
    [[nodiscard]] PaletteChoice palette() const;
    // How the presentation converts the canvas: `screen` everywhere, `window` (a window's own palette) inside
    // `window_areas` only. Outside them the screen is shown at `outside_percent` brightness so the modal screen
    // stands out (widescreen Börse), or at 0 % (true black) around a full-screen picture on a wider canvas; in Classic
    // the area is the whole canvas.
    struct PaletteLayers {
        PaletteChoice screen;
        std::optional<PaletteChoice> window;
        // A palette that changes while it is up (the news animation): replaces `window`'s palette inside the areas.
        std::optional<formats::Palette> window_palette;
        std::vector<render::Rect> window_areas;
        int outside_percent = 100;
        int fade_percent = 100;  // the exit fade (#407): every palette is shown at this brightness
    };
    [[nodiscard]] PaletteLayers palette_layers() const;
    [[nodiscard]] PaletteLayers unfaded_palette_layers() const;
    // Modern: the part of the canvas shown alone, scaled to the window height, while one of the original's
    // full-screen screens is up (render/focus_view.hpp): on a canvas wider than 640x480 the Börse (#131) and the
    // intro and news pictures and clips (#110); on any canvas a MUX video, in the 4:3 of mode 13h for 320x200 ones
    // (#95). Nothing in Classic or on the map screen itself.
    [[nodiscard]] std::optional<render::FocusView> focus_view() const;
    [[nodiscard]] bool quit_requested() const noexcept { return quit_; }
    // A MUX video plays, or the launcher's identification form is up (title screen): the canvas shows it with
    // video_palette().
    [[nodiscard]] bool video_playing() const noexcept { return video_ != nullptr || form_ != nullptr; }
    // The palette of the playing video, null when none plays.
    [[nodiscard]] const formats::Palette* video_palette() const noexcept;
    // Plays the videos of `event` over the title screen (no-op without videos in the data); the title returns after.
    void play_videos(VideoEvent event);
    // The title screen's System menu asked for the map editor (quit_requested() is set too; the executable starts
    // the editor in the same window).
    [[nodiscard]] bool editor_requested() const noexcept { return editor_requested_; }
    // The title screen's KLASSISCH (remake mode only): the executable starts again with --classic
    // (classic_restart.hpp); quit_requested() is set too.
    [[nodiscard]] bool classic_restart_requested() const noexcept { return classic_restart_requested_; }
    [[nodiscard]] Screen screen() const noexcept { return screen_; }
    [[nodiscard]] GameSession* session() noexcept { return session_.get(); }
    [[nodiscard]] const Settings& settings() const noexcept { return settings_; }
    // The installed mods new games and loads use; replaced when the mod manager closes with a changed selection.
    [[nodiscard]] const std::shared_ptr<const GameMods>& mods() const noexcept { return config_.mods; }
    [[nodiscard]] audio::SoundBoard& audio() noexcept { return *audio_; }
    [[nodiscard]] Language language() const noexcept;
    // The language A4.FMT window `fmt_id` is shown in (WindowContext::window_language, #169).
    [[nodiscard]] Language window_language(std::int64_t fmt_id) const noexcept;
    [[nodiscard]] const render::Camera& camera() const noexcept { return camera_; }
    // The map windows of the right panel (ui.md 4.4): window 0 is the main view (its camera is camera()), window 1
    // exists in dual mode only, window 2 only with three views (Modern, #187).
    [[nodiscard]] const MapWindowView& map_window(int window) const noexcept { return views_[view_slot(window)]; }
    [[nodiscard]] bool dual_view() const noexcept { return dual_; }
    // Map views on the screen: 1, 2 (dual view) or 3 (Modern, #187).
    [[nodiscard]] int map_views() const noexcept { return dual_ ? (triple_ ? 3 : 2) : 1; }
    // The view map clicks and tools pick in (tests): 0 alone, window 1 in Classic's dual view, the hovered one in
    // Modern (#187).
    [[nodiscard]] int picked_view() const noexcept { return pick_window(); }
    // The x where window 0 starts in the dual view (DS:0x0EA6 in Classic; Modern: from the panel position, #126).
    [[nodiscard]] std::int32_t dual_split() const noexcept { return split(); }
    // Window 1's panel column in the dual view (tests).
    [[nodiscard]] render::Rect dual_column() const noexcept { return window_column(1); }
    // Window w's panel column (1 or 2) and view rectangle (tests).
    [[nodiscard]] render::Rect split_column(int window) const noexcept { return window_column(window); }
    [[nodiscard]] render::Rect map_window_rect(int window) const noexcept { return window_rect(window); }
    // The exact rectangles of the UI over the map views (Modern map screen; empty in Classic and on other screens):
    // the frame pieces plus every open window's drawn rectangles. Map-layer decorations (ghosts, outlines) are painted
    // only outside them (WindowContext::ui_overlay_rects, render/paint_region.hpp, #375, #393, #396).
    [[nodiscard]] std::vector<render::Rect> map_ui_overlay_rects() const;
    [[nodiscard]] render::MapViewport map_window_viewport(int window) const noexcept { return window_viewport(window); }
    // SCHNELLGANG (event 0x9C, window 27) is running: only Esc / a right click ends it.
    [[nodiscard]] bool fast_forward() const noexcept { return fast_forward_; }
    // Modern turbo (#204): the hourglass step while fast-forward runs (0 = x1 .. kTurboMaxStep = x5); always 0 in
    // Classic.
    [[nodiscard]] int turbo_step() const noexcept { return turbo_step_; }
    // Modern: the real time the ticks of one frame may take before the rest is dropped (#204). Tests lower or raise it.
    void set_tick_time_budget(std::chrono::nanoseconds budget) noexcept { tick_time_budget_ = budget; }
    // The satellite part of panel w as drawn (marker and hover rectangle; tests).
    [[nodiscard]] const SatelliteView& satellite_view(int window) const noexcept { return sats_[view_slot(window)]; }
    // Zoom of the map view: ui::kMapZoomFull (1) or ui::kMapZoomHalf (2, the original's half size).
    [[nodiscard]] std::int32_t map_zoom() const noexcept { return zoom_level_.zoom; }
    // Magnification of the map view beyond full size (1 = none, 2, 3; remake extra, never in the Classic canvas).
    [[nodiscard]] std::int32_t map_magnify() const noexcept { return zoom_level_.magnify; }
    // The map view rectangle on the canvas with the magnification: picking and tool cursors convert canvas points with
    // magnifier().to_source() and use map_viewport(), the viewport the map is drawn with (render/magnify.hpp).
    [[nodiscard]] render::Magnifier magnifier() const noexcept { return {layout_.map_view, zoom_level_.magnify}; }
    [[nodiscard]] render::MapViewport map_viewport() const noexcept;
    // Time spent in the last frame() (--bench-frames): simulation ticks and map drawing, the rest is UI.
    struct FrameTimes {
        std::int64_t sim_ns = 0;
        std::int64_t map_ns = 0;
        std::int64_t total_ns = 0;
    };
    [[nodiscard]] const FrameTimes& frame_times() const noexcept { return times_; }
    // A menu, list window, message or window is open (the simulation stands still).
    [[nodiscard]] bool modal_open() const noexcept;
    [[nodiscard]] bool window_open() const noexcept { return windows_.is_open() || game_windows_.modal_open(); }
    [[nodiscard]] std::string_view window_name() const noexcept;
    // Canvas rectangle of the open remake window (bank, rules, Mods, a mod's dialog, ...); empty when none is open.
    [[nodiscard]] render::Rect window_rect() const noexcept {
        return windows_.window() != nullptr ? windows_.window()->rect : render::Rect{};
    }
    [[nodiscard]] bool menu_open() const noexcept { return flow_.menu_open(); }
    [[nodiscard]] bool list_open() const noexcept { return flow_.list_window_open(); }
    [[nodiscard]] std::int32_t list_extra_width() const noexcept { return flow_.list_extra_width(); }
    // Menu item of the open list window (0xA0..0xA2), 0 when none is open.
    [[nodiscard]] std::uint16_t list_item() const noexcept { return flow_.list_item(); }
    [[nodiscard]] bool message_open() const noexcept { return flow_.message_open(); }
    // A full-screen picture show (news picture, the first game's intro) is on screen.
    [[nodiscard]] bool picture_open() const noexcept { return picture_show_.is_open(); }
    // What waits to be shown, in order (the game stands still meanwhile): a picture show, a message box or both.
    struct Notice {
        std::string picture{};    // full-screen picture first (news: NEWS<n>.256); empty = none
        PaletteChoice palette{};  // the picture's palette, inside its 640x480 area
        std::string clip{};       // played to the end before the wait (NEWS.VOC)
        std::string animation{};  // RE_<n>.FLC played inside the picture (ui.md 3.2); empty = a still picture
        bool wait = true;         // false: the picture stays under the message and goes with it (first-game intro)
        unsigned news = 0;        // news id (logging, tests)
        std::optional<ui::ResolvedMessage> message{};
    };
    [[nodiscard]] std::size_t pending_messages() const noexcept;
    [[nodiscard]] std::vector<ui::ResolvedMessage> queued_messages() const;
    [[nodiscard]] const std::deque<Notice>& queued_notices() const noexcept { return notices_; }
    // Dialogs of the mods' ui scripts waiting to be shown (the one on the screen is not counted).
    [[nodiscard]] std::size_t pending_mod_dialogs() const noexcept { return mod_dialogs_.size(); }
    // Turns simulation events into message boxes (called per tick; public for tests).
    void handle_events(const sim::Events& events);

    // Direct commands (headless mode and tests); the same paths the menus use. Return false (logged, message box)
    // on failure.
    bool new_game(std::size_t map_index);
    bool load_slot(unsigned slot);
    // Saves into player slot `slot` (1..10, Modern up to kModernSaveSlots). Modern writes the folder atomically and
    // adds the slot's metadata (`label` = the player's name for it) and thumbnail (#263); Classic writes in place.
    bool save_slot(unsigned slot, std::string_view label = {});
    // Modern (#260): the autosave into the next of the rotating AUTO01..03 slots, F5 and F9. quick_load asks first
    // when the running game is unsaved (the answer loads at the start of the next frame). False when nothing was
    // written / loaded (Classic, no game, no quick save yet).
    bool autosave();
    bool quick_save();
    bool quick_load();
    void set_speed(int speed);
    // Replay viewer (#266, Modern only; docs/spec/ui.md 21): plays the recorded game in folder `folder` on the map
    // screen with the player's input locked. False (logged, a note shown) in Classic or when the replay cannot be read
    // or started. `replay_seek_date` jumps to a game date (`--replay-at`); `replay_speed` / `replay_pause` set the
    // pace.
    bool open_replay(const std::filesystem::path& folder);
    bool replay_seek_date(std::uint16_t year, std::uint16_t month, std::uint16_t day);
    void replay_pause(bool paused) noexcept { replay_paused_ = paused; }
    [[nodiscard]] bool replaying() const noexcept { return replay_ != nullptr; }
    [[nodiscard]] const ReplayPlayer* replay() const noexcept { return replay_.get(); }
    [[nodiscard]] bool replay_paused() const noexcept { return replay_paused_; }
    // The viewer's speed step (0 = x1/2 .. kReplayLevels - 1 = the fastest) and the keys of the viewer (space, +, -, .,
    // [,
    // ], page up / down, home, end, Esc); true when the key was used.
    [[nodiscard]] int replay_level() const noexcept { return replay_level_; }
    // Writes the running game as a replay (the Modern run records every game; called after a save, at the game end and
    // when the player leaves). False when nothing was written (Classic, Optionen record replays off (#288), no game,
    // nothing played, a replay is shown).
    bool record_replay();
    // Screenshots (--view): "x,y[,zoom[,level[,dual]]]" puts the camera, zoom (half, full, 2x, 3x), deepest level
    // of window 0 and the dual view (the word dual); a bad text is logged and ignored.
    void shot_view(std::string_view text);
    // Rule options (System menu > Patches / Gameplay tweaks) for the next new game; all off after a fresh install.
    // Not saved with the settings: a running game keeps the options it started with (sidecar), a loaded game uses its
    // own.
    [[nodiscard]] const sim::RuleOptions& new_game_rules() const noexcept { return new_rules_; }
    void set_new_game_rules(const sim::RuleOptions& rules) { new_rules_ = rules; }
    // As if the button/item with this event code was clicked: map-screen codes (code::*) and the System menu items
    // with a window or action of their own (options, bug fixes, gameplay tweaks, mods, info, speed, pause, map
    // editor), and NEUES SPIEL / SPIEL LADEN / SPIEL SICHERN, which open their list window (in a game the System menu
    // opens first). For screenshots and tests.
    void press(std::uint16_t event_code);
    [[nodiscard]] std::vector<std::string> list_rows(std::uint16_t item) const;
    // Game windows of the registry (windows/registry.hpp): open by name (tests, screenshots) and the open ones.
    bool open_game_window(std::string_view name);
    [[nodiscard]] std::vector<std::string_view> game_windows() const { return game_windows_.names(); }
    // The EBENE window shown by Alt + wheel is up (#210).
    [[nodiscard]] bool level_peek_shown() const noexcept { return level_peek_ != nullptr; }
    [[nodiscard]] render::Point level_peek_at() const noexcept;
    // #331: the grey note under the System menu after F5 / F9 (empty when none shows) and where it is drawn.
    [[nodiscard]] const std::string& quick_note() const noexcept { return quick_note_; }
    [[nodiscard]] render::Rect quick_note_rect() const noexcept { return quick_note_rect_; }
    // The programmed pause and the options of the System-menu windows without a remake feature yet.
    [[nodiscard]] const SystemUiState& system_state() const noexcept { return system_state_; }
    // The open rule page's window (tests: its layout and legend); null when none was opened.
    [[nodiscard]] const RuleWindow* rule_window() const noexcept { return rules_window_.get(); }

private:
    friend class AppWindowContext;
    friend class AppSystemServices;
    // Map screen.
    void enter_map_screen();
    void enter_title_screen();
    // A new Desktop on canvas_ (menus and windows dropped); the title screen or the map screen is drawn again. A
    // settings page open on the map screen (Optionen, Patches, Spielregeln) opens again after the redraw (#158).
    void rebuild_desktop();
    // The settings page that was open when the canvas changed, laid out for the new canvas (Optionen over the System
    // menu when the menu was under it); nothing when something else took the screen meanwhile.
    void reopen_settings_page();
    // HD art (D6 (b)): whether layers are on, the map's art scale, the HD map drawn with the next map picture.
    void update_hd_mode();
    [[nodiscard]] std::int32_t map_art_scale() const noexcept;
    enum class HdDraw : std::uint8_t { none, recorded, direct };
    HdDraw begin_hd_map(render::Rect area);
    // Draws the map view into `fb` (`area` = the part the HD map covers) with the HD map when `hd_allowed`.
    void draw_map_with_hd(render::Framebuffer8& fb, render::Rect area, bool hd_allowed);
    void end_hd_map(const render::Framebuffer8& source, render::Rect area);
    // Redraws `part` of the map view on the canvas (a window closed over it).
    void paint_map_part(render::Rect part);
    // The cosmetic mods changed (mod manager): art replaced, screen drawn again.
    void art_changed();
    void draw_full_map_screen();
    void redraw_map_view();
    // Clears the map view of `fb` and draws the map into it (magnified through magnified_ when zoomed in).
    void paint_map_view(render::Framebuffer8& fb);
    // A new zoom level keeping the map point under `anchor` (view relative) in place.
    void set_zoom_level(ui::MapZoom level, render::Point anchor);
    void update_map_screen(std::int64_t elapsed_us, bool mouse_inside);
    void dispatch(std::uint16_t code);
    // The poll's event with the tool cells acting on the release (armed_tool_); 0 while a cell is held.
    [[nodiscard]] std::uint16_t release_tool_click(const ui::PollResult& r);
    void run_ticks(std::int64_t elapsed_us);
    // Runs up to `due` ticks; stops at a message, a pause or the game end, and once steady_clock passes `deadline`.
    // Returns the ticks run.
    std::uint32_t run_due_ticks(std::uint32_t due, std::chrono::steady_clock::time_point deadline =
                                                       std::chrono::steady_clock::time_point::max());
    // One tick with its window refreshes and events; false when the frame's ticks must stop after it.
    bool run_one_tick();
    void frame_inner(std::int64_t elapsed_us, bool mouse_inside);
    void show_next_message();
    // The open picture show: true while it keeps the screen (the caller returns).
    bool update_picture_show(std::int64_t elapsed_us);
    // RE_<n>.FLC read from the data folder and the PLTJ.COL bank it starts from; a missing or broken file gives an
    // animation without frames (logged).
    ui::PictureShow::Animation news_animation_options(const std::string& file);
    void close_picture_show();
    // The desktop's screen area (message boxes) follows focus_view(): inside a full-screen screen shown alone.
    void update_screen_area();
    // Puts the canvas outside the picture's area back as cover_outside found it; false when the canvas changed size
    // meanwhile (then the map screen is drawn anew).
    bool restore_outside();
    // After a picture show closed on the map screen: a full redraw it asked for, at once (#121).
    void redraw_after_picture();
    // Widescreen: a full-screen picture (intro: title edge rules; news: black) outside its area (see intro_outside_).
    void cover_outside(const formats::IndexedImage& image, const PaletteChoice& palette, bool intro);
    // News event n: its picture show and the secretary's message (city-and-market.md 6.8). `remap` = the portrait
    // flags DS:0x2556..0x2559 when the event fired.
    void queue_news(unsigned n, ui::PortraitRemap remap);
    // The first new game after the program start: the plain title picture with the secretary's greeting.
    void queue_intro();
    // Events of commands a window ran at once (execute_now): shown over the window, like the original.
    void drain_events();
    [[nodiscard]] ui::PortraitRemap portrait_remap() const;
    // An own text of the EXE (world::dgroup_text), empty (logged) when the tables do not hold it.
    [[nodiscard]] std::string exe_text(std::uint32_t ds) const;
    // reason: Event::b of the game_lost event (0 cash, 1 year 999, 2 takeover, other: a mod), -1 when there was none.
    void end_game(bool won, std::int32_t reason = -1);
    // One frame of video playback: skip keys, time, picture; the title screen returns when the videos are done.
    void update_video(std::int64_t elapsed_us);
    // The next launcher step (a video list or the form); false when none is left.
    bool advance_stage();
    void update_form(std::int64_t elapsed_us);
    // The videos and the form are over: music back, title screen.
    void finish_videos();
    // Beenden > HAUPTMENUE (remake extra): ends the running game and returns to the title screen.
    void end_to_main_menu();
    // The game ran or was changed since it was started, loaded or saved.
    [[nodiscard]] bool game_unsaved() const noexcept;
    [[nodiscard]] render::CameraBounds bounds() const noexcept;
    // Right panel (map_panel.hpp): window w's view rectangle (the clip; both windows draw from the origin (32, 16)),
    // its camera limits, the panel positions and the viewport it is drawn with (180-degree camera included).
    [[nodiscard]] render::Rect window_rect(int window) const noexcept;
    [[nodiscard]] render::CameraBounds window_bounds(int window) const noexcept;
    // Pixels window w's picture is shifted against its view (it draws from x 32 but shows from its left edge): the
    // original's DS:0x9B72 for window 0 in the dual view, window 1's left edge with three views (#187); else nullopt.
    [[nodiscard]] std::optional<std::int32_t> column_shift(int window) const noexcept;
    // The view rectangle the camera limits use: `view` ending at the bottom bar (widescreen, #132).
    [[nodiscard]] render::Rect limit_rect(render::Rect view) const noexcept;
    [[nodiscard]] PanelGeometry panel_geometry(int window) const noexcept;
    [[nodiscard]] std::int32_t window_right_edge(int window) const noexcept;  // DS:0x0EA4 + 2w
    [[nodiscard]] render::MapViewport window_viewport(int window) const noexcept;
    [[nodiscard]] render::Camera& window_camera(int window) noexcept {
        return window == 0 ? camera_ : views_[view_slot(window)].camera;
    }
    [[nodiscard]] const render::Camera& window_camera(int window) const noexcept {
        return window == 0 ? camera_ : views_[view_slot(window)].camera;
    }
    // Index into views_ / sats_ of window w (0..2).
    [[nodiscard]] static std::size_t view_slot(int window) noexcept {
        return static_cast<std::size_t>(std::clamp(window, 0, kMaxMapViews - 1));
    }
    // Panel events 0x93..0x9E, the pad, the movement index (3df6:13c4, 1177:0844); false for other codes.
    bool panel_event(std::uint16_t code);
    // #245: the right-panel events a map tool lets through (ui.md 16.1 step 5): the pad, the movement index, the
    // satellite map and bar and a vehicle number. The other panel buttons and the stage / split arrows do not run.
    [[nodiscard]] bool tool_panel_accepts(std::uint16_t code) const;
    void tool_panel_event(std::uint16_t code);
    // The right panel's BMP button (event 0x42, 4ccc:0324): window 29 asks for the name, the whole screen is written.
    void export_screen_bmp(int window = 0);  // window: the panel whose BMP button was pressed (#336)
    [[nodiscard]] int bmp_window() const;    // the panel column under the pointer (Modern split views), else 0
    // BESSERE BILDER (#125): the BMP button writes the whole map in the chosen format on a worker thread; the label of
    // the button shows the progress, a message the file when it is done.
    void start_map_picture();
    void poll_map_picture();
    // The label of the BMP button in the chosen format (Modern): "BMP" / "PNG" / "JPG", or the percent while a picture
    // is written. Drawn over the panel picture's own "BMP".
    void draw_picture_label(bool force = false, int only = -1);
    // #364 (Modern): a right click on a panel's BMP box steps the picture mode; consumes the click when it is one.
    [[nodiscard]] bool right_click_on_picture_button();
    void cycle_picture_mode();
    // Map overlays (#261, Modern only; game_app_overlay.cpp): O or the panel's button steps to the next overlay, the
    // levels are recomputed at most once per game hour (and when the catchment's station changes), the tint is drawn
    // over every map view after the map picture, the legend over the map's bottom left corner.
    void cycle_overlay(int window);
    // The view the O key acts on: the one under the pointer, else view 1 (window 0).
    [[nodiscard]] int overlay_view() const noexcept;
    [[nodiscard]] bool overlay_allowed() const noexcept;
    // True when the levels changed and the map must be drawn again (frame()).
    bool refresh_overlay(int window);
    bool refresh_overlays();  // every shown view
    [[nodiscard]] bool any_overlay_active() const noexcept;
    void tint_overlay(render::Framebuffer8& fb, const render::MapViewport& view, int window);
    // #355: the legend shows only while the pointer is on the button of a view whose overlay is on (per view). It is
    // placed clear of open windows, the panels and the bottom bar; hiding redraws the map.
    void draw_overlay_legend(render::Rect clip);
    void update_overlay_legend();
    [[nodiscard]] render::Rect place_overlay_legend(int window, render::Size size) const;
    // The square panel button (window 0's panel): the original's picture, with the overlay's icon over it (#320).
    // `window`: whose panel (0, or 1 / 2 in split views, #327); `fresh` false with window 0 draws every shown panel.
    void draw_overlay_button(bool fresh, int window = 0);
    // The overlay menu beside the panel button of map window `window` (#320); choosing sets the overlay.
    void open_overlay_menu(int window);
    void set_overlay_kind(render::OverlayKind kind, int window);
    std::array<std::vector<std::uint8_t>, 3>
        overlay_base_;  // per window;  // the square button's original pixels (icon off / panel redraw)
    // One overlay per map view (#354; session only, not in AV.DAT), with the catchment overlay's station (the last one
    // under the mouse in that view) and where the mouse was when it was looked up.
    std::array<MapOverlay, 3> overlays_;
    int legend_view_ = -1;        // the view whose legend is shown (#355), -1 none
    render::Rect legend_rect_{};  // where it is drawn
    render::OverlayKind legend_kind_ = render::OverlayKind::none;
    bool legend_picked_ = false;
    std::array<std::optional<StationRef>, 3> overlay_station_{};
    std::array<render::Point, 3> overlay_mouse_{render::Point{-1, -1}, render::Point{-1, -1}, render::Point{-1, -1}};
    std::unique_ptr<PictureJob> picture_job_;
    int picture_percent_ = -1;  // what the label shows now (-1 = the format)
    // Draws panel w's satellite part (unless `satellite` is false: 3df6:034e alone leaves the box empty), its
    // movement index, its vehicle grid and, with `pictures`, the MENUSAT pictures.
    void draw_panel(int window, bool pictures, bool satellite = true);
    void draw_satellite_credit(const PanelGeometry& g);  // Modern (#359)
    // XORs the marker of window w to its camera (pad, satellite click, vehicle follow, zoom).
    void move_marker(int window);
    // The hover rectangle follows the cursor over a satellite map box.
    void update_satellite_hover();
    void clear_satellite_hover();
    // Scroll bar under a satellite: sets window w's pan from the cursor column; the drag (Modern only) keeps doing it
    // while the button is held (#129).
    // True when the wheel at `at` belongs to the map view: inside it and no element on top.
    [[nodiscard]] bool wheel_over_map(render::Point at) const;
    // #210: Alt + wheel over the map. True when it was used (also at a limit); false hands the wheel on.
    bool wheel_level(float dy, render::Point at);
    // Shift + wheel with a map tool open (#400, Modern): the tool's build height; false when the tool has none.
    bool wheel_build_height(float dy);
    void show_level_peek(int window, int level);
    void hide_level_peek();
    // #331 (Modern only): a short grey note just below the System menu bar for about 1.5 s of wall-clock time. It is
    // drawn with every map picture (like the overlay legend), so a redraw never leaves it half; hiding asks for a
    // map redraw, so the pixels under it always come from the map, never from a stale copy.
    void show_quick_note(Text id);
    void hide_quick_note();
    void draw_quick_note(render::Rect clip);
    void set_sat_scroll(int window, std::int32_t x);
    void update_bar_drag();
    // A camera change of window w: clamp, redraw that window's map (1e19:0104) and, with `marker`, move the marker.
    void camera_changed(int window, bool marker);
    void set_view_settings(int window, const WindowContext::MapViewSettings& s);
    void set_dual(bool on);
    // Modern (#187): the third view. On: window 2 starts with window 1's camera, zoom and level. Off: `window` (1 or 2)
    // closes; when window 1 closes, window 2 takes its place (view and panel).
    void open_third_view();
    void close_view(int window);
    // The three views at the current layout, nullopt when one would be narrower than kTripleMinView (#187).
    [[nodiscard]] std::optional<TripleSplit> triple_layout() const noexcept;
    // Three views that no longer fit (canvas or panel stage changed) become two; the leftmost views are kept, so
    // window 1's view moves into window 0 and window 2's into window 1. True when that happened.
    bool fit_third_view();
    // DS:0x0EA6, or in Modern the split from wide_split_ (window 1's panel centred by default, #126); with three views
    // window 1's panel's right edge.
    [[nodiscard]] std::int32_t split() const noexcept;
    // Modern: moves window 1's panel so that its left edge is near `panel_left` (clamped; remembered for the
    // session) and redraws the dual view when the split changed.
    void set_wide_split(std::int32_t panel_left);
    // Modern (#127): a left press on an empty part of window 1's panel column starts dragging it, the held button
    // moves it, the release ends it. True while the drag has the mouse.
    bool split_drag(std::span<const ui::HitTable* const> tables);
    // Layout, view rectangles, camera clamps and hit tables after a panel or dual-view change.
    void relayout_map_windows();
    // The map screen layout with the view ending above an open Umsatz bar (view_cut_; Classic and narrow canvases,
    // where the view ends at the bottom bar; a widescreen view that runs under the bar keeps its height).
    [[nodiscard]] ui::MapScreenLayout compute_layout() const;
    // 3df6:1ef0 after a window that cuts the view opened, closed or changed its size: bounds, camera clamps, both
    // markers (1177:07d0); closing redraws the map and, in the dual view, window 1's panel (4e91:038a).
    void view_bounds_changed();
    // The map window whose camera picks the cell under the mouse (map clicks, tools: 1e54:04a6 reads window
    // 5c31:0326, window 1 in the dual view) and its viewport.
    // Modern (#187): the view under the mouse (update_pick_view); Classic keeps the original's window 1.
    [[nodiscard]] int pick_window() const noexcept {
        if (!dual_) {
            return 0;
        }
        return settings_.extras.classic_canvas ? 1 : std::clamp(pick_, 0, map_views() - 1);
    }
    // Modern split views (#187): the view under the mouse becomes the one clicks and tools pick in, unless a button
    // is held (a drag stays in its view) or a window other than a map tool has the input.
    void update_pick_view();
    // The split view under canvas point `at` (0..2), nullopt over a panel, the bottom bar or outside the views.
    [[nodiscard]] std::optional<int> view_at(render::Point at) const noexcept;
    // Modern split views (#187): the wheel over view w zooms (full / half size, no magnifier) or scrolls it.
    void wheel_view(int window, float dx, float dy, bool shift, render::Point at);
    [[nodiscard]] render::MapViewport pick_viewport() const noexcept;
    // Window 1's panel (and window 2's) and the views anew, window 0's panel untouched (dual on, split, window 1's
    // stage).
    void redraw_dual_panel();
    // Window 1's (or 2's) panel column from the top bar to the canvas bottom (#185; empty when it is not shown).
    [[nodiscard]] render::Rect window_column(int window) const noexcept;
    // The bottom bar drawn again inside `area` only (a panel column drawn down to the canvas bottom puts it back on
    // top).
    void redraw_bar_over(render::Rect area);
    // SCHNELLGANG: speed 80 with the action counter running until Esc (main loop image 0x18E4).
    void start_fast_forward();
    void end_fast_forward();
    // Modern (#204): one more click on the running hourglass raises the time multiplier one step (up to x5).
    void raise_turbo();
    // Modern: the hourglass boxes of the panels, the only targets polled while fast-forward runs.
    [[nodiscard]] ui::HitTable fast_forward_hits() const;
    // The simulation's view level follows the active window (window 1 in dual mode, 5c31:0326).
    void sync_view_level();
    // The window context as its base (AppWindowContext is complete only in game_app.cpp).
    [[nodiscard]] WindowContext& window_context() noexcept;
    // The view state written into the next save.
    void store_view_state();
    [[nodiscard]] ui::MapFrameState frame_state() const;
    [[nodiscard]] std::vector<ui::HitTable> map_tables() const;
    // SYMBOLLEISTE changed in Optionen (270c:0000 cases 0x3F1 / 0x3F2): EIN closes the open left sub-menus, then the
    // left panels are drawn anew (MENUQK or the A pictures) and the left hit table follows. The map is not touched.
    void apply_quick_menu();
    // A left-panel event reached the map screen (0x82 / 0x83 set DS:0x0EEE, command_button_dispatch 1177:0580).
    void note_left_panel_event(std::uint16_t code);
    // The floppy's learning mode (#281) refuses event `code`: its message is queued and true returned.
    [[nodiscard]] bool learning_refuses(std::uint16_t code);
    // 2142:000a, after a tool window opened: the low-cash warning (#282).
    void tool_chosen(int tool);
    // Right edge of the left menu as drawn (open sub-menu pictures, else the panel / SYMBOLLEISTE strip, #114).
    [[nodiscard]] std::int32_t left_menu_right() const;
    // Comfort option Extras::right_click_closes_menu: Esc / a right click on the map screen closes the left sub-menu
    // opened last (issue #34).
    void close_last_submenu();
    // Menus and windows.
    void reset_flow();
    // The remake items of the System menu for the current screen and language (owner decision 2026-12-05).
    void update_menu_items();
    // A Classic run (title and game): the System menu has only the original's rows (owner decisions 2026-12-06, #87),
    // and the remake items' events are ignored there.
    [[nodiscard]] bool classic_menu() const noexcept;
    void on_menu_item(std::uint16_t code);
    void open_window(ModalWindow window);
    // A window of the registry; the remake's own windows that still stand in for original ones (LegacyWindow).
    bool open_registered(const WindowEntry& entry);
    void open_legacy_window(LegacyWindow window);
    void window_closed();
    void open_note(Text caption);
    void open_bank();
    [[nodiscard]] ModalWindow bank_window();
    bool bank_click(std::int32_t id);
    void open_report();
    void open_info();
    [[nodiscard]] ModalWindow info_window();
    // System > Mods (M8.11): the mod manager; the selection is stored at once (openA4.json), the installed set
    // is rebuilt when the window closes.
    void open_mods();
    void close_mods();
    // The mods' ui scripts: the next waiting dialog (oa4.ui.dialog) as a window; the player's answer goes back to the
    // script (ModsUi::close_dialog). An Extras entry chosen in the Mods window runs once that window has closed.
    void open_next_mod_dialog();
    void finish_mod_dialog(ModDialogState& state);
    void run_mod_extras(int id);
    // Mods > SUPPORT-PAKET: writes the bundle and shows where; closing that window returns to the Mods window.
    void open_support_bundle();
    // The maps of the new-game list: the original's and those of mods that are loaded.
    [[nodiscard]] std::vector<std::size_t> new_game_maps() const;
    // The maps of one drive of the new-game list (ui.md 5.4; the remake's drive mapping is in map_drives()).
    struct MapDrive {
        char letter = 'D';
        std::vector<std::size_t> maps;  // indexes into config_.maps
    };
    [[nodiscard]] std::vector<MapDrive> map_drives() const;
    // The drive letter shown in the list window of System-menu item `item`.
    [[nodiscard]] char list_drive(std::uint16_t item) const;
    // Rule options page: editable on the title screen, read-only in a running game.
    void open_rules(RuleMode mode);
    [[nodiscard]] ModalWindow rules_window();
    void rules_remember();
    // Replaces caption and buttons of the open window with a freshly built one (labels follow the settings).
    void refresh_window(const ModalWindow& fresh);
    // #262: the message log (Modern, in a running game). record_log adds the box `m` with the date of now, the kind
    // (log_kind_ of the caller, else the open window's) and the place noted by note_site; the log takes no part in the
    // simulation.
    [[nodiscard]] bool log_active() const noexcept;
    void record_log(const ui::ResolvedMessage& m, std::optional<LogKind> kind = std::nullopt);
    void jump_to_site(const LogSite& site);
    std::optional<LogKind> log_kind_;  // set by the event handlers around queue_message
    std::optional<LogSite> pending_site_;
    void queue_message(int speaker, int dialog, const std::string& own_text = {}, bool force = false,
                       std::optional<ui::PortraitRemap> remap = std::nullopt);
    // The resolved message (nullopt when messages are off, the record is 0xA0 or missing; logged).
    [[nodiscard]] std::optional<ui::ResolvedMessage> resolve(int speaker, int dialog, const std::string& own_text,
                                                             bool force, std::optional<ui::PortraitRemap> remap) const;
    void queue_own_text(Text text_id, bool force = true, int speaker = kAdvisor);
    // A system notice without a speaker line (#184): the box shows the text only (the advisor's portrait stays).
    void queue_plain_message(const std::string& own_text);
    // The mods' message boxes (game_mods.hpp) and, after a load, the missing or changed mods (design 9.1; the full
    // dialog comes with the mod manager, M8.11).
    void queue_mod_messages();
    void report_mod_changes();
    // Installed mods that cannot load (GameMods::load_problems), once per mod set (D5).
    void report_mod_problems();
    // A notice now (over the title / list windows) or queued (map screen).
    void notify(Text text_id);

    static constexpr int kAdvisor = 0x21;  // speaker of loan reminders and annual reports (economy.md 7, 9.4)
    static constexpr int kBanker = 0x1C;   // banker portrait (economy.md 9.1, 9.3)
    void settings_changed();
    // Makes the player's key overrides the active set (none in a Classic run).
    void apply_key_overrides() const;
    // #169: the original texts the windows use now (null: the data's) and switching to them.
    [[nodiscard]] const OriginalTexts* wanted_texts() const noexcept;
    void sync_texts();
    // #169: after a switch of the menu language, a note when the original texts are not all in it.
    void announce_missing_texts();
    // Graphics (issue #180, SystemServices): apply with a running confirmation, the answer, the countdown.
    void apply_display(const DisplaySettings& next);
    void confirm_display(bool keep);
    void tick_display_confirm(std::int64_t elapsed_us);
    [[nodiscard]] std::vector<render::Size> resolutions(const DisplaySettings& d) const;
    // The stock base-price inputs of the player's data (PLT1..3.COL, BASE.DAT) and the day/night option.
    [[nodiscard]] sim::city::BasePriceSource stock_bases() const;
    void apply_scroll_options();
    bool force_smooth_ = false;  // --bench-scenario scroll: smooth scrolling regardless of the setting
    // Accessibility (#267) and language pack (#269): the process-wide overlay colours and the pack's texts follow the
    // settings (both off in a Classic run).
    void apply_accessibility();
    [[nodiscard]] render::Point window_position(render::Size size) const;
    [[nodiscard]] std::string t(Text id) const { return text(id, language()); }

    AppResources res_;
    AppConfig config_;
    Settings settings_;
    ui::UiResources data_ui_{};                   // res_.ui as given: the data's A4.FMT and messages (#169)
    ui::ClockNames data_clock_{};                 // ... and clock names
    const OriginalTexts* shown_texts_ = nullptr;  // what sync_texts applied (null: the data's)
    bool texts_synced_ = false;
    std::string applied_pack_;         // the language pack in use (language_pack.hpp)
    std::uint64_t modal_base_ = 1;     // background-stack sequence at the last frame without a modal dialog (#286)
    bool auto_pause_pending_ = false;  // a message was shown: the pause banner opens once it is closed (#267)
    Language announced_language_ = Language::de;  // menu language of the last announce_missing_texts check
    std::unique_ptr<audio::SoundBoard> audio_;    // sound and music (ui.md 18)

    render::Framebuffer8 canvas_;
    std::unique_ptr<ui::Desktop> desk_;
    ui::InputRouter idle_input_;  // used before the first set_canvas
    Screen screen_ = Screen::title;
    bool started_ = false;
    bool quit_ = false;
    // #407: the original's quit sequence (tile wipe 2767:045e mode 1, docs/spec/ui.md); the program ends after it.
    struct ExitWipe {
        bool active = false;
        bool done = false;
        std::int32_t pass = 0;              // 0..passes, one pass over all tiles per step
        std::int32_t passes = 0;            // 42 on 640x480, more on a larger canvas (the centre tiles start later)
        std::vector<std::int64_t> pass_us;  // wall time of every pass (set when the wipe starts)
        std::int64_t carry_us = 0;          // time not yet spent on passes
        std::int64_t fade_us = 0;           // the palette fade to black after the last pass
    } exit_wipe_;
    void step_exit_wipe(std::int64_t elapsed_us);
    void snapshot_exit_frame();           // the complete frame at the quit confirmation, wiped instead of the UI
    render::Framebuffer8 exit_snapshot_;  // (the confirm window closes in the UI, the original keeps it up)
    bool shift_held_ = false;
    bool ctrl_held_ = false;
    bool alt_held_ = false;
    bool editor_requested_ = false;
    bool classic_restart_requested_ = false;
    bool full_redraw_ = false;
    bool map_dirty_ = false;
    bool return_to_title_ = false;
    bool menu_return_ = false;  // reopen the System menu when the current window closes (title screen)
    // A sub-menu tool cell pressed on the map screen: its tool opens when the button is released over the same cell
    // (ui.md 9), so the new tool window never sees that click. 0 = none.
    std::uint16_t armed_tool_ = 0;
    // DS:0x0EEE: the lower left panel shows PROJEKT (MENUC4*) instead of BAUEN; set by 0x82 / 0x83 and kept when the
    // sub-menu closes, so the closed panel keeps the A picture of the last button (ui.md 9).
    bool lower_project_ = false;
    // The left panels as drawn on the map screen: MENUQK (true) or the text panels (SYMBOLLEISTE,
    // Settings::quick_menu).
    bool quick_drawn_ = false;
    // Modern Spiel laden (#372): what the drive box shows: C: the players' saves, A: the autosaves, Q / S: the quick
    // save.
    enum class LoadView : std::uint8_t { players, autosaves, quick };
    LoadView load_view_ = LoadView::players;
    std::size_t drive_ = 0;  // the new-game list's drive (index into map_drives())

    ui::TitleFlow flow_;
    std::unique_ptr<ModsPage> mods_page_;
    WindowHost windows_;
    HelpWindow help_;        // the in-game help over everything (#211)
    LogWindow log_window_;   // the message log over everything (#262)
    InsightWindow insight_;  // vehicle list, station list and history graphs (#264)
    KeybindWindow keybind_;  // Optionen > TASTENBELEGUNG, over everything (#212)
    WindowManager game_windows_;
    SystemUiState system_state_;  // options of the System-menu windows without a remake feature yet, the pause program
    std::unique_ptr<AppWindowContext> window_ctx_;
    [[nodiscard]] PaletteChoice screen_palette() const;
    std::optional<PaletteChoice> palette_override_;  // a window's own palette (Börse)
    std::unique_ptr<VideoPlayer> video_;             // videos over the title screen (intro, game end)
    std::unique_ptr<AccredForm> form_;               // the launcher's identification form, between two intro lists
    std::deque<VideoStage> stages_;                  // what is still to come after the current video or form
    std::optional<VideoEvent> pending_video_;        // the game-end video, played once the title screen is back
    std::deque<Notice> notices_;
    bool news_picture_gap_logged_ = false;  // the "no news pictures in the data folder" line is logged once (#301)
    ui::PictureShow picture_show_;
    std::unique_ptr<formats::Flic> picture_flic_;  // the running show's animation (kept until the next show)
    ui::VoiceHooks picture_voice_;
    std::optional<PaletteChoice> picture_saved_override_;  // the palette override before the picture show
    std::optional<ui::ResolvedMessage> picture_message_;   // shown when the picture show ends
    bool picture_under_message_ = false;                   // the intro picture stays while its message is open
    bool picture_music_ = false;                           // the show interrupted the music (restored on close)
    // Widescreen: the intro and news pictures cover the whole screen in the original, so the canvas outside their
    // 640x480 area shows the title edge rules (intro) or black (news) and the picture's palette, not the dimmed map.
    bool intro_outside_ = false;
    // The cover is the title edge fill (the picture's palette); else it is shown true black (#135).
    bool outside_edge_fill_ = false;
    const formats::IndexedImage* outside_picture_ = nullptr;  // the picture of that edge fill
    // The canvas (and HD layer tags) as it was before that cover, put back outside the picture's area when the show
    // closes (#121): the map screen, open windows and tool marks return exactly as they were.
    render::Framebuffer8 outside_saved_;
    std::vector<std::uint16_t> outside_saved_tags_;
    render::Rect outside_area_{};
    // DS:0x255A after the program start: the first new game shows the intro and news 0x38; until then a loaded game
    // runs without the 1 April annual report (economy.md 12, 7).
    bool intro_pending_ = true;
    bool intro_due_ = false;                            // queue_intro at the next enter_map_screen
    bool voice_aborted_ = false;                        // DS:0x2561: the last clip was stopped with Esc / right click
    std::deque<scripting::UiDialog> mod_dialogs_;       // waiting dialogs of the mods' ui scripts
    std::shared_ptr<ModDialogState> shown_mod_dialog_;  // the one on the screen
    int pending_extras_ = 0;                            // Extras entry chosen in the Mods window (0 = none)
    bool pending_support_ = false;                      // SUPPORT-PAKET pressed in the Mods window
    bool support_return_ = false;                       // the support window is open: closing it reopens Mods

    std::unique_ptr<GameSession> session_;
    TickPacer pacer_;
    ui::MapScreenLayout layout_{};
    std::vector<ui::HitTable> map_hits_;
    ui::HitTable left_menu_hits_;  // the left panel's cells while a tool window is open (menu_tables, #114)
    render::Camera camera_{};
    ui::MapScroller scroller_;
    ui::MapZoom zoom_level_{};        // wheel zoom (remake extra): half, full, 2x, 3x; not saved
    render::Framebuffer8 magnified_;  // source picture of a magnified map view
    // HD art (D6 (b)).
    std::int32_t present_scale_ = 0;
    bool hd_on_ = false;      // layer plane attached (HD art exists and the presentation can show it)
    bool art_dirty_ = false;  // the cosmetic mods changed: redraw at the next frame
    ui::LayerPlane layers_;
    std::vector<std::int32_t> sprite_scales_;
    std::vector<std::int32_t> picture_scales_;
    std::uint64_t art_generation_ = 0;
    std::optional<Language> text_language_;  // the language the art's game texts were last set to
    render::HdMap hd_map_;                   // kept between frames: only the changed tiles are drawn again
    render::Framebuffer8 hd_snapshot_;       // 8-bit map picture of hd_map_'s area
    render::Magnifier hd_magnifier_{};
    std::int32_t hd_map_scale_ = 1;  // 1 = no HD map
    std::int32_t hd_map_tried_ = 1;  // art scale of the last map drawing (a change asks for a new map picture)
    FrameTimes times_{};
    float level_rest_ = 0;                             // wheel fractions of the Alt + wheel level step
    std::unique_ptr<LevelPeek> level_peek_;            // the EBENE window shown while the level steps (#210)
    std::string quick_note_;                           // #331: game text of the note, empty = none
    render::Rect quick_note_rect_{};                   // where it was drawn last
    std::int64_t quick_note_left_us_ = 0;              // wall-clock time until it goes
    float zoom_rest_ = 0;                              // wheel fractions of the map zoom
    float modal_rest_ = 0;                             // wheel fractions of a window's list
    std::array<MapWindowView, kMaxMapViews> views_{};  // window 0's camera is camera_
    std::array<SatelliteView, kMaxMapViews> sats_{};
    bool dual_ = false;                   // DS:0x0EAA
    bool triple_ = false;                 // Modern (#187): window 2 is shown too (only with dual_)
    int pick_ = 1;                        // Modern (#187): the view clicks and tools pick in (the hovered one)
    int drag_view_ = 0;                   // the view a middle-button drag scrolls (the one it started in)
    std::int32_t split_ = kDefaultSplit;  // DS:0x0EA6
    double wide_split_ = 0.5;             // Modern: centre of window 1's panel as a fraction of the map area
    bool split_drag_ = false;             // Modern: window 1's panel column is being dragged (#127)
    std::int32_t split_grab_ = 0;         // cursor x - panel x when the drag started
    int peek_window_ = 0;                 // the view the level window of Alt + wheel belongs to (#347)
    int panel_window_ = 0;                // the window whose panel opened the current map-window window
    std::int32_t view_cut_ = 0;           // rows the Umsatz bar takes off the map view (6a1a:4B24 = 448 - cut)
    bool fast_forward_ = false;
    int fast_forward_speed_ = 0;  // DS:0x0EC8 - 1: the speed before SCHNELLGANG
    int turbo_step_ = 0;          // Modern: the hourglass step (#204), 0 = x1
    std::chrono::nanoseconds tick_time_budget_{std::chrono::milliseconds(12)};  // Modern: tick work cap per frame
    int synced_view_level_ = -1;  // the level last sent with SetViewLevel (-1: none yet)
    int bar_drag_ = -1;           // window whose satellite scroll bar is being dragged, -1 = none (Modern only)
    std::optional<render::Point> hover_cursor_;  // cursor at the last satellite hover update
    std::uint16_t drawn_hour_ = 0xFFFF;          // hour of the clock in the date bar
    std::uint64_t drawn_ticks_ = 0;              // session ticks of the last map picture
    const GameMods* reported_mods_ = nullptr;    // mod set whose load problems were shown (report_mod_problems)
    std::uint64_t saved_ticks_ = 0;              // session ticks at start, load or the last save (unsaved-game check)
    std::optional<std::filesystem::path> pending_load_;  // a confirmed quick load, done at the start of the frame

    // Save slots (#260, #263): the list entries of a System menu list, their rows, thumbnails and the Modern save flow.
    [[nodiscard]] std::vector<SlotId> list_slots(std::uint16_t item) const;
    [[nodiscard]] std::string modern_slot_row(SlotId id) const;
    // The text of a used Modern list row: name, separator, timestamp (Spiel laden and Spiel sichern alike).
    [[nodiscard]] static std::string slot_row_text(std::string_view name, std::string_view saved_at,
                                                   const SlotInfo& info);
    [[nodiscard]] bool load_from(const std::filesystem::path& folder, std::string_view what);
    [[nodiscard]] bool write_slot(const std::filesystem::path& folder, SlotMeta meta);
    [[nodiscard]] SlotMeta make_meta(std::string_view label) const;
    [[nodiscard]] std::vector<std::uint8_t> make_thumbnail() const;
    void begin_named_save(unsigned slot);
    void decorate_slot_list(ui::Desktop& desktop, std::uint16_t item, std::size_t first,
                            std::span<const render::Rect> rows);
    struct CachedThumb {
        std::filesystem::file_time_type stamp{};
        ThumbRgb picture;
    };
    std::map<std::string, CachedThumb> thumb_cache_;
    // #434: the larger preview of the hovered own map beside the New-game list. `entry` is the list entry or
    // ui::TitleFlow::kNoEntry; the canvas pixels under the preview are kept and put back when it changes or goes.
    void show_map_preview(std::size_t entry, std::uint16_t item);
    void restore_map_preview();
    struct PreviewBackup {
        render::Rect area{};
        std::vector<std::uint8_t> pixels;
    };
    PreviewBackup preview_backup_;

    // Replay viewer (#266; game_app_replay.cpp).
    void run_replay_ticks(std::int64_t elapsed_us);
    bool replay_key(const ui::KeyInput& key);
    void replay_jump(std::uint16_t year, std::uint16_t month, std::uint16_t day);
    void open_replay_list();
    [[nodiscard]] ModalWindow replay_list_window();
    void draw_replay_hud(render::Rect clip);
    [[nodiscard]] std::vector<std::pair<std::string, bool>> replay_hud_lines() const;  // text, warning colour
    void step_replay_goto();
    void end_replay_view();
    struct ReplayGoto {  // a jump the viewer is still running (a date, or a tick for End)
        bool by_date = true;
        std::uint16_t year = 0;
        std::uint16_t month = 0;
        std::uint16_t day = 0;
        std::uint64_t tick = 0;
    };
    std::unique_ptr<ReplayPlayer> replay_;
    std::optional<ReplayGoto> replay_goto_;
    bool replay_paused_ = false;
    int replay_level_ = 1;  // index into the viewer's speed steps (1 = the game's own default speed 40)
    std::string replay_hud_drawn_;
    std::string replay_name_;              // folder name of the running game's replay (map + start time)
    std::vector<ReplayInfo> replay_list_;  // the open list window's rows
    std::optional<std::filesystem::path> pending_replay_;  // chosen in the list, opened at the start of the next frame

    // Rule options page state.
    enum class Pending : std::uint8_t { none, rules_from_info };
    enum class Reopen : std::uint8_t { none, options, options_over_menu, rules };
    sim::RuleOptions new_rules_{};                           // chosen for the next new game
    FixesProfile new_fixes_profile_ = FixesProfile::custom;  // the Patches page choice behind new_rules_' fixes
    sim::RuleOptions rules_view_{};  // copy of the running game's options for the read-only page
    std::unique_ptr<RulePage> rules_page_;
    std::unique_ptr<RuleWindow> rules_window_;  // the open rule page's layout, scroll and legend
    Pending pending_ = Pending::none;           // a window opened from a button handler, after it closed itself
    RuleMode pending_mode_ = RuleMode::fixes;   // which rule page the pending window opens
    int pending_info_tool_ = -1;                // INFORMATION (#314): log 0 / lists 1..3 to open after it closed
    Reopen reopen_ = Reopen::none;              // settings page to open again after a canvas change (#158)

    // Graphics (issue #180): the change waiting for BEHALTEN? and the settings to go back to without an answer.
    struct DisplayConfirm {
        DisplaySettings previous{};
        std::int64_t remaining_us = 0;
    };
    std::optional<DisplayConfirm> display_confirm_;
    std::vector<render::Size> display_modes_;  // fullscreen modes of the window's display (pixels)
    render::Size display_usable_{};            // its usable area (pixels); {} = unknown
    std::uint64_t display_generation_ = 0;     // counts applies, answers and timeouts (Optionen redraws)

    // Bank window state (economy.md 9.2): amount in units, digit cursor (0 = leftmost of 9), term in years.
    std::int32_t bank_amount_ = 0;
    int bank_cursor_ = 8;
    unsigned bank_term_ = 1;
};

}  // namespace oa4::app
