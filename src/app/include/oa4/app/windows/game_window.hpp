#pragma once
// The game-UI window framework (docs/roadmap/game-ui.md, package G0b): every in-game window, panel and tool of
// docs/spec/ui.md 8.1 is a GameWindow, created through the window registry (registry.hpp) and run by the
// WindowManager (window_manager.hpp) with the original's semantics (ui.md 2.5, 8, 12):
//
//  - a modal window runs its own event loop: the simulation stands still, only its hit tables get events, and only
//    Esc or a right click closes it unless the window says otherwise (CloseRule);
//  - windows close in reverse order of opening, each restoring its saved backgrounds, then the map is redrawn;
//  - a non-modal window (the Umsatz bar) stays on the map screen while the game runs; its hit ids are routed with
//    the map screen's tables and it gets a refresh once per game day / hour.
//
// A window talks to the game only through WindowContext (desktop, session, commands, messages, sounds, palette), so
// a package adds a window in its own file without touching game_app.cpp.
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/app/windows/map_preview.hpp"
#include "oa4/app/windows/vehicle_texts.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/render/magnify.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/render/overlay.hpp"
#include "oa4/sim/commands/command.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/ui/desktop.hpp"

namespace oa4::sim {
struct GameState;
}  // namespace oa4::sim
namespace oa4::sim::transport {
struct Network;
}  // namespace oa4::sim::transport
namespace oa4::sim::city {
struct City;
}
namespace oa4::world {
struct GameTables;
}  // namespace oa4::world

namespace oa4::app {

class GameSession;
namespace audio {
class AudioService;
}
class SystemServices;

// Palette the presentation needs for the current screen.
struct PaletteChoice {
    std::string file;  // "PLTI.COL", "PLT1.COL", ...; a .PAL file (one 8-bit palette) with bank kPalFile
    int bank = 3;
    static constexpr int kPalFile = -1;
    friend bool operator==(const PaletteChoice&, const PaletteChoice&) = default;
};

// The remake's own windows (app_window.hpp) that still stand in for an original window until its package replaces
// them (G5 report, G9 bank, G11 info).
enum class LegacyWindow : std::uint8_t { bank, report, info, rules_fixes, rules_tweaks };

// What a window may use of the game. Implemented by GameApp and by test fakes.
class WindowContext {
public:
    WindowContext() = default;
    WindowContext(const WindowContext&) = delete;
    WindowContext& operator=(const WindowContext&) = delete;
    WindowContext(WindowContext&&) = delete;
    WindowContext& operator=(WindowContext&&) = delete;
    virtual ~WindowContext() = default;

