#pragma once
// Where the game keeps player data (ADR 0012) and the player's settings. Per-user folder: Windows %APPDATA%\OpenA4,
// Linux $XDG_DATA_HOME/OpenA4 (default ~/.local/share/OpenA4); portable mode (marker file `portable.txt` next to the
// executable): everything in <exe dir>/userdata. Inside: saves/SAV01..SAV10, logs/, crash/, mods/ (mod packages,
// docs/design/mod-api.md 8.1), data/ (the imported original game, docs/installer.md; default for --data),
// openA4.json.
//
// Settings: the vanilla options of the original's System > Optionen dialog (messages, 12/24-hour clock, day and
// night, SYMBOLLEISTE; first defaults from the edition's DIP.DAT, economy.md 13.1, which the remake never writes), the
// menu language, the game speed (Spieltakt) and the remake extras of ADR 0008 (all off = vanilla). Stored in
// openA4.json.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "oa4/app/audio/music_source.hpp"
#include "oa4/app/display_settings.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/content/image_export.hpp"
#include "oa4/render/display_effects.hpp"
#include "oa4/sim/rules.hpp"

namespace oa4::app {

inline constexpr unsigned kSaveSlots = 10;  // the original's SAV01..SAV10 (Classic shows only these)
// Modern (#263): the paged list offers more slots; SAV11.. are folders the original never reads. Autosaves (#260)
// rotate through their own folders AUTO01..AUTO03 and the quick save has QUICK, so none of them can overwrite a
// player's slot.
inline constexpr unsigned kModernSaveSlots = 40;
inline constexpr unsigned kAutosaveSlots = 3;
inline constexpr std::string_view kPortableMarker = "portable.txt";

struct UserDirs {
    std::filesystem::path root;
    std::filesystem::path saves;
    std::filesystem::path logs;
    std::filesystem::path crash;
    std::filesystem::path mods;
    std::filesystem::path languages;  // language packs (language_pack.hpp), created with the others
    std::filesystem::path data;       // imported game data (created by the importer, not by ensure_user_dirs)
    bool portable = false;

