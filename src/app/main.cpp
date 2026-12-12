// openA4: the game. Loads the player's own data (--data, default: the imported game in the player data folder), then
// runs the title screen, System menu and map screen of oa4::app::GameApp in an SDL window (oa4::platform). Without
// imported data it first shows the import screen (import_screen.cpp, ADR 0018); --import <source> imports without a
// window. Headless mode (dummy video/audio, software renderer) for smoke tests: openA4 --headless --data <folder>
// --new-game 1 --frames N. `--editor [folder]` starts the map editor (oa4::editor_ui) instead; without data it draws
// with built-in preview graphics.
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "assets.hpp"
#include "data_set.hpp"
#include "game_ui.hpp"
#include "import_screen.hpp"
#include "oa4/app/app_icon.hpp"
#include "oa4/app/bench_report.hpp"
#include "oa4/app/classic_restart.hpp"
#include "oa4/app/cursor_policy.hpp"
#include "oa4/app/display_fit.hpp"
#include "oa4/app/first_run.hpp"
#include "oa4/app/game_app.hpp"
#include "oa4/app/game_art.hpp"
#include "oa4/app/game_data.hpp"
#include "oa4/app/game_input.hpp"
#include "oa4/app/game_script.hpp"
#include "oa4/app/hd_layers.hpp"
#include "oa4/app/keymap.hpp"
#include "oa4/app/mod_effect.hpp"
#include "oa4/app/mouse_confine.hpp"
#include "oa4/app/pointer_input.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/app/windows/map_panel.hpp"
#include "oa4/content/edition.hpp"
#include "oa4/content/importer.hpp"
#include "oa4/content/vfs.hpp"
#include "oa4/core/crash.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/version.hpp"
#include "oa4/editor/autosave.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/editor_ui/run.hpp"
#include "oa4/editor_ui/ui_scale.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/mods/display_preset.hpp"
#include "oa4/mods/mod_maps.hpp"
#include "oa4/mods/mod_setup.hpp"
#include "oa4/platform/audio.hpp"
#include "oa4/platform/events.hpp"
#include "oa4/platform/frame_pacer.hpp"
#include "oa4/platform/platform.hpp"
#include "oa4/platform/restart.hpp"
#include "oa4/platform/window.hpp"
#include "oa4/render/display_effects.hpp"
#include "oa4/render/edge_fill.hpp"
#include "oa4/render/focus_view.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/render/pointer_overlay.hpp"
#include "oa4/render/scaling.hpp"
#include "oa4/ui/tile_picture.hpp"
#include "oa4/world/exe_tables.hpp"
#include "src/audio/platform_sink.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {

namespace fs = std::filesystem;
using oa4::render::Point;

constexpr int kExitOk = 0;
constexpr int kExitError = 1;
constexpr int kExitUsage = 2;
constexpr int kExitSource = 3;                     // --import: a source is not recognised, incomplete or modified
constexpr std::int64_t kHeadlessFrameUs = 16'667;  // fixed step: headless runs are reproducible

// The window icon (issue #153). Windows: none here, SDL's window class takes the executable's icon resource. A broken
// embedded PNG costs only the icon, not the start.
oa4::render::Rgba32Image window_icon() {
#ifdef _WIN32
    return {};
#else
    try {
        return oa4::app::app_icon();
    } catch (const std::exception& e) {
        OA4_LOG_WARN("app", "no window icon: {}", e.what());
        return {};
    }
#endif
}

void print(std::FILE* stream, std::string_view text) {
    static_cast<void>(std::fwrite(text.data(), 1, text.size(), stream));
}

void print_usage(std::FILE* stream) {
    print(
        stream,
        "usage: openA4 [--data <folder>] [options]\n"
        "       openA4 --import <source> [--import <source> ...] [--data <folder>] [--no-audio]\n"
        "       openA4 --editor [folder] [--data <folder>] [options]\n"
        "       openA4 --version | --help\n"
        "\n"
        "The game on your own original data: title screen, System menu (Neues Spiel, Spiel laden/sichern, Optionen,\n"
        "Spieltakt, Pause, Beenden, Extras), map screen with the simulation, bank and balance-sheet windows.\n"
        "Mouse and keys like the original (right click = Esc, Right Shift + arrows scroll, Alt-1..9 / Alt-S);\n"
        "Modern: F1 or H lists every key (in-game help); Ctrl+F1 diagnostics overlay, F11 fullscreen. In a map\n"
        "tool (not Classic): R / Shift+R variant, E / Q level up / down, Ctrl held = remove, Shift held = build\n"
        "over (when that extra is on).\n"
        "\n"
        "options:\n"
        "  --data <folder>     imported data folder (<folder>/editions/<id>/files) or your game folder (with the\n"
        "                      maps MAP01..MAP10 below it and the unpatched _.EXE or the a4patch backup _.EXE.orig).\n"
        "                      Default: <user dir>/data; when it holds no imported game, the game first offers to\n"
        "                      import your own copy (CD drive, CD image or game folder)\n"
        "  --import <source>   import your own copy (CD image, CD drive or game folder; repeatable) into the data\n"
        "                      folder without a window, print the result as JSON and exit (exit codes 0 ok, 1 error,\n"
        "                      2 usage, 3 source not recognised/incomplete/modified; docs/installer.md)\n"
        "  --no-audio          with --import: do not convert the CD music to FLAC\n"
        "  --user-dir <dir>    player data folder (saves, settings, logs; default %APPDATA%\\OpenA4 or\n"
        "                      ~/.local/share/OpenA4, or <exe dir>/userdata with a portable.txt next to the exe)\n"
        "  --new-game <map>    start a new game at once: map number 1..10 or a part of its name\n"
        "  --load <slot>       load save slot 1..10 at once\n"
        "  --replay <folder>   watch a recorded game at once (Modern; a folder below <user dir>/replays, written\n"
        "                      by the game itself); the player's input is locked while it plays\n"
        "  --replay-at <date>  with --replay: jump to the game date first, YYYY-MM-DD (e.g. 0003-07-01)\n"
        "  --speed <0..80>     game speed (Spieltakt) for this run\n"
        "  --save-slot <slot>  after --frames: save into slot 1..10 (smoke tests)\n"
        "  --shot <file.png>   write the last frame's canvas to a PNG (game data: keep it out of git); with\n"
        "                      --editor the editor's map picture\n"
        "  --window-shot <png> the last frame as the window shows it (canvas scaled, title edge fill in the bars);\n"
        "                      with --editor the whole editor window with its panels (needs --frames)\n"
        "  --game-script <f>   headless: play a script of key / click / drag / wheel / expect steps through the\n"
        "                      real input path and exit 1 at the first failing step (docs/building.md, #252)\n"
        "  --press <name>      one frame before the end of --frames, act as if a button was clicked (screenshots):\n"
        "                      system, sales, report, subsidiaries, growth, stocks, bank, trains, build, project,\n"
        "                      options, bugfixes, tweaks, mods, info, speed, pause, new_game, load, save (the\n"
        "                      System menu's list windows, on the title or in a game), dual (split view on),\n"
        "                      triple (Modern: three map views where they fit, #187), overlay / overlay2 .. overlay5\n"
        "                      (Modern: the map overlay button pressed 1..5 times, #261), help (the key help of\n"
        "                      Modern), keys (its keybindings window), log (the message log of Modern, #262),\n"
        "                      vehicles / stations / history (the lists and graphs of Modern, #264), replays (the\n"
        "                      list of recorded games, #266), or a window\n"
        "                      of the window registry by name\n"
        "                      (src/app/src/windows/registry.cpp, e.g. tool_rail)\n"
        "  --frames <n>        exit after n frames\n"
        "  --bench-frames <n>  run n frames (like --frames) and print the time per frame: average, 95th percentile\n"
        "                      and maximum of simulation, map drawing, UI, palette conversion and present\n"
        "                      (without vsync, so present is the work and not the wait)\n"
        "  --bench-json <file> with --bench-frames: also write the times as JSON (schema 1, docs/performance.md); the\n"
        "                      window is hidden and the GPU is waited for every frame, so draw is the real GPU cost\n"
        "  --bench-scenario <s>  with --bench-frames: static (default), scroll (the map view pans back and forth),\n"
        "                      palette (the screen palette fades between 60 and 100 %, like a day/night change) or "
        "both;\n"
        "                      so CPU and GPU paths (--gpu-palette, --gpu-hd) are compared on moving pictures too "
        "(#463)\n"
        "  --zoom <n>          whole-number zoom of the map screen canvas for this run (1..16)\n"
        "  --fps <n>           frame rate limit (default 60, 0 = vsync only)\n"
        "  --window <w>x<h>    window size in points (default: automatic)\n"
        "  --fullscreen        borderless fullscreen\n"
        "  --classic           the map screen in the fixed Classic 640x480 canvas (this run; the title menu's\n"
        "                      KLASSISCH / CLASSIC starts the game again this way)\n"
        "  --no-intro          do not play the intro videos (this run)\n"
        "  --skip-registration skip the registration form (ACCRED) after the first intro video list, also in Classic\n"
        "  --reset-settings    start with the default settings and key bindings: the current openA4.json is first\n"
        "                      copied to openA4.json.bak-<yyyymmdd-hhmmss> next to it (path in the log), then removed\n"
        "  --no-videos         do not play the CD's videos (intro, win/lose); Esc skips a list, Space a video\n"
        "  --no-news-anims     news show only the newspaper, no RE_*.FLC animation (the original's /NV, this run)\n"
        "  --crt               display effect (Modern, GPU renderer): scanlines, colour stripes, vignette (#406)\n"
        "  --shader <preset>   display effect preset: off, scanlines-light, scanlines, glow-cheap, glow, soft-edge, "
        "crt-cheap, crt,\n"
        "                      crt-curved, or <mod>:<preset> (a preset file of an enabled mod)\n"
        "  --scanlines <0..100> --crt-mask <0..100> --curvature <0..100> --vignette <0..100> --glow <0..100> "
        "--soft-edge <0..100>\n"
        "                      strength of one part in percent (each switches that part on; after the preset)\n"
        "  --effect-strength <0..100>  master strength of the preset (default 100)\n"
        "  --effect-budget-ms <n>      frame-time budget of the effect watchdog, 0 = off (default 40): slower frames\n"
        "                      switch the effect to its cheap preset, then off, and log it\n"
        "                      Effects are off by default and only set here or in openA4.json (display_effect ...),\n"
        "                      never in the options menu; a Classic run uses only these start parameters\n"
        "  --renderer <r>      auto (default), gpu (SDL GPU driver, needed for effects), compatible, software\n"
        "  --gpu-palette <on|off>  GPU renderer: palette lookup in a shader (default on), off = CPU conversion (#25)\n"
        "  --gpu-hd <on|off>       GPU renderer: HD map recolouring and layers in shaders (default off), off = CPU "
        "(#454)\n"
        "  --gpu-shot <png>    hidden window, GPU renderer: write the last frame as the GPU drew it (needs --frames;\n"
        "                      frames advance the game by a fixed 1/60 s)\n"
        "  --mute              no sound device is opened (dummy audio driver); also the setting \"mute\" in "
        "openA4.json\n"
        "                      and the environment variable OA4_MUTE=1. Always on with --headless, --game-script,\n"
        "                      --editor-script, --shot, --window-shot, --gpu-shot, --frames, --press and "
        "--bench-frames\n"
        "  --headless          dummy video/audio drivers and software rendering (CI, no display); frames advance\n"
        "                      the game by a fixed 1/60 s\n"
        "  --log-level <spec>  log levels, e.g. \"info,app=debug,sim=trace\"\n"
        "  --log-file <path>   log file (default: <user dir>/logs/openA4.log, none in headless mode)\n"
        "  --crash-dir <dir>   folder for crash reports (default: <user dir>/crash)\n"
        "\n"
        "map editor:\n"
        "  --editor [folder]   open the map editor (also: title menu, Extras) on a MAPnn/SAVnn folder or a new\n"
        "                      blank map; original maps open read-only (save changes with Save as). Without --data\n"
        "                      the map is drawn with built-in preview graphics\n"
        "  --save-as <folder>  editor: after --frames, save the map into this folder (smoke tests)\n"
        "  --ui-scale <p>      editor: panel scale of this run, auto or 75..250 percent (not stored)\n"
        "  --editor-mode <m>   editor: simple or expert mode for this run (not stored)\n"
        "  --editor-script <f> editor: run a script of editor steps (JSON lines, docs/building.md); with --headless\n"
        "                      the run ends when the script does (--frames is an upper limit)\n");
}