    [[nodiscard]] virtual ui::Desktop& desktop() = 0;
    // Null on the title screen.
    [[nodiscard]] virtual GameSession* session() = 0;
    [[nodiscard]] virtual Language language() const = 0;
    // The language A4.FMT window `fmt_id` is shown in (#169): what a window draws by code into an original window
    // (names, months, the year letter) uses it, so every window is in one language. The menu language when the
    // window's texts exist in it (an imported edition or the own English labels), else the data's; Classic: always
    // the data's. Default (test fakes): language().
    [[nodiscard]] virtual Language window_language(std::int64_t /*fmt_id*/) const { return language(); }
    // Where the original's 640x480 screen lies for the windows that sit on the bottom bar (Bericht, Wachstum, Bank):
    // (bottom bar x, bottom bar y - 448), so they keep the original's place relative to the centred bottom bar and
    // are centred horizontally in widescreen. (0, 0) in the Classic 640x480 canvas and in test fakes.
    [[nodiscard]] virtual render::Point bottom_bar_origin() const { return {}; }
    // Where a window that fills the original's whole 640x480 screen draws it (the Börse): the centred dialog area of
    // the map screen. (0, 0) in the Classic canvas, off the map screen and in test fakes.
    [[nodiscard]] virtual render::Point dialog_origin() const { return {}; }
    // Satellite stage 1..3 of the map screen (corner pixels, right panel).
    [[nodiscard]] virtual int satellite_stage() const = 0;
    // The game's scenario word (DS:0x0FA4, the map number 1..10, 0 = none): the satellite TRAIN / BUS toggle checks it
    // (3df6:13c4, #285). Test fakes: 0.
    [[nodiscard]] virtual unsigned scenario() const { return 0; }
    // Runs a player command at once (the simulation stands still while a modal window is open), journaled for
    // replays. Without a session: Reason::unavailable.
    virtual sim::cmd::Result issue(const sim::cmd::Command& command) = 0;
    // Queues a message box: DIAL text `dialog` of speaker `speaker` (ui.md 3).
    virtual void message(int speaker, int dialog) = 0;
    // The map place of the construction the next message() is about (map cell and level; the message log's jump
    // target, #262). Call it right before message(); a message without a call has no place. Test fakes ignore it.
    virtual void note_site(int /*x*/, int /*y*/, int /*level*/) {}
    // A tool window (event 0x100 + `tool`) was chosen: 2142:000a ends with the price check that may warn about low cash
    // (1177:2f1a, #282). Test fakes do nothing.
    virtual void tool_chosen(int /*tool*/) {}
    // Queues a message box with an own text (game encoding), always shown.
    virtual void own_message(const std::string& text) = 0;
    // The same with a speaker (PNAME record, e.g. kSiteManager); test fakes without speakers show it plainly.
    virtual void own_message_as(int /*speaker*/, const std::string& text) { own_message(text); }
    // The NUL-terminated EXE text at DGROUP offset `ds` (world::dgroup_text); empty without the executable's tables
    // (test fakes).
    [[nodiscard]] virtual std::string exe_text(std::uint32_t /*ds*/) const { return {}; }
    // The original copies an own text into its message buffer 6a1a:5D5A before showing it: the EXE text at `ds` with
    // its `%s` / `%ld` filled with `arg` goes there, whatever the menu language (GameSession::message_text, #160).
    void message_buffer(std::uint32_t ds, std::string_view arg = {});
    // Opens a registered window on top of the current one (e.g. the text input from a name button). False when no
    // window has that name or it closed at once.
    virtual bool open_window(std::string_view name) = 0;
    // Opens the remake's own window that stands in for an original one (LegacyWindow).
    virtual void open_legacy(LegacyWindow window) = 0;
    // The map view must be drawn again (after a window closed, or its content changed under a window).
    virtual void redraw_map() = 0;
    // A window that leaves the map view less room opened, closed or changed its size (DS:0x1142, 0x15F2, 0x1646,
    // the Umsatz bar's stage; 3df6:1ef0, ui.md 11-14): the view bounds and the camera limits are recomputed.
    virtual void view_bounds_changed() = 0;
    // Map window 0's rectangle on the canvas as drawn now (the bottom ends above an open Umsatz bar in the Classic
    // layout, ui.md 11). The default is the Classic main view.
    [[nodiscard]] virtual render::Rect map_view_rect() const { return {32, 16, 448, 432}; }
    // Canvas rectangles of the UI that lie over the map view's area (the left menu with an open sub-menu, the bottom
    // bar, the side panels, the top bar; Modern only, empty in the Classic canvas). Ghost previews, refusal tints and
    // XOR outlines never touch them (#375).
    [[nodiscard]] virtual std::vector<render::Rect> ui_overlay_rects() { return {}; }
    // Digital sound clip by file name ("TURNPAGE.VOC", ui.md 18.1); played when sound is on.
    virtual void play_sound(std::string_view clip) = 0;
    // Music and clip control (audio/sound_board.hpp: Spielinfo music, news picture show, spoken numbers); null when
    // the context has no sound board (test fakes).
    [[nodiscard]] virtual audio::AudioService* audio() { return nullptr; }
    // Palette override while a window shows its own picture (Börse: PLTJ.COL); nullopt = back to the screen's. It
    // applies inside the dialog area (dialog_origin, 640x480) and the message box; outside, a wider screen keeps its
    // own palette, dimmed.
    virtual void set_palette(std::optional<PaletteChoice> palette) = 0;
    // Settings and System menu of the System-menu windows (system_services.hpp); null in test fakes.
    [[nodiscard]] virtual SystemServices* system() { return nullptr; }
    // Texts of the right panel's vehicle info read from the executable (empty without one).
    [[nodiscard]] virtual const VehicleTexts& vehicle_texts() const;
    // Read-only transport state (vehicles) of the running game; null without a game or its transport model.
    // The default asks session().
    [[nodiscard]] virtual const sim::transport::Network* network();