    [[nodiscard]] std::filesystem::path config_file() const { return root / "openA4.json"; }
    // Slot folder SAV01..SAV10 (slot 1..10; Modern up to kModernSaveSlots).
    [[nodiscard]] std::filesystem::path slot_folder(unsigned slot) const;
    // AUTO01..AUTO03 (n = 1..kAutosaveSlots) and QUICK: the Modern saves outside the player's slots.
    [[nodiscard]] std::filesystem::path autosave_folder(unsigned n) const;
    [[nodiscard]] std::filesystem::path quick_folder() const;
    // Recorded games to watch (#266): one folder per game, written by the Modern run (app/replay.hpp).
    [[nodiscard]] std::filesystem::path replays_folder() const { return root / "replays"; }
};

// `override_dir` (command line) wins; then portable mode; then the per-user folder of the platform. Nothing is created.
[[nodiscard]] UserDirs resolve_user_dirs(const std::filesystem::path& override_dir,
                                         const std::filesystem::path& exe_dir);
[[nodiscard]] UserDirs user_dirs_at(const std::filesystem::path& root, bool portable = false);
// Creates root, saves, logs, crash and mods. Returns false and sets `error` (folder and reason) on failure.
bool ensure_user_dirs(const UserDirs& dirs, std::string* error);

// What the mouse wheel does on the map screen (Optionen: MAUSRAD). Zoom is off in the Classic canvas.
enum class WheelMode : std::uint8_t { zoom, scroll };

// Remake extras (ADR 0007/0008): all off = the original's behaviour (the wheel mode only matters outside Classic).
struct Extras {
    bool classic_canvas = false;  // the map screen in the fixed 640x480 canvas instead of the monitor's ratio
    bool smooth_scrolling = false;
    bool edge_scrolling = false;
    WheelMode wheel = WheelMode::zoom;
    // Highest magnification the wheel zooms to beyond full size (1 = none, 2 or 3 = 2x / 3x; render/magnify.hpp).
    // Not in the Optionen window yet: openA4.json "extras": {"magnify": n}.
    int max_magnify = 3;
    bool drag_scrolling = false;
    // Rule-changing extra (transport.md 3.8.5g): with Shift held the building tools may replace buildings the player
    // does not own. A game in which it was used is marked remake-only.
    bool build_over = false;
    // Rule-changing extra (super-projects.md 12, issue #33): a Super Project buys out and removes the buildings on its
    // line that build over may replace (at ACCEPT, price in the dialog's total). A game in which it was used is marked
    // remake-only.
    bool sp_build_over = false;
    // P3: a slope opens a road / track end that has no side toward it (transport.md 3.8.3a; the end drags are booked).
    bool auto_connect = false;
    // Station rails (transport.md 3.8.4d, issue #116): a train station placed where its five straight rails are missing
    // lays them first, with the rail tool's rules and price, as one change. Off = the original.
    bool station_rails = false;
    // Reserve buildings (transport.md 3.8.5i, issue #230): a building tool clicked with Alt held puts a ghost of the
    // building on own land instead of building it (free; blocks material piles and the other building tools there). A
    // game in which a reservation was made is marked remake-only. Off = the original.
    bool reserve_buildings = false;
    // P2 ghost preview (docs/design/ghost-preview.md): the tools show the object semi-transparent at the cursor (red
    // when refused, with the reason) and highlight what a removal takes away. Display only. On by default; a Classic
    // run (the vanilla reference, chosen per launch) turns it off.
    bool ghost_preview = true;
    // SP.4 (docs/design/super-project.md 4): the super-project dialog also picks its line through a cell of the main
    // map (and R turns the direction). Same rules and command as the dialog's reduced map; off by default (ADR 0008).
    bool project_map = false;
    // Comfort option (owner request 2026-12-06), like the ghost preview on by default, off in a Classic run: a message
    // box closes on the first click, also while its voice plays (ui.md 3). (The full edge hit areas of the System
    // button and the left strips, ui.md 1, are no option since #99: always on outside Classic.)
    bool one_click_messages = true;
    // Comfort option (issue #34), same default rule: a right click (or Esc) on the map screen closes the open left
    // sub-menu, the last opened first; the original keeps it open until its own button is clicked (ui.md 9).
    bool right_click_closes_menu = true;
    // Better menus (issue #114, Modern only): tool windows open beside the open left menu instead of over it, and the
    // menu stays clickable while a tool window is open (a click on another entry switches at once). Same default rules.
    bool better_menus = true;
    // Accessibility (#267, Modern only, off by default and off in a Classic run): after a message or news item has been
    // read the game stays paused until a click (the log still has it), and the remake's overlays use colours that stay
    // apart for colour-blind players. The original's pictures are never recoloured.
    bool auto_pause_messages = false;
    bool colour_blind = false;
    // Larger text (#286, Modern only, off by default): a dialog that fits twice as big on the canvas is shown
    // enlarged by two (render/dialog_zoom.hpp); the canvas, the layout and the windows themselves stay as they are.
    bool larger_text = false;
    // Pictures (issue #125, Modern only): the file format of the right panel's BMP button (Optionen BILDFORMAT; the
    // button shows it), and BESSERE BILDER: the button writes the whole map in true colour instead of the screen.
    // Classic keeps the original's 8-bit BMP of the screen whatever is stored. Off by default.
    content::ImageFormat picture_format = content::ImageFormat::bmp;
    bool better_pictures = false;
    friend bool operator==(const Extras&, const Extras&) = default;
};

// Optionen BILDER (issue #181): the four buttons of the picture row are the modes of the BMP button. BMP (CLASSIC) is
// the original's 8-bit screen BMP (better_pictures off, format bmp); BMP, PNG and JPG are the whole-map pictures of
// #125 in that format (better_pictures on). The values are the button positions. Stored as the two keys better_pictures
// and picture_format, which older versions wrote; a stored "better_pictures": false forces the format back to bmp.
enum class PictureMode : std::uint8_t { classic_bmp, bmp, png, jpg };
inline constexpr int kPictureModes = 4;
[[nodiscard]] PictureMode picture_mode(const Extras& e) noexcept;
void set_picture_mode(Extras& e, PictureMode mode) noexcept;

// --classic (and the title menu's KLASSISCH): the Classic canvas for one run, with the presets that choosing it
// in Optionen brings (all remake display and comfort extras that default to on are off).
void apply_classic_run(Extras& e) noexcept;
// Before the settings of a Classic run are written (a stored Classic choice is dropped on load): the fields
// apply_classic_run sets get their stored values back, so the next plain start is the remake again; the run's other
// changes are kept.
void keep_stored_classic_choice(Extras& to_store, const Extras& stored) noexcept;

inline constexpr int kSpeedMax = 80;
inline constexpr int kDefaultSpeed = 80;  // the original starts at 80 (static DS:0x0FAA, #208)

// The player's mod selection (M8.11, design 8.2 / D3 (c)): which installed mods are on, in which order, and the
// default values of their settings for the next new game. Same variant as scripting::SettingValue.
using ModSettingValue = std::variant<bool, std::int64_t, std::string>;
struct ModChoices {
    // The enabled mods in load-order preference; nullopt = nothing chosen yet, every installed mod is on.
    std::optional<std::vector<std::string>> enabled;
    // Per mod id and setting id: the default for a new game (a setting not listed keeps the manifest's default).
    std::map<std::string, std::map<std::string, ModSettingValue>> defaults;
    friend bool operator==(const ModChoices&, const ModChoices&) = default;
};

// What the player chose on the Patches page (openA4.json "fixes_profile"): "all" keeps every fix on, also those added
// by later versions; "none" every fix off; "custom" uses the per-key values, a missing key is off.
// Optionen AUTOSAVE (#260, Modern only): a save into the rotating autosave slots at the start of every game month or of
// every quarter (January, April, July, October).
enum class AutosaveMode : std::uint8_t { off, monthly, quarterly };
[[nodiscard]] std::string_view autosave_mode_name(AutosaveMode mode) noexcept;

enum class FixesProfile : std::uint8_t { custom, all, none };

[[nodiscard]] std::string_view fixes_profile_name(FixesProfile p) noexcept;

// Applies the profile to the fix switches of `rules` (all: every fix on, none: every fix off); returns how many
// switches changed and, when given, appends their ids to `changed`. custom changes nothing.
std::size_t apply_fixes_profile(sim::RuleOptions& rules, FixesProfile profile,
                                std::vector<std::string>* changed = nullptr);

struct Settings {
    std::optional<Language> language;  // menu language; unset = the edition's language
    bool messages = true;              // DS:0x0EE0
    bool hour12 = false;               // DS:0x0EE8 = 12
    bool day_night = true;             // DS:0x0EEC
    // SYMBOLLEISTE (DS:0x0EE4, DIP.DAT word 0x08, default AUS): EIN replaces both left panels by the icon strip
    // MENUQK, whose cells start the tools directly (ui.md 9).
    bool quick_menu = false;
    int speed = kDefaultSpeed;  // Spieltakt 0..80
    bool fullscreen = false;    // borderless desktop fullscreen, or the display mode `resolution` (F11, Optionen)
    // Optionen's graphics rows (issue #180, ADR 0007): FORMAT = the map screen canvas's shape (the Classic canvas keeps
    // 640x480), AUFLÖSUNG = the window size or the fullscreen display mode; {} = AUTO.
    DisplayFormat display_format = DisplayFormat::automatic;
    render::Size resolution{};
    int editor_ui_scale = 0;  // map editor panels in percent (75..250); 0 = automatic (display content scale)
    std::string editor_dosbox_drive_c{};  // map editor "Copy to DOSBox" target (a DOSBox drive C folder, UTF-8)
    bool editor_expert = false;           // map editor expert mode (#71); off = the simple mode for players
    int zoom = 0;  // whole-number zoom of the map screen canvas; 0 = automatic (render::auto_zoom)
    // Display effects (#406, openA4.json "display_effect", "display_effect_strength", "display_scanlines",
    // "display_mask", "display_curvature", "display_vignette", "display_glow", "display_soft_edge",
    // "display_effect_budget_ms"): off by default, no entry in
    // the options menu; the start parameters (--crt, --shader ...) replace them, and a Classic run ignores them.
    render::EffectSpec display_effect{};
    Extras extras{};
    ModChoices mods{};  // System > Mods
    // The player's own keys (#212, openA4.json "keys": action id -> chord text, only what differs from the table in
    // keymap.hpp). Not used in a Classic run.
    std::map<std::string, std::string> key_overrides{};
    sim::RuleOptions rules{};  // bug fixes and tweaks chosen for the next new game (all off = original rules)
    FixesProfile fixes_profile = FixesProfile::custom;  // the Patches page choice behind rules' fix switches
    // Sound (package G12, ui.md 18), remake section of the Optionen window: 0..100, 0 = off (effects 0 is the
    // original's digital sound off, DS:0x255E). Music plays the imported CD tracks (audio/trackNN.flac).
    int music_volume = 100;
    int effects_volume = 100;
    // The news animations RE_<n>.FLC (DS:0x255F, on unless the original is started with /NV): Optionen
    // NEWS-CLIPS / NEWS ANIMATIONS, openA4.json "news_videos". On by default like the original; the Classic
    // canvas leaves it alone (the vanilla original plays them).
    bool news_videos = true;
    // The CD's MUX videos (intro, entering a city, other NETMUX clips): Optionen VIDEOS. On = the original; Classic
    // plays them whatever is stored.
    bool mux_videos = true;
    // Host setting (#178, openA4.json "mouse_confine"): the mouse pointer stays inside the game window (borderless and
    // windowed; released on focus loss, during system dialogs and while Ctrl+Alt is held). No game rule; Classic too.
    bool mouse_confine = false;
    // Host setting (#448, openA4.json "mute"): no sound device is opened at all (the dummy audio driver).
    bool mute = false;
    // Modern (#260, openA4.json "autosave": "off" | "monthly" | "quarterly"); the Classic run never autosaves.
    AutosaveMode autosave = AutosaveMode::off;
    // Modern (#269, openA4.json "language_pack"): the code of a translation file `languages/<code>.txt` of the remake's
    // own texts; empty = none. Not used in a Classic run.
    std::string language_pack;
    // Modern (#288, openA4.json "record_replays"): every game is recorded as a replay (app/replay.hpp). Off = nothing
    // is recorded and no replay folder is written; replays that exist stay watchable. Classic never records.
    bool record_replays = true;
    // Optionen MUSIK-QUELLE (#289, openA4.json "music_source": "auto" | "cd" | "adlib" | "mod"): where the music comes
    // from when several sources exist. A choice that is not available (no CD tracks, no mod music) plays like auto.
    audio::MusicSource music_source = audio::MusicSource::automatic;
    friend bool operator==(const Settings&, const Settings&) = default;
};

// The graphics part of `s` (Optionen, issue #180) and its replacement.
[[nodiscard]] inline DisplaySettings display_of(const Settings& s) noexcept {
    return {.fullscreen = s.fullscreen, .format = s.display_format, .resolution = s.resolution};
}
inline void set_display(Settings& s, const DisplaySettings& d) noexcept {
    s.fullscreen = d.fullscreen;
    s.display_format = d.format;
    s.resolution = d.resolution;
}

// The vanilla options stored in DIP.DAT (economy.md 13.1): word 0x04 messages, 0x08 SYMBOLLEISTE, 0x0C clock 12/24,
// 0x0E day/night.
struct DipOptions {
    bool messages = true;
    bool quick_menu = false;
    bool hour12 = false;
    bool day_night = true;
};
// nullopt (logged) when the file is missing or shorter than 16 bytes (the original then uses its defaults).
[[nodiscard]] std::optional<DipOptions> read_dip_dat(const std::filesystem::path& file);

// The whole Classic run (#87, "Classic is always identical to the original"): the extras above, plus vanilla rules
// (no fixes, no tweaks, no rule-changing extras, the fixes profile ignored) and no mods. Nothing of it is stored: the
// second function gives the file's rules, fixes profile, mods and the fields above their stored values back before the
// settings are written.
void apply_classic_run(Settings& s);
void keep_stored_classic_choice(Settings& to_store, const Settings& stored);

// Reads openA4.json; a missing file gives the defaults (found = false), a malformed one the defaults with a warning.
[[nodiscard]] Settings load_settings(const std::filesystem::path& file, bool& found);
bool save_settings(const std::filesystem::path& file, const Settings& settings, std::string* error);
// --reset-settings: copies `file` to "<file name>.bak-<local time yyyymmdd-hhmmss>" next to it ("-2", "-3" ... when
// that name exists) and removes it, so the next load gives the default settings and bindings. Returns the backup's path
// (empty and logged when there is no file or it cannot be copied; then the file is left as it is). `stamp` replaces the
// time (tests; empty = now).
[[nodiscard]] std::filesystem::path backup_and_reset_settings(const std::filesystem::path& file,
                                                              std::string_view stamp = {});

}  // namespace oa4::app