struct Options {
    fs::path data;
    std::vector<fs::path> import_sources;  // --import: unattended import, then exit
    bool no_audio = false;
    bool no_videos = false;          // --no-videos: neither the intro nor the win/lose videos
    bool skip_registration = false;  // --skip-registration
    bool reset_settings = false;     // --reset-settings: back up openA4.json, start with the defaults (#212)
    bool no_intro = false;  // --no-intro, or back on the title from the map editor: the intro has played already
    bool editor = false;
    fs::path editor_folder;
    fs::path save_as;
    fs::path editor_script;             // --editor-script: steps of the editor driven without a mouse (#242)
    std::optional<int> ui_scale;        // editor panel scale of this run (percent, 0 = auto); overrides the setting
    std::optional<bool> editor_expert;  // --editor-mode: expert (true) or simple mode for this run
    fs::path user_dir;
    std::string new_game;
    unsigned load_slot = 0;
    unsigned save_slot = 0;
    fs::path replay;                                        // --replay: a recorded game to watch (#266)
    std::optional<std::array<std::uint16_t, 3>> replay_at;  // --replay-at: year, month, day
    std::optional<int> speed;
    fs::path shot;
    fs::path window_shot;
    fs::path game_script;              // --game-script
    std::vector<std::uint16_t> press;  // one name may stand for several clicks (triple)
    std::string shot_view;             // --view
    std::string press_window;          // --press with a window registry name (windows/registry.hpp)
    std::uint64_t frames = 0;
    std::uint64_t bench_frames = 0;
    fs::path bench_json;         // --bench-json (#440)
    bool bench_scroll = false;   // --bench-scenario scroll / both
    bool bench_palette = false;  // --bench-scenario palette / both
    int zoom = 0;                // 0 = the setting
    std::int32_t fps = 60;
    oa4::render::Size window{};
    bool fullscreen = false;
    bool classic = false;
    bool no_news_anims = false;
    bool headless = false;
    bool mute = false;  // --mute: the dummy audio driver, no real device (#448)
    std::string log_level;
    fs::path log_file;
    fs::path crash_dir;
    oa4::render::EffectSpec effect;              // display effect start parameters (#406)
    oa4::render::DisplayEffect effect_resolved;  // what run_game decided (start parameters or openA4.json)
    bool effect_given = false;                   // any of them was on the command line: they replace openA4.json's keys
    oa4::platform::RendererChoice renderer = oa4::platform::RendererChoice::automatic;
    bool gpu_palette = true;  // --gpu-palette
    bool gpu_hd = true;       // --gpu-hd (on by default since #463: palette changes cost 14 ms instead of 58 ms)
    fs::path gpu_shot;        // --gpu-shot: hidden GPU window, the frame as the GPU drew it
};

bool take_option(std::string_view name, std::span<const std::string_view> args, std::size_t& index, std::string& value,
                 std::string& error) {
    const std::string_view arg = args[index];
    if (!arg.starts_with(name)) {
        return false;
    }
    if (arg.size() == name.size()) {
        if (index + 1 >= args.size()) {
            error = "option " + std::string{name} + " needs a value";
            return true;
        }
        value = std::string{args[++index]};
        return true;
    }
    if (arg[name.size()] == '=') {
        value = std::string{arg.substr(name.size() + 1)};
        return true;
    }
    return false;
}

template <class T>
bool parse_number(std::string_view text, T& out) {
    const auto* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, out);
    return ec == std::errc{} && ptr == end;
}

std::optional<int> parse(std::span<const std::string_view> args, Options& o) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        if (arg == "--version") {
            print(stdout, std::string{oa4::version_string()} + "\n");
            return kExitOk;
        }
        if (arg == "--help" || arg == "-h") {
            print_usage(stdout);
            return kExitOk;
        }
        std::string v;
        std::string error;
        if (arg == "--headless") {
            o.headless = true;
        } else if (arg == "--mute") {
            o.mute = true;
        } else if (arg == "--no-audio") {
            o.no_audio = true;
        } else if (arg == "--no-videos") {
            o.no_videos = true;
        } else if (arg == "--classic") {
            o.classic = true;
        } else if (arg == "--skip-registration") {
            o.skip_registration = true;
        } else if (arg == "--no-intro") {
            o.no_intro = true;
        } else if (arg == "--reset-settings") {
            o.reset_settings = true;
        } else if (arg == "--no-news-anims") {
            o.no_news_anims = true;
        } else if (arg == "--crt") {
            o.effect.preset = "crt";
            o.effect_given = true;
        } else if (arg == "--fullscreen") {
            o.fullscreen = true;
        } else if (arg == "--editor") {
            o.editor = true;
            if (i + 1 < args.size() && !args[i + 1].starts_with("--")) {
                o.editor_folder = fs::path{std::string{args[++i]}};
            }
        } else if (take_option("--editor", args, i, v, error)) {
            o.editor = true;
            o.editor_folder = fs::path{v};
        } else if (take_option("--ui-scale", args, i, v, error)) {
            if (error.empty()) {
                o.ui_scale = oa4::editor_ui::parse_ui_scale(v);
                if (!o.ui_scale) {
                    error = "--ui-scale needs auto or a percentage like 150, got '" + v + "'";
                }
            }
        } else if (take_option("--editor-mode", args, i, v, error)) {
            if (error.empty() && v != "simple" && v != "expert") {
                error = "--editor-mode needs simple or expert, got '" + v + "'";
            }
            o.editor_expert = v == "expert";
        } else if (take_option("--editor-script", args, i, v, error)) {
            o.editor_script = fs::path{v};
        } else if (take_option("--save-as", args, i, v, error)) {
            o.save_as = fs::path{v};
        } else if (take_option("--data", args, i, v, error)) {
            o.data = fs::path{v};
        } else if (take_option("--import", args, i, v, error)) {
            o.import_sources.emplace_back(v);
        } else if (take_option("--user-dir", args, i, v, error)) {
            o.user_dir = fs::path{v};
        } else if (take_option("--new-game", args, i, v, error)) {
            o.new_game = v;
        } else if (take_option("--load", args, i, v, error)) {
            if (error.empty() && (!parse_number(v, o.load_slot) || o.load_slot < 1 || o.load_slot > 10)) {
                error = "--load needs a slot 1..10, got '" + v + "'";
            }
        } else if (take_option("--replay", args, i, v, error)) {
            o.replay = fs::path{v};
        } else if (take_option("--replay-at", args, i, v, error)) {
            std::array<std::uint16_t, 3> date{};
            const auto first = v.find('-');
            const auto second = first == std::string::npos ? first : v.find('-', first + 1);
            if (error.empty() &&
                (second == std::string::npos || !parse_number(std::string_view{v}.substr(0, first), date[0]) ||
                 !parse_number(std::string_view{v}.substr(first + 1, second - first - 1), date[1]) ||
                 !parse_number(std::string_view{v}.substr(second + 1), date[2]) || date[1] < 1 || date[1] > 12 ||
                 date[2] < 1 || date[2] > 31)) {
                error = "--replay-at needs a date like 0003-07-01, got '" + v + "'";
            }
            o.replay_at = date;
        } else if (take_option("--save-slot", args, i, v, error)) {
            if (error.empty() && (!parse_number(v, o.save_slot) || o.save_slot < 1 || o.save_slot > 10)) {
                error = "--save-slot needs a slot 1..10, got '" + v + "'";
            }
        } else if (take_option("--speed", args, i, v, error)) {
            int s = 0;
            if (error.empty() && (!parse_number(v, s) || s < 0 || s > 80)) {
                error = "--speed needs a number 0..80, got '" + v + "'";
            }
            o.speed = s;
        } else if (take_option("--shot", args, i, v, error)) {
            o.shot = fs::path{v};
        } else if (take_option("--window-shot", args, i, v, error)) {
            o.window_shot = fs::path{v};
        } else if (take_option("--game-script", args, i, v, error)) {
            o.game_script = fs::path{v};
        } else if (take_option("--press", args, i, v, error)) {
            namespace c = oa4::app::code;
            namespace sm = oa4::ui::system_menu;
            constexpr std::array<std::pair<std::string_view, std::uint16_t>, 29> kNames{
                {{"system", c::system},
                 {"sales", c::sales},
                 {"report", c::report},
                 {"subsidiaries", c::subsidiaries},
                 {"growth", c::growth},
                 {"stocks", c::stocks},
                 {"bank", c::bank},
                 {"trains", c::trains},
                 {"build", c::build},
                 {"project", c::project},
                 {"options", sm::options},
                 {"info", sm::info},
                 {"speed", sm::speed},
                 {"pause", sm::pause_program},
                 {"mods", sm::mods},
                 {"bugfixes", sm::bug_fixes},
                 {"tweaks", sm::gameplay_tweaks},
                 {"bugfixes-info", c::rule_info},
                 {"new_game", sm::new_game},
                 {"load", sm::load_game},
                 {"save", sm::save_game},
                 {"dual", oa4::app::panel::dual_on},
                 {"help", c::help},
                 {"keys", c::keybindings},
                 {"log", c::message_log},
                 {"vehicles", c::vehicle_list},
                 {"stations", c::station_list},
                 {"history", c::history_graph},
                 {"replays", c::replay_list}}};
            const auto it =
                std::ranges::find(kNames, std::string_view{v}, &std::pair<std::string_view, std::uint16_t>::first);
            // overlay, overlay2 .. overlay5 (Modern, #261): the map overlay button pressed 1..5 times in a row
            if (error.empty() && v.starts_with("overlay") &&
                (v.size() == 7 || (v.size() == 8 && v[7] >= '1' && v[7] <= '5'))) {
                o.press.assign(v.size() == 7 ? 1U : static_cast<std::size_t>(v[7] - '0'), oa4::app::code::overlay);
            } else if (v == "triple") {
                o.press = {oa4::app::panel::dual_on, oa4::app::panel::split_left};  // then window 1's split button
            } else if (error.empty() && it == kNames.end() && oa4::app::find_window(v) != nullptr) {
                o.press_window = v;
            } else if (error.empty() && it == kNames.end()) {
                error = "--press: unknown button or window '" + v + "'";
            } else if (it != kNames.end()) {
                o.press = {it->second};
            }
        } else if (take_option("--shader", args, i, v, error)) {
            o.effect.preset = v;
            o.effect_given = true;
        } else if (take_option("--effect-strength", args, i, v, error)) {
            o.effect.strength_given = true;
            if (error.empty() && !parse_number(v, o.effect.strength)) {
                error = "--effect-strength needs a number 0..100, got '" + v + "'";
            }
            o.effect_given = true;
        } else if (take_option("--effect-budget-ms", args, i, v, error)) {
            int ms = 0;
            if (error.empty() && !parse_number(v, ms)) {
                error = "--effect-budget-ms needs a number 0..1000, got '" + v + "'";
            }
            o.effect.budget_ms = ms;
            o.effect_given = true;
        } else if (take_option("--scanlines", args, i, v, error) || take_option("--crt-mask", args, i, v, error) ||
                   take_option("--curvature", args, i, v, error) || take_option("--vignette", args, i, v, error) ||
                   take_option("--glow", args, i, v, error) || take_option("--soft-edge", args, i, v, error)) {
            int pct = 0;
            if (error.empty() && !parse_number(v, pct)) {
                error = std::string{arg.substr(0, arg.find('='))} + " needs a number 0..100, got '" + v + "'";
            }
            const std::string_view name = arg.substr(0, arg.find('='));
            (name == "--scanlines"   ? o.effect.scanlines
             : name == "--crt-mask"  ? o.effect.mask
             : name == "--curvature" ? o.effect.curvature
             : name == "--vignette"  ? o.effect.vignette
             : name == "--glow"      ? o.effect.glow
                                     : o.effect.soft_edge) = pct;
            o.effect_given = true;
        } else if (take_option("--renderer", args, i, v, error)) {
            using oa4::platform::RendererChoice;
            if (v == "auto") {
                o.renderer = RendererChoice::automatic;
            } else if (v == "gpu") {
                o.renderer = RendererChoice::gpu;
            } else if (v == "compatible") {
                o.renderer = RendererChoice::compatible;
            } else if (v == "software") {
                o.renderer = RendererChoice::software;
            } else if (error.empty()) {
                error = "--renderer needs auto, gpu, compatible or software, got '" + v + "'";
            }
        } else if (take_option("--gpu-palette", args, i, v, error)) {
            if (v == "on" || v == "off") {
                o.gpu_palette = v == "on";
            } else if (error.empty()) {
                error = "--gpu-palette needs on or off, got '" + v + "'";
            }
        } else if (take_option("--gpu-hd", args, i, v, error)) {
            if (v == "on" || v == "off") {
                o.gpu_hd = v == "on";
            } else if (error.empty()) {
                error = "--gpu-hd needs on or off, got '" + v + "'";
            }
        } else if (take_option("--gpu-shot", args, i, v, error)) {
            o.gpu_shot = fs::path{v};
        } else if (take_option("--view", args, i, v, error)) {
            o.shot_view = v;
        } else if (take_option("--frames", args, i, v, error)) {
            if (error.empty() && !parse_number(v, o.frames)) {
                error = "--frames needs a non-negative number, got '" + v + "'";
            }
        } else if (take_option("--bench-frames", args, i, v, error)) {
            if (error.empty() && (!parse_number(v, o.bench_frames) || o.bench_frames == 0)) {
                error = "--bench-frames needs a positive number, got '" + v + "'";
            }
        } else if (take_option("--bench-scenario", args, i, v, error)) {
            if (v == "static" || v == "scroll" || v == "palette" || v == "both") {
                o.bench_scroll = v == "scroll" || v == "both";
                o.bench_palette = v == "palette" || v == "both";
            } else if (error.empty()) {
                error = "--bench-scenario needs static, scroll, palette or both, got '" + v + "'";
            }
        } else if (take_option("--bench-json", args, i, v, error)) {
            o.bench_json = fs::path{v};
        } else if (take_option("--zoom", args, i, v, error)) {
            if (error.empty() && (!parse_number(v, o.zoom) || o.zoom < 1 || o.zoom > 16)) {
                error = "--zoom needs a number 1..16, got '" + v + "'";
            }
        } else if (take_option("--fps", args, i, v, error)) {
            if (error.empty() && (!parse_number(v, o.fps) || o.fps < 0 || o.fps > 1000)) {
                error = "--fps needs a number 0..1000, got '" + v + "'";
            }
        } else if (take_option("--window", args, i, v, error)) {
            const auto x = v.find('x');
            if (error.empty() &&
                (x == std::string::npos || !parse_number(std::string_view{v}.substr(0, x), o.window.w) ||
                 !parse_number(std::string_view{v}.substr(x + 1), o.window.h) || o.window.w < 64 || o.window.h < 64 ||
                 o.window.w > 16384 || o.window.h > 16384)) {
                error = "--window needs a size like 1280x720 (64..16384), got '" + v + "'";
            }
        } else if (take_option("--log-level", args, i, v, error)) {
            o.log_level = v;
        } else if (take_option("--log-file", args, i, v, error)) {
            o.log_file = fs::path{v};
        } else if (take_option("--crash-dir", args, i, v, error)) {
            o.crash_dir = fs::path{v};
        } else {
            error = "unknown option '" + std::string{arg} + "'";
        }
        if (!error.empty()) {
            print(stderr, "openA4: " + error + "\n");
            print_usage(stderr);
            return kExitUsage;
        }
    }
    if (o.bench_frames != 0 && o.frames == 0) {
        o.frames = o.bench_frames;
    }
    if ((o.bench_scroll || o.bench_palette) && o.bench_frames == 0) {
        print(stderr, "openA4: --bench-scenario needs --bench-frames\n");
        return kExitUsage;
    }
    if (!o.bench_json.empty() && o.bench_frames == 0) {
        print(stderr, "openA4: --bench-json needs --bench-frames\n");
        return kExitUsage;
    }
    // "<mod>:<preset>" is resolved in run_game, once the mods are known (#441).
    if (o.effect_given && !oa4::mods::looks_like_preset_ref(o.effect.preset)) {
        std::string effect_error;
        if (!oa4::render::resolve_effect(o.effect, &effect_error)) {
            print(stderr, "openA4: " + effect_error + "\n");
            return kExitUsage;
        }
    }
    if (!o.gpu_shot.empty()) {
        if (o.frames == 0 || o.headless) {
            print(stderr, "openA4: --gpu-shot needs --frames and a real (not --headless) GPU window\n");
            return kExitUsage;
        }
        if (o.renderer == oa4::platform::RendererChoice::automatic) {
            o.renderer = oa4::platform::RendererChoice::gpu;
        }
    }
    if ((!o.save_as.empty() || o.editor_expert.has_value() || !o.editor_script.empty()) && !o.editor) {
        print(stderr,
              "openA4: --save-as, --editor-mode and --editor-script are editor options (use them with --editor)\n");
        return kExitUsage;
    }
    if (o.editor && (!o.press.empty() || !o.press_window.empty())) {
        print(stderr, "openA4: --press is not supported with --editor (use --editor-mode for its modes)\n");
        return kExitUsage;
    }
    if (!o.game_script.empty() && (!o.headless || o.editor || o.frames != 0 || !o.press.empty() ||
                                   !o.press_window.empty() || o.bench_frames != 0)) {
        print(stderr,
              "openA4: --game-script needs --headless and replaces --frames, --press and --bench-frames (not with "
              "--editor)\n");
        return kExitUsage;
    }
    if (o.no_audio && o.import_sources.empty()) {
        print(stderr, "openA4: --no-audio is an --import option\n");
        return kExitUsage;
    }
    // Headless runs without --user-dir never touch the per-user folder, so they cannot find imported data there.
    if (o.data.empty() && !o.editor && o.headless && o.user_dir.empty() && o.import_sources.empty()) {
        print(stderr, "openA4: --headless needs --data <folder> or --user-dir <dir>\n");
        print_usage(stderr);
        return kExitUsage;
    }
    return std::nullopt;
}