    // Map tools (ui.md 16.1, package G2a); the defaults are a context without a map view.
    // The result a command would have now, computed on a copy (the tool's price preview); nothing changes.
    [[nodiscard]] virtual sim::cmd::Result check(const sim::cmd::Command& /*command*/) {
        return sim::cmd::Result{.reason = sim::cmd::Reason::unavailable};
    }
    // Camera, origin and clip of map window 0 as drawn now (picking the cell under the mouse); nullopt off the map
    // screen. With a magnified map (2x / 3x, render/magnify.hpp) it is the viewport of the source picture: convert
    // canvas points with map_point() first.
    [[nodiscard]] virtual std::optional<render::MapViewport> map_viewport() { return std::nullopt; }
    // Modern split views (#187): every map view a click can pick in, in canvas pixels; map_viewport() is the one under
    // the mouse (a drag keeps the view it started in). Empty: only map_viewport()'s clip picks.
    [[nodiscard]] virtual std::vector<render::Rect> map_pick_rects() { return {}; }
    // The map view's magnification (factor 1 = none; then map_viewport() is in canvas pixels).
    [[nodiscard]] virtual render::Magnifier map_magnifier() { return {}; }
    // A canvas point in the pixels of map_viewport() (the magnified source picture, or the canvas itself).
    [[nodiscard]] render::Point map_point(render::Point canvas) {
        const render::Magnifier m = map_magnifier();
        return m.scale() > 1 ? m.to_source(canvas) : canvas;
    }
    // Draws the map picture again at once, only inside `clip` (a tool session repaints the cells it changed while its
    // window stays open over the left part of the view).
    virtual void paint_map(render::Rect /*clip*/) {}
    // The city model of the running game (building tables, map layers) for read-only queries of the building and
    // land tools (footprints, land overview); null without a game or in a context without one.
    [[nodiscard]] virtual const sim::city::City* city_model() { return nullptr; }
    // The building tools may replace property the player does not own: the Optionen extra "build over" is on and Shift
    // is held (transport.md 3.8.5g; the command building_replace instead of building_place).
    [[nodiscard]] virtual bool build_over_held() { return false; }
    // The building tools put a reservation instead of a building: the Optionen extra "reserve buildings" is on and Alt
    // is held (transport.md 3.8.5i; the command building_reserve instead of building_place). Key table (#211): ALT +
    // CLICK, KeyAction::reserve_click.
    [[nodiscard]] virtual bool reserve_held() { return false; }
    // Display of the reservations (3.8.5i): the map as it would look with every reserved building built, for the tools
    // to draw as a faint ghost; nullopt without reservations or a game.
    [[nodiscard]] virtual std::optional<MapPreview> reservation_preview(render::Rect /*clip*/) { return std::nullopt; }
    // The extra itself (Optionen), Shift or not: whether the tool hint mentions Shift (#250).
    [[nodiscard]] virtual bool build_over_enabled() { return false; }
    // Fix fix.ui.boerse_refresh of the game's rules (issues #49, #100): the Börse redraws its trade part after a buy.
    // Off in test fakes.
    [[nodiscard]] virtual bool boerse_refresh() { return false; }
    // The full edge hit areas (ui.md 1, always outside Classic since #99): the left panels' boxes reach down to x 0.
    [[nodiscard]] virtual bool full_edge_hits() const { return false; }
    // Modern (not the Classic canvas): the remake's demolish tool has its row in the BAUEN sub-menu and its cell in
    // the quick panel (#81). Off in test fakes.
    [[nodiscard]] virtual bool demolish_tool() { return false; }
    // A Modern run (not Classic): the remake's own construction rules and their explanations (#134, #141, #142).
    [[nodiscard]] virtual bool modern_rules() { return false; }
    // Better menus (#114, Modern only; off in test fakes): the Optionen row BESSERE MENÜS is on. Tool windows open
    // beside the open left menu, and the menu stays clickable while a tool window is open.
    [[nodiscard]] virtual bool better_menus() { return false; }
    // Modern canvas (not Classic): the remake's keyboard extras of the tools (R cycles the variants, #115).
    [[nodiscard]] virtual bool modern_ui() { return false; }
    // The time multiplier of the running fast-forward ("X1" .. "X5", Modern only, #204); empty in Classic and fakes.
    [[nodiscard]] virtual std::string fast_forward_label() { return {}; }
    // Right edge (canvas x) of the left menu as drawn now: the open sub-menus' pictures, else the panel or the
    // SYMBOLLEISTE strip. 0 in test fakes (no menu).
    [[nodiscard]] virtual std::int32_t menu_right() { return 0; }
    // Appends the hit tables of the left menu's own strip (the three toggles, or the SYMBOLLEISTE cells); the open
    // sub-menus' tables come from the window manager.
    virtual void menu_tables(std::vector<const ui::HitTable*>& /*out*/) {}
    // A click on a left menu entry while a tool window was open (that window is closed already): handled like a click
    // on the map screen (toggle a sub-menu, open the tool).
    virtual void menu_click(std::uint16_t /*code*/) {}
    // Appends the hit tables of the right panels (window 0, and window 1 in the dual view) as the map screen polls
    // them.
    virtual void panel_tables(std::vector<const ui::HitTable*>& /*out*/) {}
    // Whether `code` (a right-panel box or a pad key) is one the original's panel handler 3df6:13c4 also runs while a
    // map tool is open (ui.md 16.1): the pad, the movement index, the satellite map and bar, a vehicle number.
    [[nodiscard]] virtual bool tool_panel_accepts(std::uint16_t /*code*/) { return false; }
    // Runs such an event (the view may have changed: the camera, the satellite rows).
    virtual void tool_panel_event(std::uint16_t /*code*/) {}
    // Draws the map screen at once if an event asked for a full redraw (a tool window draws itself over it).
    virtual void flush_screen_redraw() {}
    // Modern: a Ctrl key is held, so the build tools work in remove mode until it is released (#120). Classic and test
    // fakes: false.
    [[nodiscard]] virtual bool remove_key_held() { return false; }
    // Modern: in build mode the build tools highlight the player's own building under the mouse for removal and a right
    // click there removes it (#117). Classic and test fakes: off.
    [[nodiscard]] virtual bool hover_removal() { return false; }
    // The executable's tables (satellite colours of the Spielinfo maps); null without them.
    [[nodiscard]] virtual const world::GameTables* game_tables() const { return nullptr; }
    // The screen palette as shown now (the file and bank of the date and hour, or a window's own); null without game
    // data (test fakes). The BMP export writes it into the file.
    [[nodiscard]] virtual const formats::Palette* screen_palette() { return nullptr; }
    // Draws the map view with the given viewport and view state into `fb` (an off-screen picture of the Spielinfo
    // overview, 4b7c:015e); false without a map painter or a game.
    virtual bool render_map(render::Framebuffer8& /*fb*/, const render::MapViewport& /*view*/,
                            const render::MapViewState& /*state*/) {
        return false;
    }
    // Folder for files the player exports (BMP of the Spielinfo maps); created on use.
    [[nodiscard]] virtual std::filesystem::path export_dir() const { return std::filesystem::current_path(); }
    // Site preview of the Filialen window (ui.md 13, 5388:1b0a), clipped to `rect`: LAGE draws the map view of window
    // 0 (origin (32, 16) + `shift`, full size; `shift` = the window's bottom_bar_origin) with top-left cell `camera`,
    // only inside `rect` (152e:0330); PUNKT the satellite
    // colours of the 64 map columns from `first_column`, rows 6..126, two pixels per column (3df6:0e56). Default (test
    // fakes): nothing.
    virtual void draw_map_preview(render::Rect /*rect*/, render::Point /*camera*/, render::Point /*shift*/) {}
    virtual void draw_overview(render::Rect /*rect*/, int /*first_column*/) {}
    // ZU STANDORT: the main map view moves so that cell (x, y) at ground level `level` is in its middle (5388:1b0a).
    virtual void centre_map(int /*x*/, int /*y*/, int /*level*/) {}
    // Picking a vehicle in the right panel (1177:2f66): the main map view moves so that the head car at (x, y) and
    // `level` is in its middle, one column further left than ZU STANDORT. Only called for a vehicle on the map.
    virtual void follow_vehicle(int /*x*/, int /*y*/, int /*level*/) {}
    // The same for the number grid of map window `window` (1177:2f66(w, n): window 1's grid moves window 1's view).
    // The default follows with window 0 and ignores window 1.
    virtual void follow_vehicle_in(int window, int x, int y, int level) {
        if (window == 0) {
            follow_vehicle(x, y, level);
        }
    }
    // The right panel of map window 1 in the dual view or window 2 with three views (Modern, #187): its left edge
    // x_sat and satellite stage (ui.md 4.4.2); nullopt when that window is not shown (and in test fakes).
    struct PanelPlace {
        std::int32_t x_sat = 0;
        int stage = 1;
    };
    [[nodiscard]] virtual std::optional<PanelPlace> split_panel(int /*window*/) const { return std::nullopt; }

    // The right panel's map-window windows (ui.md 4.4.1): ANZEIGE 20, 180 degrees 21, EBENE 22, CODES.
    struct MapViewSettings {
        int zoom = 1;          // DS:0x0ECA + 2w: 1 NORMAL, 2 BREIT
        bool rotated = false;  // DS:0x0ECE + 2w: the 180-degree picture
        int level = 15;        // DS:0x0ED4 + 2w: deepest visible level
        friend bool operator==(const MapViewSettings&, const MapViewSettings&) = default;
    };
    // The map window (0, 1 or 2) whose panel button opened the current window; 0 in test fakes.
    [[nodiscard]] virtual int panel_window() const { return 0; }
    // The map window the tools pick in (map_viewport(): window 1 in the dual view, ui.md 4.4.2); 0 in test fakes.
    [[nodiscard]] virtual int pick_window() const { return 0; }
    // Right edge of map window `window`'s screen part (DS:0x0EA4 + 2w): the canvas width for window 0, the dual-view
    // split for window 1, window 2's panel edge with three views (#187). The windows 20-22 sit left of that panel's
    // 48-pixel column.
    [[nodiscard]] virtual std::int32_t panel_right_edge(int /*window*/) const { return 640; }
    // The settings of map window `window`; nullopt without a map screen.
    [[nodiscard]] virtual std::optional<MapViewSettings> map_view_settings(int /*window*/) { return std::nullopt; }
    // New settings for map window `window`, applied as the original does: a changed zoom moves the satellite marker,
    // clamps the camera and redraws the window (1e19:0104 with code 0x35); a changed level or 180-degree flag redraws
    // it (the 180-degree picture uses the mirrored camera, maps.md "180 degree view").
    virtual void set_map_view_settings(int /*window*/, const MapViewSettings& /*settings*/) {}
    // The Modern map overlay (#261, #320): the current one and a new choice from the overlay menu; test fakes: none.
    [[nodiscard]] virtual render::OverlayKind overlay_kind() const { return render::OverlayKind::none; }
    virtual void set_overlay_kind(render::OverlayKind /*kind*/) {}
    // The drive serial number the CODES window's I.D. is made of (4c42:051e); the original under DOSBox reads
    // 0x00001234 (map_panel.hpp).
    [[nodiscard]] virtual std::uint32_t drive_serial() const { return 0x00001234U; }