// The executable's map view tables through the renderer.
class RendererPainter final : public oa4::app::MapPainter {
public:
    RendererPainter(const oa4::render::MapGraphics& graphics, const oa4::world::GameTables& tables)
        : graphics_(&graphics), tables_(&tables), renderer_(graphics, tables) {}
    // A copy for the worker thread of a whole-map picture (#125); the mods' sprites are in `graphics` already.
    [[nodiscard]] std::shared_ptr<const oa4::app::MapRenderKit> render_kit() const override {
        return std::make_shared<const oa4::app::MapRenderKit>(oa4::app::MapRenderKit{*graphics_, *tables_});
    }
    void draw(oa4::render::Framebuffer8& fb, const oa4::world::MapData& map,
              const oa4::render::MapViewport& view) override {
        // Half size spills one terrain row below the view (the original draws the bottom bar over it afterwards).
        const std::int32_t below = view.redraw.y + view.redraw.h;
        std::vector<std::uint8_t> kept;
        const bool spills = view.zoom == 2 && below >= 0 && below < fb.height() && view.redraw.x >= 0 &&
                            view.redraw.x + view.redraw.w <= fb.width();
        if (spills) {
            const auto row =
                fb.row(below).subspan(static_cast<std::size_t>(view.redraw.x), static_cast<std::size_t>(view.redraw.w));
            kept.assign(row.begin(), row.end());
        }
        renderer_.draw(fb, map, view, state_);
        restore(fb, kept, below, view, spills);
    }
    void draw_with(oa4::render::Framebuffer8& fb, const oa4::world::MapData& map, const oa4::render::MapViewport& view,
                   const oa4::render::MapViewState& state) override {
        renderer_.draw(fb, map, view, state);
    }
    void set_hd(oa4::render::HdCanvas* canvas, const oa4::render::HdSpriteSet* sprites) override {
        renderer_.set_hd(canvas, sprites);
    }
    [[nodiscard]] oa4::render::MapRenderer* map_renderer() noexcept override { return &renderer_; }
    [[nodiscard]] oa4::render::MapRenderer& renderer() noexcept { return renderer_; }

private:
    static void restore(oa4::render::Framebuffer8& fb, const std::vector<std::uint8_t>& kept, std::int32_t below,
                        const oa4::render::MapViewport& view, bool spills) {
        if (spills) {
            std::ranges::copy(kept, fb.row(below).begin() + view.redraw.x);
        }
    }

    const oa4::render::MapGraphics* graphics_;
    const oa4::world::GameTables* tables_;
    oa4::render::MapRenderer renderer_;
    oa4::render::MapViewState state_{};
};

// Everything loaded from the data folder.
struct LoadedData {
    explicit LoadedData(const fs::path& root)
        : set(oa4::viewer::DataSet::scan(root)),
          game(oa4::app::discover_game_data(set)),
          ui(set),
          dial(oa4::viewer::load_messages(oa4::viewer::need_file(set, "DIALH.TXT"))),
          pname(oa4::viewer::load_messages(oa4::viewer::need_file(set, "PNAME.TXT"))) {
        const oa4::formats::FileSource src(game.exe);
        exe = src.read_vector(0, static_cast<std::size_t>(src.size()));
        // Every reader below needs a build whose offsets are known (German CD, US CD, English floppy: issue #174);
        // any other file fails here with a clear message (issue #164) instead of in the first reader.
        if (!oa4::world::is_supported_exe(exe)) {
            throw oa4::app::DataError(oa4::app::unsupported_exe_message(game.exe, exe));
        }
        cursor = oa4::ui::read_cursor_from_exe(exe);
        clock_names = oa4::ui::read_clock_names_from_exe(exe);
        vehicle_texts = oa4::app::read_vehicle_texts_from_exe(exe);
        try {
            tables = oa4::world::read_exe_tables(exe, game.exe.string());
        } catch (const std::exception& e) {
            throw oa4::app::DataError(
                std::string{e.what()} +
                "\nThe game needs the unpatched executable of a supported edition (_.EXE, or the backup _.EXE.orig "
                "that the patcher leaves next to a patched one).");
        }
        graphics = oa4::render::MapGraphics::load(game.game_dir);
        painter = std::make_unique<RendererPainter>(graphics, tables);
        // The A4.FMT map pictures use the map's sprite routine (ui.md 2.10).
        tile_pictures = std::make_unique<oa4::ui::TilePictures>(
            [r = &painter->renderer()](oa4::render::Framebuffer8& fb, std::uint16_t id, oa4::render::Point at,
                                       int frame, oa4::render::Rect clip) { r->draw_sprite(fb, id, at, frame, clip); });
        // Cosmetic mod art (pictures, sprites, palettes, HD art): applied with the mods (apply_mods).
        art = std::make_unique<oa4::app::GameArt>(set, ui.cache, graphics.sprites);
        art->attach_ui(ui.fonts, &ui.fmt, &dial, &pname);  // fonts and texts of mods (issue #26)
        art->on_sprites_changed([this] {
            painter->renderer().graphics_changed();
            tile_pictures->clear();
        });
        // The original texts in the other menu language (#169): a second imported edition or the own labels.
        try {
            other_texts = oa4::app::load_other_texts(set, game.language, ui.fmt, dial, pname);
        } catch (const std::exception& e) {
            OA4_LOG_WARN("app", "the original texts in the other language are not available: {}", e.what());
        }
    }

    [[nodiscard]] oa4::ui::UiResources ui_resources() {
        oa4::ui::UiResources r = ui.resources(&dial, &pname);
        r.fonts = art->fonts();
        r.pictures = art.get();
        r.tile_pictures = tile_pictures.get();
        return r;
    }

    [[nodiscard]] const oa4::formats::Palette* palette(const std::string& file, int bank) const {
        return art->palette(file, bank);
    }

    oa4::viewer::DataSet set;
    oa4::app::GameData game;
    oa4::viewer::GameUiData ui;
    oa4::formats::MessageTable dial;
    oa4::formats::MessageTable pname;
    std::vector<std::uint8_t> exe;
    oa4::ui::CursorImage cursor{};
    oa4::ui::ClockNames clock_names{};
    oa4::app::VehicleTexts vehicle_texts{};
    oa4::world::GameTables tables;
    oa4::render::MapGraphics graphics;
    std::unique_ptr<RendererPainter> painter;
    std::unique_ptr<oa4::ui::TilePictures> tile_pictures;
    std::unique_ptr<oa4::app::GameArt> art;
    std::optional<oa4::app::OriginalTexts> other_texts;
};