    // Remake extra P2 (docs/design/ghost-preview.md). Whether the ghost preview is on (Optionen, off in test fakes).
    [[nodiscard]] virtual bool ghost_preview() { return false; }
    // The command run on a copy (`free`: without the cash and material tests, the map editor's path) and, when the
    // copy has a map, the map view's pixels before and after it inside `clip` (canvas pixels). nullopt without a game,
    // a map view or a map painter.
    [[nodiscard]] virtual std::optional<MapPreview> preview_map(const sim::cmd::Command& /*command*/, bool /*free*/,
                                                                render::Rect /*clip*/) {
        return std::nullopt;
    }
    // The same for a change that is no command (SP.4: a super-project line replayed on a copy of the network); the
    // result is left empty. nullopt like preview_map.
    [[nodiscard]] virtual std::optional<MapPreview> preview_network(
        const std::function<void(sim::transport::Network&)>& /*change*/, render::Rect /*clip*/) {
        return std::nullopt;
    }
    // SP.4 remake extra (docs/design/super-project.md 4): the super-project dialog also picks its line through a cell
    // of the main map (Optionen PROJEKT AUF KARTE, off by default and in test fakes).
    [[nodiscard]] virtual bool super_project_map() { return false; }
    // Remake extra sp_build_over (super-projects.md 12): the super-project dialog buys out the buildings on its line
    // (Optionen PROJEKT ÜBERBAUEN, off by default and in test fakes; rule-changing).
    [[nodiscard]] virtual bool super_project_build_over() { return false; }
    // Remake extra station rails (transport.md 3.8.4d, issue #116): the station tool lays the missing straight rails
    // with the station (SPIELREGELN, off by default, in a Classic run and in test fakes).
    [[nodiscard]] virtual bool station_rails() { return false; }
    // The game state of the running game (the super-project words); null without a game. The default asks session().
    [[nodiscard]] virtual const sim::GameState* game_state();
};

enum class Step : std::uint8_t { keep, close };

// What closes a modal window besides its own buttons.
enum class CloseRule : std::uint8_t {
    escape_only,  // Esc or a right click (= Esc) only; other clicks do nothing (Bericht, ui.md 12)
    any_event,    // any key or click (banners such as window 15)
};

class GameWindow {
public:
    GameWindow() = default;
    GameWindow(const GameWindow&) = delete;
    GameWindow& operator=(const GameWindow&) = delete;
    GameWindow(GameWindow&&) = delete;
    GameWindow& operator=(GameWindow&&) = delete;
    virtual ~GameWindow() = default;

    // Draws the window (and issues what opening it does). Step::close: nothing stays open (a stub that showed a
    // message, a window handed to the remake's own implementation, a refused opening).
    virtual Step open(WindowContext& ctx) = 0;
    // An event of the window's poll: a hit id (1000 + record index, grid ids) or a key code. Esc and, for
    // CloseRule::any_event, every event are handled by the manager and do not arrive here.
    virtual Step on_event(WindowContext& ctx, std::uint16_t code);
    // The mouse wheel turned `notches` (> 0 = up) over the topmost modal window, mouse at `at` (canvas pixels). The
    // default clicks the window's scroll arrows (set_wheel_codes) once per notch; a window without them ignores it.
    virtual Step on_wheel(WindowContext& ctx, int notches, render::Point at);
    // Alt + wheel over the map (Modern, #210): the window the topmost modal window is steps the view level by `dir`
    // (+1 up, -1 down, clamped 0..15). Returns the level afterwards, nullopt when this window has no view level.
    virtual std::optional<int> on_level_wheel(WindowContext& ctx, int dir);
    // Shift + wheel (Modern, #400): the topmost modal window steps its build height by `dir` (+1 up, -1 down). Returns
    // the height afterwards, nullopt when this window has none (the wheel then goes on as before); `dir` 0 only asks.
    virtual std::optional<int> on_build_height(WindowContext& ctx, int dir);
    // Wheel selection (remake comfort, Modern only; off in the Classic canvas): a window with a selectable list
    // overrides both. When the list cannot scroll further in `dir` (-1 = up / previous, +1 = down / next),
    // the default on_wheel() calls wheel_select() instead of the arrow: it moves the selection by one entry exactly
    // like a click on that entry and returns false at the first / last entry. The default scrolls always.
    [[nodiscard]] virtual bool wheel_can_scroll(WindowContext& ctx, int dir);
    virtual bool wheel_select(WindowContext& ctx, int dir);
    // Refresh hooks of open windows (the Umsatz bar redraws once per game day, ui.md 11).
    virtual void on_day(WindowContext& ctx);
    virtual void on_hour(WindowContext& ctx);
    // The map view was drawn again under a non-modal window (it covered the window's pixels): draw it anew.
    virtual void on_map_redrawn(WindowContext& ctx);
    // Only `part` of the map view was drawn again (a tool's build, canvas pixels): a non-modal window it reaches draws
    // itself anew. The default does nothing; windows that a tool window may cover must not repaint here.
    virtual void on_map_part_redrawn(WindowContext& ctx, render::Rect part);
    // The window's opener was triggered again while the window is open (UMSATZ steps its stage, ui.md 11).
    // Step::close closes it. Only non-modal windows get this.
    virtual Step retrigger(WindowContext& ctx);
    // The window above this one closed (a child such as the text input): its area is restored, redraw changed content.
    // Step::close closes this window too.
    virtual Step on_resume(WindowContext& ctx);
    // The map screen was drawn as a whole (panels included): a window on the panels draws itself again.
    virtual void on_screen_redraw(WindowContext& ctx);
    // Called before every poll of the topmost modal window (map tools follow the mouse without an event, ui.md 16.3).
    virtual void on_poll(WindowContext& ctx);
    // Restores what open() drew. Default: closes the A4.FMT windows drawn with draw_fmt in reverse order.
    virtual void close(WindowContext& ctx);