// A plain error screen (ImGui; the game's fonts may be the missing part) until the window is closed.
void show_error_screen(oa4::platform::Window& window, const std::string& message, std::uint64_t max_frames) {
    oa4::platform::FramePacer pacer(30);
    oa4::render::Rgba32Image empty{{1, 1}, {0, 0, 0, 255}};
    for (std::uint64_t frame = 0; max_frames == 0 || frame < max_frames; ++frame) {
        while (auto e = window.poll_event()) {
            if (std::holds_alternative<oa4::platform::QuitEvent>(*e)) {
                return;
            }
            if (const auto* k = std::get_if<oa4::platform::KeyEvent>(&*e);
                k != nullptr && k->down && k->keycode == oa4::platform::keys::escape) {
                return;
            }
        }
        window.begin_ui_frame();
        const oa4::render::Size px = window.pixel_size();
        ImGui::SetNextWindowPos(ImVec2(20, 20));
        ImGui::SetNextWindowSize(ImVec2(static_cast<float>(std::max(200, px.w - 40)), 0));
        ImGui::Begin("OpenA4 cannot start", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove);
        ImGui::TextWrapped("%s", message.c_str());
        ImGui::Separator();
        ImGui::TextWrapped("Details are in the log. Press Esc or close the window to quit.");
        ImGui::End();
        window.present(empty, {.logical = {1, 1}, .dest = {0, 0, 0, 0}, .scale = 1, .smooth = false});
        pacer.wait();
    }
}