    [[nodiscard]] virtual bool modal() const noexcept { return true; }
    [[nodiscard]] virtual CloseRule close_rule() const noexcept { return CloseRule::escape_only; }
    // The window edits text and wants Esc itself (cancels the edit) instead of being closed by the manager; Esc then
    // arrives in on_event as ui::event::escape and the window returns Step::close when it is done.
    [[nodiscard]] virtual bool captures_escape() const noexcept { return false; }
    // Modern only (Classic keeps the original's Enter = a click at the mouse position): the event code an Enter that
    // hits no box confirms with (a dialog's OK / YES); 0 = Enter does nothing special.
    [[nodiscard]] virtual std::uint16_t enter_confirm_code() const noexcept { return 0; }
    // Poll mode: true = report on press (dialogs), false = report while held (map tools, ui.md 16.1).
    [[nodiscard]] virtual bool report_on_press() const noexcept { return true; }
    // Better menus (#114): the left menu's cells are polled together with this window's own boxes, and a click on one
    // closes the window and acts on the menu. Only a window that stands clear of the menu (beside it) may say so.
    [[nodiscard]] virtual bool passes_menu_clicks() const noexcept { return false; }
    // A map tool keeps the right panel alive (ui.md 16.1 step 5): its poll adds the panels' boxes and the vehicle
    // numbers, and an accepted event (WindowContext::tool_panel_accepts) is run through panel_event().
    [[nodiscard]] virtual bool passes_panel_events() const noexcept { return false; }
    // This non-modal window lies on the right panel (the vehicle numbers); a tool polls its boxes too.
    [[nodiscard]] virtual bool on_right_panel() const noexcept { return false; }
    // A right-panel event that the tool lets through: the default runs it (ctx.tool_panel_event); a tool redraws its
    // marks around it.
    virtual void panel_event(WindowContext& ctx, std::uint16_t code);
    // The window leaves the map view less room while it is open (ui.md 12-14).
    [[nodiscard]] virtual bool shrinks_map_view() const noexcept { return false; }
    // Rows the window takes off the bottom of the map view (6a1a:4B24 = 448 - rows; the Umsatz bar: 32 / 96 / 144 by
    // stage, 3df6:1ef0). 0 = the view keeps its height.
    [[nodiscard]] virtual std::int32_t map_view_cut() const noexcept { return 0; }
    // The map windows' layout changed under a non-modal window (dual view off, a satellite stage): it draws itself
    // again where it may have been covered.
    virtual void on_layout_changed(WindowContext& /*ctx*/) {}
    // The right panel of map window `window` (0, or 1 in the dual view) was drawn again (3df6:034e): a window on that
    // panel draws its part again.
    virtual void on_panel_redraw(WindowContext& /*ctx*/, int /*window*/) {}
    // Modern split views (#187): the view the mouse picks in changed (WindowContext::map_viewport() is another one).
    virtual void on_pick_view_changed(WindowContext& /*ctx*/) {}
    // The window works on the map under the mouse (a map tool): the picked view may change while it is open.
    [[nodiscard]] virtual bool follows_pick_view() const noexcept { return false; }

    // Hit tables for the window's poll, with the offset of the original's event call (ui.md 2.4). Non-modal windows
    // must keep the offset at (0, 0): their tables are polled together with the map screen's absolute tables.
    [[nodiscard]] const std::vector<ui::HitTable>& hit_tables() const noexcept { return tables_; }
    [[nodiscard]] render::Point hit_offset() const noexcept { return offset_; }
    // The canvas rectangles of the windows drawn with draw_fmt and still open (#355: the overlay legend keeps clear).
    [[nodiscard]] virtual std::vector<render::Rect> drawn_rects() const;

protected:
    // Draws A4.FMT window `id` at `at` with its background saved, its hit boxes relative to hit_offset() (so they
    // match the poll), appends them as a hit table and remembers the window for close(). `hit_base`: index of the
    // first box (ids 1000 + hit_base + i; window 78 continues window 79's numbering, ui.md 13).
    ui::DrawnWindow draw_fmt(WindowContext& ctx, std::uint32_t id, render::Point at, std::int32_t hit_base = 0);
    // The same for a window built in memory (the remake's own tool windows): drawn like an A4.FMT window, its
    // background saved under window.id; `hit_base` as above (a second window of a tool keeps its own ids).
    ui::DrawnWindow draw_fmt(WindowContext& ctx, const formats::FmtWindow& window, render::Point at,
                             std::int32_t hit_base = 0);
    // Closes the windows of draw_fmt in reverse order of drawing and clears the hit tables.
    void close_fmt_windows(WindowContext& ctx);
    void set_hit_offset(render::Point offset) noexcept { offset_ = offset; }
    void add_hit_table(ui::HitTable table) { tables_.push_back(std::move(table)); }
    // Replaces all hit tables by `table` (a window whose boxes change while it is open, e.g. a scrolled list).
    void set_hit_table(ui::HitTable table) {
        tables_.clear();
        tables_.push_back(std::move(table));
    }
    // The hit ids of the window's scroll arrows (up, down): the default on_wheel() sends them to on_event().
    void set_wheel_codes(std::uint16_t up, std::uint16_t down) noexcept { wheel_codes_ = {{up, down}}; }

private:
    struct Drawn {
        std::uint32_t id = 0;
        render::Point at{};
        render::Rect rect{};
    };
    std::vector<Drawn> drawn_;
    std::vector<ui::HitTable> tables_;
    render::Point offset_{};
    std::optional<std::array<std::uint16_t, 2>> wheel_codes_;
};

}  // namespace oa4::app