std::optional<std::size_t> find_map(const std::vector<oa4::app::MapEntry>& maps, const std::string& wanted) {
    unsigned number = 0;
    if (parse_number(wanted, number)) {
        for (std::size_t i = 0; i < maps.size(); ++i) {
            if (maps[i].scenario == number) {
                return i;
            }
        }
        return std::nullopt;
    }
    std::string w = wanted;
    std::ranges::transform(w, w.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    for (std::size_t i = 0; i < maps.size(); ++i) {
        if (maps[i].name.find(w) != std::string::npos) {
            return i;
        }
    }
    return std::nullopt;
}

// The platform side of the mouse confine seam (#178); Alt scancodes for the Ctrl+Alt release.
class WindowGrabber final : public oa4::app::MouseGrabber {
public:
    explicit WindowGrabber(oa4::platform::Window& window) noexcept : window_(window) {}
    bool set_grab(bool grab) override { return window_.set_mouse_grab(grab); }

private:
    oa4::platform::Window& window_;
};

class Game {
public:
    Game(const Options& o, LoadedData& data, const oa4::app::UserDirs& dirs, oa4::app::Settings settings,
         std::shared_ptr<const oa4::app::GameMods> mods)
        : opts_(o),
          data_(data),
          app_({.ui = data.ui_resources(),
                .cursor = data.cursor,
                .clock_names = data.clock_names,
                .vehicle_texts = data.vehicle_texts,
                .tables = &data.tables,
                .painter = data.painter.get(),
                .sounds = oa4::app::audio::SoundLibrary::from_data_set(data.set),
                .audio_out = &sink_,
                .art = data.art.get(),
                .mod_sounds = data.art.get(),
                .palettes = [&data](const std::string& file, int bank) { return data.palette(file, bank); },
                .find_media = [&data](std::string_view name) -> std::optional<fs::path> {
                    if (const oa4::viewer::AssetFile* f = data.set.find(name)) {
                        return f->path;
                    }
                    return std::nullopt;
                },
                .other_texts = data.other_texts ? &*data.other_texts : nullptr},
               {.maps = data.game.maps,
                .dirs = dirs,
                .edition_language = data.game.language,
                .persist_settings = !o.headless || !o.user_dir.empty(),
                .videos = !o.headless && !o.no_videos,
                // The intro only on a plain start: not with a direct start, screenshot or benchmark run.
                .intro_videos = !o.headless && !o.no_videos && !o.no_intro && o.new_game.empty() && o.load_slot == 0 &&
                                o.replay.empty() && o.frames == 0 && o.bench_frames == 0,
                .skip_registration = o.skip_registration,
                .mods = std::move(mods),
                .open_folder = [](const fs::path& folder) { return oa4::platform::open_folder(folder); },
                .news_videos = !o.no_news_anims},
               settings),
          input_(app_),
          composer_(data.art.get()) {}

    // The title menu's "map editor" entry ended the game loop.
    [[nodiscard]] bool editor_requested() const noexcept { return app_.editor_requested(); }
    // The title menu's KLASSISCH ended the game loop.
    [[nodiscard]] bool classic_restart_requested() const noexcept { return app_.classic_restart_requested(); }

    int run(oa4::platform::Window& window) {
        oa4::platform::FramePacer pacer(opts_.headless ? 0 : opts_.fps);
        oa4::render::Rgba32Image rgba;
        oa4::render::Rgba32Image gpu_image;  // --gpu-shot
        std::uint64_t frame = 0;
        auto last = std::chrono::steady_clock::now();
        bool started = false;
        WindowGrabber grabber(window);
        if (opts_.effect_resolved.enabled()) {
            window.set_display_effect(opts_.effect_resolved);
        }
        window.set_bench_sync(!opts_.bench_json.empty());
        ScriptHost script_host{*this, window, rgba};
        std::optional<oa4::app::GameScriptRunner> script;
        if (!load_script(script_host, script)) {
            return kExitError;
        }
        oa4::app::MouseConfine confine(grabber);  // #178: the setting, read every frame
        app_.set_display_info(window.fullscreen_modes(), window.usable_display_size());
        if (opts_.headless || opts_.window.w > 0) {
            // A --window size (screenshots) or a headless run keeps its window until the player picks other graphics.
            applied_display_ = DisplayRequest{app_.settings().fullscreen, app_.settings().resolution};
        }
        while (running_ && !app_.quit_requested()) {
            sync_display(window);
            const oa4::render::ScalingSettings scaling = oa4::app::canvas_scaling(
                window.pixel_size(), app_.on_title_screen(), app_.settings().extras.classic_canvas,
                app_.settings().zoom, app_.settings().display_format);
            where_ = oa4::render::compute_presentation(window.pixel_size(), scaling);
            where_.curvature = window.effect_status().curvature;  // the mouse maps through the same warp
            app_.set_presentation_scale(where_.smooth ? 0 : where_.scale);
            app_.set_canvas(where_.logical);
            if (!started) {
                started = true;
                if (!start_requested()) {
                    return kExitError;
                }
            }
            while (auto e = window.poll_event()) {
                handle(*e, window);
            }
            if (script && script->pump() != oa4::app::GameScriptRunner::State::running) {
                break;  // the script ended (or failed): the last frame stays for --shot / --window-shot
            }
            const auto now = std::chrono::steady_clock::now();
            std::int64_t elapsed = std::chrono::duration_cast<std::chrono::microseconds>(now - last).count();
            last = now;
            if (opts_.headless || !opts_.gpu_shot.empty()) {  // --gpu-shot: reproducible too (#25 byte-exact checks)
                elapsed = kHeadlessFrameUs;
            }
            const auto frame_start = now;
            // --press / --window: two frames before the end, or early with --bench-frames so the bench measures the
            // screen.
            const bool press_now =
                opts_.bench_frames != 0 ? frame == 5 : opts_.frames >= 2 && frame + 2 == opts_.frames;
            if (!opts_.press.empty() && press_now) {
                for (const std::uint16_t code : opts_.press) {
                    app_.press(code);
                }
            }
            if (opts_.bench_scroll && frame == 0) {
                app_.force_smooth_scrolling();  // #468: held keys scroll only in smooth mode
            }
            if (opts_.bench_scroll && frame >= 5) {
                // Pan right for 30 frames, left for 30, ...: the map view moves every frame.
                const bool right = ((frame - 5) / 30) % 2 == 0;
                app_.scroll_key_held(right ? oa4::render::ScrollDir::left : oa4::render::ScrollDir::right, false);
                app_.scroll_key_held(right ? oa4::render::ScrollDir::right : oa4::render::ScrollDir::left, true);
            }
            if (!opts_.shot_view.empty() && opts_.frames >= 3 && frame + 3 == opts_.frames) {
                app_.shot_view(opts_.shot_view);
            }
            if (!opts_.press_window.empty() && press_now) {
                app_.open_game_window(opts_.press_window);
            }
            confine.update({.wanted = app_.settings().mouse_confine && !opts_.headless,
                            .focused = input_.focused(),
                            .ctrl_alt_held = input_.ctrl_alt_held()});
            app_.frame(elapsed, input_.mouse_inside());
            const auto after_frame = std::chrono::steady_clock::now();
            window.set_system_cursor_visible(oa4::app::system_cursor_visible({.focused = input_.focused(),
                                                                              .in_window = input_.mouse_inside(),
                                                                              .over_overlay = window.ui_wants_mouse(),
                                                                              .relative = window.relative_mouse()}));
            begin_pointer_overlay(window);
            // GPU palette lookup (#25, #461): a frame without HD layers goes to the window as indices (the dialog zoom
            // and the focus view are done on them); HD layers convert on the CPU as before.
            allow_defer_ = window.gpu_palette_ready() && !composer_.has_map() && !composer_.has_pictures();
            // The HD map recoloured by a shader (#454): compose() then leaves the map layer to the GPU.
            composer_.set_gpu_map(opts_.gpu_hd && window.gpu_hd_ready() && !app_.focus_view() && !app_.dialog_zoom() &&
                                  !app_.video_playing() && !where_.smooth && where_.scale > 1);
            composer_.set_gpu_pictures(opts_.gpu_hd && window.gpu_hd_pictures_ready() && !app_.focus_view() &&
                                       !app_.dialog_zoom() && !app_.video_playing() && !where_.smooth &&
                                       where_.scale > 1);
            deferred_ = false;
            if (!convert_frame(rgba)) {
                end_pointer_overlay();
                return kExitError;
            }
            // Larger text (#286): the modal dialog enlarged in the converted frame; the next events map back.
            dialog_zoom_ = app_.dialog_zoom();
            // Deferred frames have an RGBA picture only when a screenshot asks for it (convert_plain).
            const bool have_rgba = !deferred_ || !opts_.shot.empty() || !opts_.window_shot.empty();
            plan_.zoomed = false;
            if (dialog_zoom_) {
                if (have_rgba) {
                    oa4::render::apply_dialog_zoom(rgba, *dialog_zoom_);
                }
                if (deferred_) {  // the same on the indices: the enlarged copy and the regions that follow it
                    plan_.zoom_fb = app_.framebuffer();
                    oa4::render::apply_dialog_zoom(plan_.zoom_fb, *dialog_zoom_);
                    plan_.zoom_regions =
                        oa4::render::zoomed_regions(plan_.zoom_fb.size(), &plan_.base, plan_.regions, *dialog_zoom_);
                    plan_.zoomed = true;
                }
            }
            // With HD layers: one opaque window picture, drawn again and uploaded only where it changed (the
            // canvas over the layers, as hd_layers.hpp describes).
            const bool flat = hd_composed_ && !dialog_zoom_ && !app_.video_playing() && !where_.smooth &&
                              where_.scale > 1 && (composer_.has_map() || composer_.has_pictures());
            focus_view_ = app_.focus_view();
            // The GPU draws the layers itself when the map is its to recolour; the focus view crops the finished
            // window picture on the CPU, so it (and every CPU-only frame) gets the CPU picture.
            const bool gpu_hd = flat && composer_.gpu_map().canvas != nullptr && !focus_view_;
            if (flat && !gpu_hd) {
                composer_.ensure_map_cpu();
                composer_.ensure_pictures_cpu();
                composer_.flatten(rgba, where_.scale, flat_changed_);
            }
            // A full-screen screen of the original shown alone (Modern, wider canvas): its part of the canvas (with
            // the HD art when the window picture has it), enlarged by a whole number for sharp scaling.
            if (focus_view_) {
                focus_ = oa4::render::focus_presentation(window.pixel_size(), *focus_view_, where_.curvature);
                if (have_rgba) {  // else the window crops and enlarges the indices itself
                    oa4::render::crop_scaled(flat ? composer_.window_picture() : rgba, flat ? where_.scale : 1,
                                             focus_view_->area, focus_.prescale, focus_rgba_);
                }
            }
            update_edge_fill(window);
            const auto after_convert = std::chrono::steady_clock::now();
            window.begin_ui_frame();
            if (app_.on_title_screen() && !app_.video_playing()) {
                draw_version_corner();
            }
            if (overlay_) {
                draw_overlay(pacer);
            }
            if (!opts_.gpu_shot.empty() && frame + 1 == opts_.frames) {  // every branch below (focus view, flat, plain)
                window.grab_next_frame([&gpu_image](const oa4::render::Rgba32Image& img) { gpu_image = img; });
            }
            if (focus_view_) {
                oa4::render::Presentation focus_where = focus_.image;
                focus_where.effect_grid = focus_.mouse.logical;  // scanlines follow the area's own pixels
                if (deferred_) {
                    window.present_indexed(indexed_frame(focus_view_->area, focus_.prescale), focus_where);
                } else {
                    window.present(focus_rgba_, focus_where);
                }
            } else if (gpu_hd) {
                const oa4::render::Size picture_size{rgba.size.w * where_.scale, rgba.size.h * where_.scale};
                const oa4::app::HdComposer::GpuMap& g = composer_.gpu_map();
                const oa4::app::HdComposer::GpuPictures gp = composer_.gpu_pictures();
                const oa4::platform::HdGpuPictures planes{.size = gp.size,
                                                          .indices = gp.indices,
                                                          .colours = gp.colours,
                                                          .version = gp.version,
                                                          .base_version = gp.change.base_version,
                                                          .full = gp.change.full,
                                                          .changed = gp.change.rect,
                                                          .base = gp.base,
                                                          .window = gp.window,
                                                          .references = gp.references};
                const oa4::platform::HdGpuFrame hd_frame{
                    .map = {.canvas = g.canvas,
                            .palette = &composer_.base_palette(),
                            .reference = g.reference,
                            .version = g.version,
                            .base_version = g.base_version,
                            .full = g.full,
                            .changed = g.rects,
                            .view = g.view,
                            .px = composer_.map_px(where_.scale)},
                    .pictures = composer_.has_pictures() && !gp.on ? &composer_.picture_image() : nullptr,
                    .picture_planes = gp.on ? &planes : nullptr,
                    .pictures_version = composer_.picture_version(),
                    .picture_px = composer_.picture_px(where_.scale),
                    .pictures_base_version = composer_.picture_change().base_version,
                    .pictures_full = composer_.picture_change().full,
                    .pictures_changed = composer_.picture_change().rect,
                    .canvas = &rgba,
                    .scale = where_.scale,
                    .fallback = [this, &rgba]() -> const oa4::render::Rgba32Image& {
                        composer_.ensure_map_cpu();
                        composer_.ensure_pictures_cpu();
                        return composer_.flatten(rgba, where_.scale, flat_changed_);
                    }};
                window.present_hd(hd_frame, {.logical = picture_size,
                                             .dest = where_.dest,
                                             .scale = 1,
                                             .smooth = false,
                                             .curvature = where_.curvature,
                                             .effect_grid = where_.logical});
            } else if (flat) {
                const oa4::render::Rgba32Image& picture = composer_.window_picture();
                window.present(picture,
                               {.logical = picture.size,
                                .dest = where_.dest,
                                .scale = 1,
                                .smooth = false,
                                .curvature = where_.curvature,
                                .effect_grid = where_.logical},
                               &flat_changed_);
            } else if (deferred_) {
                window.present_indexed(indexed_frame({}, 1), where_);
            } else {
                window.present(rgba, where_);
            }
            end_pointer_overlay();
            if (opts_.bench_frames != 0) {
                const auto end = std::chrono::steady_clock::now();
                const oa4::app::GameApp::FrameTimes& t = app_.frame_times();
                const oa4::platform::Window::PresentTimes pt = window.last_present_times();
                bench_.add({.sim = ms(t.sim_ns),
                            .map = ms(t.map_ns),
                            .ui = ms(t.total_ns - t.sim_ns - t.map_ns),
                            .convert = ms(after_convert - after_frame),
                            .upload = pt.upload_ms,
                            .draw = pt.draw_ms,
                            .present = ms(end - after_convert),
                            .total = ms(end - frame_start)});
            }
            ++frame;
            if (script) {
                script->frame_done();
            }
            if (opts_.frames != 0 && frame >= opts_.frames) {
                OA4_LOG_INFO("app", "stopping after {} frames (--frames)", frame);
                break;
            }
            pacer.wait();
        }
        if (opts_.bench_frames != 0) {
            oa4::app::BenchContext ctx{.version = std::string{oa4::version_string()},
                                       .renderer = window.renderer_info().name,
                                       .gpu_driver = window.renderer_info().gpu_driver,
                                       .gpu_synced = !opts_.bench_json.empty(),
                                       .effect = opts_.effect_resolved.enabled()
                                                     ? (opts_.effect.preset.empty() ? "custom" : opts_.effect.preset)
                                                     : "off",
                                       .effect_active = window.effect_status().active,
                                       .classic = opts_.classic,
                                       .window_w = window.pixel_size().w,
                                       .window_h = window.pixel_size().h,
                                       .canvas_w = where_.logical.w,
                                       .canvas_h = where_.logical.h,
                                       .scale = where_.scale,
                                       .dest_w = where_.dest.w,
                                       .dest_h = where_.dest.h,
                                       .speed = app_.settings().speed,
                                       .hd_map = composer_.has_map(),
                                       .hd_pictures = composer_.has_pictures(),
                                       .hd_pixels = composer_.hd_pixels()};
            print(stdout, bench_.text(ctx));
            print(stdout, std::format("Scenario: {}; GPU palette lookup {}, GPU HD layers {}\n",
                                      opts_.bench_scroll && opts_.bench_palette ? "scroll + palette"
                                      : opts_.bench_scroll                      ? "scroll"
                                      : opts_.bench_palette                     ? "palette"
                                                                                : "static",
                                      window.gpu_palette_ready() ? "on" : "off",
                                      opts_.gpu_hd && window.gpu_hd_ready() ? "on" : "off"));
            print(stdout, std::format("HD layers: map {}, pictures {}, {} canvas pixels from layers\n",
                                      composer_.has_map() ? "on" : "off", composer_.has_pictures() ? "on" : "off",
                                      composer_.hd_pixels()));
            if (!opts_.bench_json.empty()) {
                const std::size_t warmup = std::min<std::size_t>(30, bench_.size() / 10);
                std::ofstream out(opts_.bench_json, std::ios::binary);
                out << bench_.json(ctx, warmup);
                if (!out.good()) {
                    OA4_LOG_ERROR("app", "--bench-json: cannot write '{}'", opts_.bench_json.string());
                    return kExitError;
                }
            }
        }
        int result = kExitOk;
        if (opts_.save_slot != 0 && !app_.save_slot(opts_.save_slot)) {
            result = kExitError;
        }
        if (!opts_.shot.empty()) {
            if (const std::string e = write_canvas_png(opts_.shot, rgba); !e.empty()) {
                OA4_LOG_ERROR("app", "{}", e);
                result = kExitError;
            }
        }
        if (!opts_.gpu_shot.empty()) {
            OA4_LOG_INFO("app", "gpu shot: renderer '{}', effect {}", window.renderer_info().name,
                         window.effect_status().active ? "active" : "off");
            if (gpu_image.bytes.empty()) {
                OA4_LOG_ERROR("app", "--gpu-shot: no frame was read back (the last frame was not drawn)");
                result = kExitError;
            } else if (const std::string e = write_canvas_png(opts_.gpu_shot, gpu_image); !e.empty()) {
                OA4_LOG_ERROR("app", "{}", e);
                result = kExitError;
            }
        }
        if (!opts_.window_shot.empty()) {
            if (const std::string e = write_window_png(opts_.window_shot, rgba, window); !e.empty()) {
                OA4_LOG_ERROR("app", "{}", e);
                result = kExitError;
            }
        }
        if (script && script->state() == oa4::app::GameScriptRunner::State::failed) {
            print(stderr, "openA4: game script failed: " + script->error() + "\n");
            result = kExitError;
        }
        if (const oa4::app::GameSession* s = app_.session()) {
            const auto& st = s->state();
            OA4_LOG_INFO("app", "end: '{}' {:03}-{:02}-{:02} {:02}:{:03}, {} ticks, cash {} units", s->name(), st.year,
                         st.month, st.day, st.hour, st.sub_tick, s->ticks(), st.cash);
        }
        return result;
    }

private:
    // The script's window on the program: events go through handle() like the platform's own, pictures are written
    // from the last frame.
    struct ScriptHost final : oa4::app::GameScriptHost {
        ScriptHost(Game& g, oa4::platform::Window& w, const oa4::render::Rgba32Image& r)
            : game(g), window(w), rgba(r) {}
        void inject(const oa4::platform::Event& event) override { game.handle(event, window); }
        oa4::app::PointerMapping mapping() override { return game.pointer_mapping(); }
        std::string shot(const fs::path& file, bool window_picture) override {
            return window_picture ? game.write_window_png(file, rgba, window) : game.write_canvas_png(file, rgba);
        }
        Game& game;
        oa4::platform::Window& window;
        const oa4::render::Rgba32Image& rgba;
    };

    // Reads --game-script; false (logged) when it cannot be read or parsed. `script` stays empty without the option.
    bool load_script(ScriptHost& host, std::optional<oa4::app::GameScriptRunner>& script) {
        if (opts_.game_script.empty()) {
            return true;
        }
        std::string text;
        try {
            const oa4::formats::FileSource src(opts_.game_script);
            const std::vector<std::uint8_t> bytes = src.read_vector(0, static_cast<std::size_t>(src.size()));
            text.assign(bytes.begin(), bytes.end());
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "--game-script {}: {}", opts_.game_script.string(), e.what());
            print(stderr, std::format("openA4: cannot read the game script: {}\n", e.what()));
            return false;
        }
        std::string error;
        auto parsed = oa4::app::parse_game_script(text, opts_.game_script.filename().string(), error);
        if (!parsed) {
            OA4_LOG_ERROR("app", "game script: {}", error);
            print(stderr, "openA4: game script: " + error + "\n");
            return false;
        }
        script.emplace(std::move(*parsed), app_, host);
        return true;
    }

    // The last frame's canvas (pixels that showed HD art underneath are opaque again, their 8-bit colour); the error
    // text, empty when it worked.
    static std::string write_canvas_png(const fs::path& file, const oa4::render::Rgba32Image& rgba) {
        try {
            std::vector<std::uint8_t> bytes = rgba.bytes;
            for (std::size_t i = 3; i < bytes.size(); i += 4) {
                bytes[i] = 0xFF;
            }
            oa4::formats::write_png_rgba(file, static_cast<std::uint32_t>(rgba.size.w),
                                         static_cast<std::uint32_t>(rgba.size.h), bytes);
            OA4_LOG_INFO("app", "last frame {}x{} written to {}", rgba.size.w, rgba.size.h, file.string());
            return {};
        } catch (const std::exception& e) {
            return std::format("{}: {}", file.string(), e.what());
        }
    }

    // The last frame as the window shows it (canvas scaled, title edge fill in the bars).
    std::string write_window_png(const fs::path& file, const oa4::render::Rgba32Image& rgba,
                                 oa4::platform::Window& window) const {
        try {
            oa4::render::Rgba32Image shown;
            if (focus_view_) {
                oa4::render::compose_window(edge_fill_shown_, focus_rgba_, window.pixel_size(), focus_.image, shown);
            } else {
                oa4::render::compose_window(edge_fill_shown_, rgba, window.pixel_size(), where_, shown);
            }
            for (std::size_t i = 3; i < shown.bytes.size(); i += 4) {
                shown.bytes[i] = 0xFF;
            }
            oa4::formats::write_png_rgba(file, static_cast<std::uint32_t>(shown.size.w),
                                         static_cast<std::uint32_t>(shown.size.h), shown.bytes);
            OA4_LOG_INFO("app", "last window frame {}x{} written to {}", shown.size.w, shown.size.h, file.string());
            return {};
        } catch (const std::exception& e) {
            return std::format("{}: {}", file.string(), e.what());
        }
    }

    // What the window did with every event: the game's input handler, then what only the window can do.
    void handle(const oa4::platform::Event& event, oa4::platform::Window& window) {
        const oa4::app::InputEffects fx =
            input_.handle(event, pointer_mapping(),
                          {.ui_wants_mouse = window.ui_wants_mouse(), .ui_wants_keyboard = window.ui_wants_keyboard()});
        if (fx.quit) {
            OA4_LOG_INFO("app", "window closed");
            running_ = false;
        }
        if (fx.toggle_overlay) {
            overlay_ = !overlay_;
        }
    }

    bool start_requested() {
        if (opts_.speed) {
            app_.set_speed(*opts_.speed);
        }
        if (!opts_.new_game.empty()) {
            const auto idx = find_map(data_.game.maps, opts_.new_game);
            if (!idx) {
                OA4_LOG_ERROR("app", "--new-game {}: no such map in the data folder", opts_.new_game);
                return false;
            }
            return app_.new_game(*idx);
        }
        if (opts_.load_slot != 0) {
            return app_.load_slot(opts_.load_slot);
        }
        if (!opts_.replay.empty()) {
            if (!app_.open_replay(opts_.replay)) {
                return false;
            }
            if (opts_.replay_at) {
                const auto& at = *opts_.replay_at;
                static_cast<void>(app_.replay_seek_date(at[0], at[1], at[2]));
            }
        }
        return true;
    }

    // A palette by choice, PLT1.COL bank 3 when it is missing; null (logged) when both are.
    const oa4::formats::Palette* find_palette(const oa4::app::PaletteChoice& pc) const {
        const oa4::formats::Palette* pal = data_.palette(pc.file, pc.bank);
        if (pal == nullptr) {
            pal = data_.palette("PLT1.COL", 3);
        }
        if (pal == nullptr) {
            OA4_LOG_FATAL("app", "palette {} bank {} and PLT1.COL bank 3 are missing", pc.file, pc.bank);
        }
        return pal;
    }

    // A frame without HD layers: converted on the CPU, or (GPU palette lookup, allow_defer_) only described: the window
    // gets the indices and these palettes. A CPU copy is made too when a screenshot needs the RGBA picture.
    void convert_plain(const oa4::formats::Palette& base, const oa4::formats::Palette* window,
                       std::span<const oa4::render::Rect> areas, oa4::render::Rgba32Image& rgba) {
        if (!allow_defer_) {
            std::vector<oa4::render::PaletteRegion> regions;
            for (const oa4::render::Rect& r : areas) {
                regions.push_back({.rect = r, .palette = window});
            }
            oa4::render::to_rgba32(app_.framebuffer(), base, regions, rgba);
            return;
        }
        plan_.base = base;
        plan_.regions.clear();
        if (window != nullptr) {
            plan_.window = *window;
            for (const oa4::render::Rect& r : areas) {
                plan_.regions.push_back({.rect = r, .palette = &plan_.window});
            }
        }
        deferred_ = true;
        if (!opts_.shot.empty() || !opts_.window_shot.empty()) {
            oa4::render::to_rgba32(app_.framebuffer(), plan_.base, plan_.regions, rgba);
        }
    }

    // Indexed canvas -> RGBA: the screen's palette, or a window's own palette inside its area with the rest of the
    // screen dimmed (widescreen Börse); with HD art also the layers under the canvas (app/hd_layers.hpp). False when
    // no palette can be found.
    struct IndexedPlan {
        oa4::formats::Palette base{};
        oa4::formats::Palette window{};
        std::vector<oa4::render::PaletteRegion> regions;
        bool zoomed = false;  // dialog zoom: zoom_fb and zoom_regions replace the game's framebuffer and regions
        oa4::render::Framebuffer8 zoom_fb;
        std::vector<oa4::render::PaletteRegion> zoom_regions;
    } plan_;
    oa4::platform::IndexedFrame indexed_frame(oa4::render::Rect crop, std::int32_t prescale) {
        return {.pixels = plan_.zoomed ? &plan_.zoom_fb : &app_.framebuffer(),
                .base = &plan_.base,
                .regions = plan_.zoomed ? std::span<const oa4::render::PaletteRegion>{plan_.zoom_regions}
                                        : std::span<const oa4::render::PaletteRegion>{plan_.regions},
                .crop = crop,
                .prescale = prescale};
    }
    bool allow_defer_ = false;
    bool deferred_ = false;
    bool convert_frame(oa4::render::Rgba32Image& rgba) {
        if (const oa4::formats::Palette* video = app_.video_palette()) {
            convert_plain(*video, nullptr, {}, rgba);
            return true;
        }
        const oa4::app::GameApp::PaletteLayers layers = app_.palette_layers();
        const oa4::formats::Palette* screen = find_palette(layers.screen);
        if (screen == nullptr) {
            return false;
        }
        if (opts_.bench_palette && layers.fade_percent >= 100) {
            // --bench-scenario palette: a triangle wave 100 -> 60 -> 100 % over 80 frames, a palette change every
            // frame.
            const auto phase = static_cast<int>(bench_phase_++ % 80);
            const int percent = 100 - (phase < 40 ? phase : 80 - phase);
            bench_palette_ = oa4::render::dimmed_palette(*screen, percent);
            screen = &bench_palette_;
        }
        if (layers.fade_percent < 100) {  // the exit fade (#407): the whole screen, windows included
            const oa4::formats::Palette faded = oa4::render::dimmed_palette(*screen, layers.fade_percent);
            convert_plain(faded, nullptr, {}, rgba);
            return true;
        }
        const oa4::app::HdFrame hd = app_.hd_frame();
        hd_composed_ = hd.plane != nullptr;
        // Without an HD map and HD pictures the composer would only convert: the GPU palette lookup can do that.
        const bool hd_idle = hd.plane == nullptr || (hd.map.canvas == nullptr && hd.picture_scale <= 1);
        if (!layers.window) {
            if (hd.plane == nullptr || (allow_defer_ && hd_idle)) {
                convert_plain(*screen, nullptr, {}, rgba);
            } else {
                composer_.compose(app_.framebuffer(), hd, {.base = screen}, rgba);
            }
            return true;
        }
        // The news animation's palette changes while it plays; other windows name a palette file.
        const oa4::formats::Palette* window =
            layers.window_palette ? &*layers.window_palette : find_palette(*layers.window);
        if (window == nullptr) {
            return false;
        }
        const oa4::formats::Palette outside = oa4::render::dimmed_palette(*screen, layers.outside_percent);
        if (allow_defer_ && hd_idle) {
            convert_plain(outside, window, layers.window_areas, rgba);
            return true;
        }
        composer_.compose(app_.framebuffer(), hd,
                          {.base = &outside, .window = window, .window_areas = layers.window_areas}, rgba);
        return true;
    }

    // Optionen's graphics rows and F11 (issue #180): the window follows the settings' fullscreen flag and resolution
    // whenever they differ from what was applied last (the format needs nothing here: canvas_scaling reads it). The
    // canvas and the open windows follow in the next frames through the window-size path (set_canvas).
    struct DisplayRequest {
        bool fullscreen = false;
        oa4::render::Size resolution{};
        friend bool operator==(const DisplayRequest&, const DisplayRequest&) = default;
    };
    void sync_display(oa4::platform::Window& window) {
        const DisplayRequest want{app_.settings().fullscreen, app_.settings().resolution};
        if (applied_display_ == want) {
            return;
        }
        OA4_LOG_INFO("app", "display: {} at {}", want.fullscreen ? "fullscreen" : "window",
                     oa4::app::resolution_key(want.resolution));
        if (want.fullscreen) {
            static_cast<void>(window.set_fullscreen_mode(want.resolution));
            window.set_fullscreen(true);
        } else {
            window.set_fullscreen(false);
            window.set_pixel_size(want.resolution);  // AUTO keeps the size the window has
        }
        applied_display_ = want;
        app_.set_display_info(window.fullscreen_modes(), window.usable_display_size());  // the display may differ
    }

    // The title edge fill (render/edge_fill.hpp) for the bars of this frame, in the canvas's screen palette so a
    // palette change reaches both; black bars (and the memory freed) whenever the app offers no picture.
    void update_edge_fill(oa4::platform::Window& window) {
        edge_fill_shown_ = nullptr;
        if (const oa4::formats::IndexedImage* picture = app_.edge_fill_picture()) {
            // The picture's palette: the screen's on the title, its own (a window palette) on the map screen.
            const oa4::app::GameApp::PaletteLayers layers = app_.palette_layers();
            if (const oa4::formats::Palette* palette = find_palette(layers.window.value_or(layers.screen))) {
                edge_fill_shown_ = edge_fill_.update(*picture, *palette, window.pixel_size(),
                                                     focus_view_ ? focus_.mouse : where_, oa4::app::kTitleEdgeBand);
            }
        } else {
            edge_fill_.clear();
        }
        window.set_backdrop(edge_fill_shown_, edge_fill_.generation());
    }

    // The canvas in the window this frame (pointer_input.hpp: the tests use the same mapping).
    oa4::app::PointerMapping pointer_mapping() const {
        return {.where = where_, .focus_view = focus_view_, .focus = focus_, .dialog_zoom = dialog_zoom_};
    }

    // Modern title: the pointer image reaches beyond the canvas, so the window draws it (also over the bars) and the
    // canvas cursor leaves this frame's picture. Returns whether the canvas cursor was taken off (give it back with
    // end_pointer_overlay after presenting).
    bool begin_pointer_overlay(oa4::platform::Window& window) {
        pointer_overlay_ = false;
        const oa4::formats::Palette* palette = find_palette(app_.palette_layers().screen);
        if (app_.free_title_pointer() && input_.mouse_inside() && input_.raw_pointer() && palette != nullptr &&
            where_.scale >= 1 && !where_.smooth && oa4::render::pointer_leaves_canvas(where_, *input_.raw_pointer())) {
            if (pointer_sprite_.bytes.empty() || pointer_scale_ != where_.scale || pointer_palette_ != *palette) {
                const oa4::ui::CursorImage& image = app_.cursor_image();
                pointer_sprite_ = oa4::render::pointer_sprite(image.mask, image.colour, *palette, where_.scale);
                pointer_palette_ = *palette;
                pointer_scale_ = where_.scale;
                ++pointer_generation_;
            }
            window.set_pointer_overlay(&pointer_sprite_, pointer_generation_,
                                       oa4::render::pointer_window_pos(where_, *input_.raw_pointer()));
            if (oa4::ui::Desktop* desk = app_.desktop(); desk != nullptr && desk->cursor().visible()) {
                desk->hide_cursor();
                pointer_overlay_ = true;
            }
        } else {
            window.set_pointer_overlay(nullptr, pointer_generation_, {});
        }
        return pointer_overlay_;
    }

    void end_pointer_overlay() {
        if (pointer_overlay_) {
            if (oa4::ui::Desktop* desk = app_.desktop()) {
                desk->show_cursor();
            }
            pointer_overlay_ = false;
        }
    }

    // The version in the bottom-right corner of the title screen (ADR 0013), drawn over the canvas rather than into
    // it, so canvas screenshots stay comparable with the original.
    static void draw_version_corner() {
        const std::string text{oa4::version_string()};
        const ImVec2 size = ImGui::CalcTextSize(text.c_str());
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        const float pad = ImGui::GetFontSize() * 0.5F;
        ImGui::GetForegroundDrawList()->AddText(ImVec2(display.x - size.x - pad, display.y - size.y - pad),
                                                IM_COL32(210, 210, 210, 170), text.c_str());
    }

    void draw_overlay(const oa4::platform::FramePacer& pacer) {
        ImGui::SetNextWindowPos(ImVec2(8, 8), ImGuiCond_FirstUseEver);
        ImGui::Begin("OpenA4 (Ctrl+F1)", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::Text("%s", std::string{oa4::version_string()}.c_str());
        ImGui::Text("%.1f fps, canvas %d x %d, scale %d", pacer.fps(), where_.logical.w, where_.logical.h,
                    where_.scale);
        ImGui::Text("speed %d", app_.settings().speed);
        if (const oa4::app::GameSession* s = app_.session()) {
            const auto& st = s->state();
            ImGui::Text("%s: %03u-%02u-%02u %02u:%03u", s->name().c_str(), st.year, st.month, st.day, st.hour,
                        st.sub_tick);
            ImGui::Text("cash %lld DM, ticks %llu", static_cast<long long>(st.cash) * 10,
                        static_cast<unsigned long long>(s->ticks()));
            ImGui::Text("camera %d, %d", app_.camera().cell_x, app_.camera().cell_y);
        }
        ImGui::End();
    }

    static double ms(std::int64_t ns) { return static_cast<double>(ns) / 1e6; }
    static double ms(std::chrono::steady_clock::duration d) {
        return std::chrono::duration<double, std::milli>(d).count();
    }

    const Options& opts_;
    LoadedData& data_;
    oa4::app::BenchLog bench_;
    oa4::formats::Palette bench_palette_{};  // --bench-scenario palette
    std::uint64_t bench_phase_ = 0;
    oa4::app::audio::PlatformAudioSink sink_;  // before app_: the sound board plays to it until the end
    oa4::app::GameApp app_;
    oa4::app::GameInput input_;                    // after app_: it acts on it
    oa4::app::HdComposer composer_;                // HD art layers (D6 (b)); idle without HD art
    std::vector<oa4::render::Rect> flat_changed_;  // parts of the HD window picture drawn again this frame
    bool hd_composed_ = false;                     // the last convert_frame() went through composer_
    oa4::render::Presentation where_{};
    std::optional<DisplayRequest> applied_display_;     // the window's graphics as last set (nullopt = not yet)
    std::optional<oa4::render::FocusView> focus_view_;  // the part of the canvas shown alone this frame
    oa4::render::FocusPresentation focus_{};
    std::optional<oa4::render::DialogZoom> dialog_zoom_;  // the enlarged dialog of this frame (larger text, #286)
    oa4::render::Rgba32Image focus_rgba_;                 // that part, enlarged by focus_.prescale
    oa4::render::EdgeFill edge_fill_;                     // title edge fill of the bars
    const oa4::render::Rgba32Image* edge_fill_shown_ = nullptr;  // this frame's fill, null = black bars
    // The game pointer drawn by the window where the canvas cursor cannot go (#150).
    oa4::render::Rgba32Image pointer_sprite_;
    oa4::formats::Palette pointer_palette_;
    std::int32_t pointer_scale_ = 0;
    std::uint64_t pointer_generation_ = 0;
    bool pointer_overlay_ = false;  // this frame the window draws the pointer and the canvas cursor is taken off
    bool running_ = true;
    bool overlay_ = false;
};

// The map editor (M9.3) on the player's data, or on the built-in preview graphics without --data.
int run_editor_mode(const Options& o, const oa4::app::UserDirs& dirs, oa4::platform::Window& window,
                    const LoadedData* data, oa4::app::Language language, bool* closed_by_user = nullptr) {
    std::optional<oa4::editor_ui::PreviewSet> preview;
    oa4::editor_ui::EditorResources res;
    if (data != nullptr) {
        const oa4::formats::Palette* pal = data->palette("PLT1.COL", 3);
        if (pal == nullptr) {
            OA4_LOG_FATAL("app", "palette PLT1.COL bank 3 is missing in {}", o.data.string());
            return kExitError;
        }
        res.graphics = &data->graphics;
        res.view_tables = data->tables;
        res.tables = oa4::editor::tables_from_game(data->tables);
        res.palette = *pal;
        for (const oa4::app::MapEntry& m : data->game.maps) {
            if (m.own) {
                continue;  // the editor lists its own maps itself (File > Open)
            }
            // The AV.DAT name is in the game's encoding (umlauts as f/g/h): the editor's UI font needs UTF-8 (#307).
            res.maps.push_back(
                {.name = oa4::formats::game_text_to_utf8(m.name), .folder = m.folder, .edition = m.edition});
        }
    } else {
        OA4_LOG_INFO("app", "editor without --data: built-in preview graphics");
        preview = oa4::editor_ui::make_preview_set();
        res.graphics = &preview->graphics;
        res.view_tables = preview->tables;
        res.palette = preview->palette;
        res.preview = true;
    }
    const bool use_user_dir = !o.headless || !o.user_dir.empty();
    bool settings_found = false;
    const oa4::app::Settings stored = oa4::app::load_settings(dirs.config_file(), settings_found);
    // The editor's keys are in the game's key table: the player's own keys (Optionen > Tastenbelegung) count here too.
    oa4::app::set_key_overrides(stored.key_overrides);
    const fs::path config_file = dirs.config_file();
    const oa4::editor_ui::EditorConfig config{
        .user_root = use_user_dir ? dirs.root : fs::path{},
        .lang = language == oa4::app::Language::de ? oa4::editor_ui::Lang::de : oa4::editor_ui::Lang::en,
        .autosave = use_user_dir,
        .ui_scale = o.ui_scale.value_or(stored.editor_ui_scale),
        // Stored right away (re-read first so nothing else in the file is overwritten); --ui-scale and a headless
        // run without --user-dir never write.
        .on_ui_scale_changed =
            [&o, use_user_dir, config_file](int setting) {
                if (!use_user_dir || o.ui_scale) {
                    return;
                }
                bool found = false;
                oa4::app::Settings s = oa4::app::load_settings(config_file, found);
                s.editor_ui_scale = setting;
                std::string error;
                if (!oa4::app::save_settings(config_file, s, &error)) {
                    OA4_LOG_WARN("app", "UI scale not stored: {}", error);
                }
            },
        .dosbox_drive_c =
            fs::path(std::u8string(stored.editor_dosbox_drive_c.begin(), stored.editor_dosbox_drive_c.end())),
        .on_dosbox_drive_c_changed =
            [use_user_dir, config_file](const fs::path& drive_c) {
                if (!use_user_dir) {
                    return;
                }
                bool found = false;
                oa4::app::Settings s = oa4::app::load_settings(config_file, found);
                s.editor_dosbox_drive_c = oa4::log::path_str(drive_c);
                std::string error;
                if (!oa4::app::save_settings(config_file, s, &error)) {
                    OA4_LOG_WARN("app", "DOSBox drive C not stored: {}", error);
                }
            },
        .expert = o.editor_expert.value_or(stored.editor_expert),
        // --editor-mode and a headless run without --user-dir never write (like --ui-scale).
        .on_expert_changed =
            [&o, use_user_dir, config_file](bool on) {
                if (!use_user_dir || o.editor_expert.has_value()) {
                    return;
                }
                bool found = false;
                oa4::app::Settings s = oa4::app::load_settings(config_file, found);
                s.editor_expert = on;
                std::string error;
                if (!oa4::app::save_settings(config_file, s, &error)) {
                    OA4_LOG_WARN("app", "editor expert mode not stored: {}", error);
                }
            },
        .can_return_to_title = closed_by_user != nullptr};
    // Display effect (#442): start parameters only; the window comes from the title menu with its effect already set.
    if (o.effect_resolved.enabled()) {
        window.set_display_effect(o.effect_resolved);
    }
    return oa4::editor_ui::run_editor(window, res, config,
                                      {.open = o.editor_folder,
                                       .save_as = o.save_as,
                                       .script = o.editor_script,
                                       .shot = o.shot,
                                       .window_shot = o.window_shot.empty() ? o.gpu_shot : o.window_shot,
                                       .frames = o.frames,
                                       .fps = o.fps,
                                       .headless = o.headless,
                                       .closed_by_user = closed_by_user});
}

// Mods (M8.5, M8.10): the maps of every installed mod join the new-game list; new games use the game-affecting mods,
// loads compare with them. The player's selection (System > Mods, M8.11) decides; without one all installed mods
// count as enabled. A broken mod never stops the game (logged, D5).
void add_mods(LoadedData& data, const fs::path& data_root, const oa4::app::GameMods& game_mods) {
    const oa4::mods::LoadedMods* mods = game_mods.loaded();
    if (mods == nullptr || mods->resolution().load_order.empty()) {
        return;
    }
    try {
        oa4::content::Vfs vfs;
        vfs.mount(std::make_shared<oa4::content::DataLayer>(data_root));
        mods->mount(vfs, oa4::content::kGameContent);
        static_cast<void>(
            oa4::app::add_mod_maps(data.game, oa4::mods::find_mod_maps(vfs, &mods->originals()), data.game.language));
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("mods", "the maps of the mods cannot be read: {}", e.what());
    }
}

// Menu language of the import screen: the stored setting, else the system's preferred language (ADR 0012).
oa4::app::Language first_run_language(const oa4::app::UserDirs& dirs) {
    bool found = false;
    const oa4::app::Settings settings = oa4::app::load_settings(dirs.config_file(), found);
    if (settings.language) {
        return *settings.language;
    }
    return oa4::platform::preferred_language() == "de" ? oa4::app::Language::de : oa4::app::Language::en;
}

// What run_game leaves for run() to do after the window and SDL are gone.
struct AfterGame {
    bool classic_restart = false;  // the title menu's KLASSISCH
    oa4::app::Language language = oa4::app::Language::de;
};

int run_game(const Options& given, const oa4::app::UserDirs& dirs, const std::string& command_line, AfterGame& after) {
    Options o = given;
    OA4_LOG_SCOPE("run_game", "data={} headless={} frames={}", o.data.string(), o.headless, o.frames);
    OA4_LOG_INFO("app", "{} starting: {}", oa4::version_string(), command_line);
    OA4_LOG_INFO("app", "player data folder {}{}", dirs.root.string(), dirs.portable ? " (portable)" : "");
    // Display effect (#406): start parameters win; a Classic run takes nothing from openA4.json. Headless never.
    {
        oa4::render::EffectSpec spec = o.effect;
        if (!o.effect_given && !o.classic && !o.headless && !o.editor) {
            bool found = false;
            const oa4::app::Settings stored = oa4::app::load_settings(dirs.config_file(), found);
            if (found && !stored.extras.classic_canvas) {
                spec = stored.display_effect;
            }
        }
        std::string effect_error;
        // "<mod>:<preset>" (#441): the mods are read here, before the window, because the effect decides the renderer.
        std::optional<oa4::render::EffectSpec> resolved = spec;
        if (oa4::mods::looks_like_preset_ref(spec.preset)) {
            bool found = false;
            const oa4::app::Settings stored = oa4::app::load_settings(dirs.config_file(), found);
            const oa4::app::GameMods preset_mods(dirs.mods, "en", stored.mods);
            resolved = oa4::app::apply_mod_preset(spec, preset_mods.loaded(), &effect_error);
        }
        if (const auto effect = resolved ? oa4::render::resolve_effect(*resolved, &effect_error) : std::nullopt) {
            o.effect_resolved = *effect;
        } else if (o.effect_given) {
            // An effect asked for on the command line must not silently vanish (stored settings only warn).
            print(stderr, "openA4: " + effect_error + "\n");
            return kExitUsage;
        } else {
            OA4_LOG_WARN("app", "display effect ignored: {}", effect_error);
        }
    }
    oa4::platform::Platform platform({.app_name = "openA4", .headless = o.headless});
    // #453: automated runs never show a window on the desktop (--gpu-shot and --bench-frames keep the GPU renderer).
    const bool automated_window = o.headless || !o.shot.empty() || !o.window_shot.empty() || !o.gpu_shot.empty() ||
                                  !o.game_script.empty() || !o.editor_script.empty() || o.frames != 0 ||
                                  o.bench_frames != 0 || !o.press.empty() || !o.press_window.empty();
    oa4::platform::set_windows_hidden(automated_window);
    // --bench-frames: no vsync, so present measures the work, not the wait for the display.
    oa4::platform::Window window({.title = "OpenA4",
                                  .size = o.window,
                                  .fullscreen = o.fullscreen,
                                  .vsync = o.bench_frames == 0,
                                  .renderer = o.renderer,
                                  .want_effects = o.effect_resolved.enabled(),
                                  .gpu_palette = o.gpu_palette,
                                  .hidden = automated_window,
                                  .icon = window_icon()});
    const bool use_user_dir = !o.headless || !o.user_dir.empty();
    if (o.data.empty() && use_user_dir && oa4::app::has_imported_data(dirs.data)) {
        o.data = dirs.data;
        OA4_LOG_INFO("app", "imported game data in {}", o.data.string());
    }
    if (o.editor && o.data.empty()) {
        bool found = false;
        const oa4::app::Settings settings = oa4::app::load_settings(dirs.config_file(), found);
        return run_editor_mode(o, dirs, window, nullptr, settings.language.value_or(oa4::app::Language::de));
    }

    if (o.data.empty()) {
        // First run (ADR 0018): no imported game yet; a headless run without --frames would wait forever.
        if (o.headless && o.frames == 0) {
            print(stderr, "openA4: no imported game in " + dirs.data.string() + " (use --data or --import)\n");
            return kExitError;
        }
        const oa4::app::ImportScreenResult r = oa4::app::run_import_screen(
            window,
            {.target = dirs.data, .language = first_run_language(dirs), .shot = o.shot, .max_frames = o.frames});
        if (r != oa4::app::ImportScreenResult::imported) {
            return kExitOk;
        }
        o.data = dirs.data;
    }

    std::unique_ptr<LoadedData> data;
    try {
        data = std::make_unique<LoadedData>(o.data);
    } catch (const std::exception& e) {
        OA4_LOG_FATAL("app", "game data in {} cannot be used: {}", o.data.string(), e.what());
        print(stderr, std::string{"openA4: "} + e.what() + "\n");
        if (!o.headless) {
            show_error_screen(window, e.what(), o.frames);
        }
        return kExitError;
    }

    bool found = false;
    oa4::app::Settings settings = oa4::app::load_settings(dirs.config_file(), found);
    if (!found) {
        // First start: the vanilla options of the edition's DIP.DAT (economy.md 13.1).
        if (const auto dip = oa4::app::read_dip_dat(data->game.dip_dat)) {
            settings.messages = dip->messages;
            settings.hour12 = dip->hour12;
            settings.day_night = dip->day_night;
            settings.quick_menu = dip->quick_menu;
        }
        // Monitor best fit (ADR 0007): borderless fullscreen on the current display, widescreen canvas, whole-number
        // zoom. Not with an explicit --window size, and never headless.
        const auto& info = platform.info();
        if (!o.headless && o.window.w == 0 && info.display_width > 0) {
            settings.fullscreen = true;
            settings.zoom = oa4::app::best_fit_zoom(info.display_width, info.display_height);
            OA4_LOG_INFO("app", "first start: monitor {}x{} -> borderless fullscreen, zoom {}", info.display_width,
                         info.display_height, settings.zoom);
            std::string error;
            if (!oa4::app::save_settings(dirs.config_file(), settings, &error)) {
                OA4_LOG_WARN("app", "first-start settings not saved: {}", error);
            }
        }
    }
    // #448: automated runs never open a sound device; players can mute with --mute or "mute" in openA4.json.
    const bool automated = o.headless || !o.shot.empty() || !o.window_shot.empty() || !o.gpu_shot.empty() ||
                           !o.game_script.empty() || !o.editor_script.empty() || o.frames != 0 || o.bench_frames != 0 ||
                           !o.press.empty();
    if (o.mute || settings.mute || automated) {
        oa4::platform::set_audio_silent(true);
        OA4_LOG_INFO("app", "audio: silent (dummy driver, no sound device): {}",
                     o.mute          ? "--mute"
                     : settings.mute ? "setting mute"
                                     : "automated run");
    }
    if (o.classic) {
        // This run only: GameApp never stores Classic. Vanilla rules, no mods, no remake extras (issue #87).
        oa4::app::apply_classic_run(settings);
        OA4_LOG_INFO("app", "Classic: original rules, no mods");
    }
    if (o.zoom != 0) {
        settings.zoom = o.zoom;
    }
    if (o.fullscreen) {
        settings.fullscreen = true;
    }
    if (settings.fullscreen && !o.headless) {
        window.set_fullscreen(true);
    }
    const oa4::app::Language language = settings.language.value_or(data->game.language);
    const auto game_mods = std::make_shared<const oa4::app::GameMods>(
        dirs.mods, language == oa4::app::Language::de ? "de" : "en", settings.mods);
    add_mods(*data, o.data, *game_mods);
    // The editor's saved maps join the Modern new-game list ("Own maps", #416).
    static_cast<void>(oa4::app::add_own_maps(data->game, oa4::editor::editor_dirs(dirs.root).maps));
    static_cast<void>(data->art->set_text_language(language));
    data->art->apply_mods(game_mods.get());  // cosmetic content: the player's current selection (D3 (c))
    if (o.editor) {
        return run_editor_mode(o, dirs, window, data.get(), language);
    }
    // The title menu's map editor returns to the title screen when the editor is closed from its own menu; closing
    // the window (or --frames) ends the program. The title screen starts anew without the command-line start options.
    const float ui_scale = window.ui_scale();
    Options title_opts = o;
    int result = kExitOk;
    for (bool first = true;; first = false) {
        window.set_title("OpenA4");
        window.set_ui_scale(ui_scale);
        Game game(first ? o : title_opts, *data, dirs, settings, game_mods);
        result = game.run(window);
        window.set_system_cursor_visible(true);
        if (result == kExitOk && game.classic_restart_requested()) {
            after.classic_restart = true;
            after.language = language;
            break;
        }
        if (result != kExitOk || !game.editor_requested()) {
            break;
        }
        OA4_LOG_INFO("app", "map editor from the title menu");
        bool back = false;
        result = run_editor_mode(o, dirs, window, data.get(), language, &back);
        if (result != kExitOk || !back) {
            break;
        }
        OA4_LOG_INFO("app", "map editor closed: back to the title screen");
        settings = oa4::app::load_settings(dirs.config_file(), found);  // the editor stores its UI scale there
        if (o.classic) {
            oa4::app::apply_classic_run(settings);
        }
        settings.fullscreen = window.fullscreen();
        title_opts.new_game.clear();
        title_opts.no_intro = true;
        title_opts.load_slot = 0;
        title_opts.press.clear();
        title_opts.press_window.clear();
        title_opts.speed.reset();
        title_opts.save_slot = 0;
        title_opts.shot.clear();
        title_opts.window_shot.clear();
        title_opts.frames = 0;
    }
    return result;
}

// --import: the importer without a window (scripts, installers, tests); exit codes as openA4-cli import.
int run_unattended_import(const Options& o, const oa4::app::UserDirs& dirs) {
    const fs::path target = o.data.empty() ? dirs.data : o.data;
    OA4_LOG_INFO("app", "{}: import of {} source(s) into {}", oa4::version_string(), o.import_sources.size(),
                 target.string());
    const oa4::content::ImportResult result = oa4::content::run_import(
        {.sources = o.import_sources, .target = target, .audio = !o.no_audio}, oa4::content::EditionDb::builtin());
    print(stdout, result.to_json() + "\n");
    switch (result.status) {
        case oa4::content::ImportStatus::ok:
            return kExitOk;
        case oa4::content::ImportStatus::invalid_arguments:
            return kExitUsage;
        case oa4::content::ImportStatus::source_problem:
            return kExitSource;
        case oa4::content::ImportStatus::failed:
            break;
    }
    return kExitError;
}

// KLASSISCH (ui.md 5.3): this program again with --classic, after the log is closed (the new run opens the same
// file). Settings are already stored on every change; Classic itself is not stored, so the next plain start is the
// remake. On failure the log is opened again for the reason and a message box names it.
int restart_in_classic(std::span<const std::string> own_args, const oa4::log::Config& log_config,
                       const AfterGame& after, bool headless) {
    const std::vector<std::string> args = oa4::app::classic_restart_arguments(own_args);
    std::string line;
    for (const std::string& a : args) {
        line += " " + oa4::platform::quote_windows_argument(a);
    }
    OA4_LOG_INFO("app", "restarting in Classic mode: openA4{}", line);
    oa4::log::shutdown();
    std::string error;
    if (oa4::platform::restart_self(args, &error)) {
        return kExitOk;  // Windows: the new process runs; elsewhere execv does not return
    }
    static_cast<void>(oa4::log::init(log_config));
    OA4_LOG_ERROR("app", "restart in Classic mode failed: {}", error);
    print(stderr, "openA4: restart in Classic mode failed: " + error + "\n");
    if (!headless) {
        const bool de = after.language == oa4::app::Language::de;
        static_cast<void>(oa4::platform::show_error_box(
            "OpenA4", de ? "OpenA4 konnte nicht im klassischen Modus neu starten:\n\n" + error +
                               "\n\nStarten Sie OpenA4 \xC3\xBC"
                               "ber die Verkn\xC3\xBCpfung \"OpenA4 Classic\" oder "
                               "mit --classic; KLASSISCH im Titelmen\xC3\xBC startet genau so neu."
                         : "OpenA4 could not restart in Classic mode:\n\n" + error +
                               "\n\nStart OpenA4 with the \"OpenA4 Classic\" shortcut or with --classic; CLASSIC on "
                               "the title menu restarts exactly that way."));
    }
    return kExitError;
}

int run(std::span<const std::string_view> args, std::span<const std::string> own_args, const fs::path& exe_dir) {
    Options o;
    if (const auto stop = parse(args, o)) {
        return *stop;
    }
    const oa4::app::UserDirs dirs = oa4::app::resolve_user_dirs(o.user_dir, exe_dir);
    const bool use_user_dir = !o.headless || !o.user_dir.empty();
    std::string error;
    if (use_user_dir && !oa4::app::ensure_user_dirs(dirs, &error)) {
        print(stderr, "openA4: " + error + "\n");
        return kExitError;
    }
    if (!oa4::log::parse_level_spec(o.log_level, &error)) {
        print(stderr, "openA4: --log-level: " + error + "\n");
        return kExitUsage;
    }
    fs::path log_file = o.log_file;
    if (log_file.empty() && use_user_dir) {
        log_file = dirs.logs / "openA4.log";
    }
    const oa4::log::Config log_config{.levels = o.log_level, .file = log_file, .console = true};
    if (!oa4::log::init(log_config, &error)) {
        print(stderr, "openA4: " + error + "\n");
        return kExitError;
    }
    std::string command_line = "openA4";
    for (const auto arg : args) {
        command_line += " " + std::string{arg};
    }
    fs::path crash_dir = o.crash_dir;
    if (crash_dir.empty()) {
        std::error_code ec;
        crash_dir = use_user_dir ? dirs.crash : fs::temp_directory_path(ec) / "OpenA4" / "crash";
    }
    oa4::crash::install({.report_dir = crash_dir, .app_info = [command_line] {
                             oa4::crash::AppInfo info{{"app", "openA4"}, {"command line", command_line}};
                             for (auto& line : oa4::editor_ui::crash_info()) {
                                 info.push_back(std::move(line));
                             }
                             for (auto& line : oa4::app::mods_crash_info()) {  // M8.12: the game's mods
                                 info.push_back(std::move(line));
                             }
                             return info;
                         }});
    if (o.reset_settings && use_user_dir) {
        const fs::path backup = oa4::app::backup_and_reset_settings(dirs.config_file());
        if (!backup.empty()) {
            print(stderr, "openA4: settings backed up to " + backup.string() + "\n");
        }
    }
    int result = kExitError;
    AfterGame after;
    try {
        result = o.import_sources.empty() ? run_game(o, dirs, command_line, after) : run_unattended_import(o, dirs);
    } catch (const std::exception& e) {
        OA4_LOG_FATAL("app", "openA4 failed: {}", e.what());
        print(stderr, std::string{"openA4: "} + e.what() + "\n");
    }
    if (after.classic_restart) {
        result = restart_in_classic(own_args, log_config, after, o.headless);
    }
    oa4::log::shutdown();
    return result;
}

#ifdef _WIN32
// openA4.exe is a GUI program on Windows (no console window from the Start menu). Started from a console, --help,
// --version and the log still print there; redirected output (pipes, files, tests) works as it is.
void attach_parent_console() {
    const auto valid = [](DWORD id) {
        HANDLE h = GetStdHandle(id);
        return h != nullptr && h != INVALID_HANDLE_VALUE;
    };
    const bool out = valid(STD_OUTPUT_HANDLE);
    const bool err = valid(STD_ERROR_HANDLE);
    if ((out && err) || AttachConsole(ATTACH_PARENT_PROCESS) == 0) {
        return;
    }
    std::FILE* f = nullptr;
    if (!out) {
        static_cast<void>(freopen_s(&f, "CONOUT$", "w", stdout));
    }
    if (!err) {
        static_cast<void>(freopen_s(&f, "CONOUT$", "w", stderr));
    }
}
#endif

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    attach_parent_console();
#endif
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const std::vector<std::string> own_args = oa4::platform::own_arguments(argc, argv);  // UTF-8, for a restart
    std::error_code ec;
    const fs::path exe = argc > 0 ? fs::absolute(fs::path(argv[0]), ec) : fs::path{};
    return run(args, own_args, exe.parent_path());
}
