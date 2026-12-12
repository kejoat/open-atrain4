// openA4-viewer: asset viewer (M2.8). For now (M2.7) it shows a diagnostic test pattern through the platform/render
// core: window, integer scaling per ADR 0007, logical mouse mapping, raw mouse, ImGui overlay, audio test tone.
#include <imgui.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "browser.hpp"
#include "data_set.hpp"
#include "map_viewer.hpp"
#include "mod_assets.hpp"
#include "oa4/core/crash.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/version.hpp"
#include "oa4/platform/audio.hpp"
#include "oa4/platform/events.hpp"
#include "oa4/platform/frame_pacer.hpp"
#include "oa4/platform/platform.hpp"
#include "oa4/platform/window.hpp"
#include "oa4/render/display_effects.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/scaling.hpp"
#include "selftest.hpp"
#include "synthetic_data.hpp"
#include "test_pattern.hpp"
#include "ui_demo.hpp"

namespace {

constexpr int kExitOk = 0;
constexpr int kExitError = 1;
constexpr int kExitUsage = 2;
constexpr std::int32_t kToneRate = 22050;

void print(std::FILE* stream, std::string_view text) {
    static_cast<void>(std::fwrite(text.data(), 1, text.size(), stream));
}

void print_usage(std::FILE* stream) {
    print(
        stream,
        "usage: openA4-viewer [--data <folder>] [options]\n"
        "       openA4-viewer --map <folder> --exe <_.EXE> [--game <dir>] [--view x,y] [--hour h] [--classic]\n"
        "                     [--extras] [options]\n"
        "       openA4-viewer --selftest-load-all --data <folder>\n"
        "       openA4-viewer --version | --help\n"
        "\n"
        "With --data: asset browser for an imported data folder or a plain game folder (images, sprites, fonts,\n"
        "texts, sounds). Keys: Esc quit, F11 fullscreen; the rest is mouse and the panel on the left.\n"
        "With --map: the map screen of a map/save folder (frame, full-size map view, palette by date and hour); a\n"
        "wider window shows more map. Keys: Right Shift + arrows/Home/PgUp/End/PgDn scroll, arrows move the cursor,\n"
        "F1 overlay, F2 Classic 640x480, F3 remake extras, F11 fullscreen, Esc quit.\n"
        "Without --data and --map: a test pattern for the platform/render core (window, scaling, mouse, ImGui, "
        "audio).\n"
        "Keys: Esc quit, T test tone, R raw (relative) mouse on/off, F11 fullscreen.\n"
        "\n"
        "options:\n"
        "  --data <folder>     imported data folder (<folder>/editions/<id>/files, audio) or plain game folder\n"
        "  --map <folder>      map or save folder (MB.DAT, MR.DAT, ...): map view mode\n"
        "  --exe <_.EXE>       the unpatched German CD _.EXE (map view tables; needed with --map)\n"
        "  --game <dir>        game folder with TILE.DAT, T01..T08.X32, MT.X32, TV.DAT, PLT1..3.COL, MENU*.256,\n"
        "                      A4.FMT and the fonts (default: folder of --exe)\n"
        "  --view <x,y>        with --map: first top-left cell (default: the map's own view position)\n"
        "  --hour <h>          with --map: hour 0..23 for the palette and clock (default: the map's hour)\n"
        "  --classic           with --map: start in the Classic 640x480 canvas\n"
        "  --extras            with --map: start with the remake extras on (smooth scrolling, middle-button drag,\n"
        "                      edge scrolling, wheel, satellite approximation)\n"
        "  --shot <file.png>   with --map: write the first frame's canvas to a PNG (game data, keep it out of git)\n"
        "  --selftest-load-all load every asset of --data through the readers, print a summary, exit (no window);\n"
        "                      exit code 1 if anything fails\n"
        "  --export-all <folder>\n"
        "                      render every picture, sprite sheet, font and layout window of --data into PNG files in\n"
        "                      <folder> (no window; the files are game data, keep them out of the repository)\n"
        "  --ui-demo           with --data: title screen, System menu and a message box of the M4 UI layer\n"
        "                      (Classic 640x480; mouse, arrow keys, Enter, Esc / right click)\n"
        "  --ui-dump <folder>  with --data: render the UI scenes into PNG files (no window; game data, keep out of "
        "git)\n"
        "  --write-synthetic-data <folder>\n"
        "                      write a tiny made-up data folder (smoke tests) and exit\n"
        "  --mods-dir <folder> with --data: load the mods in <folder> and show their replaced pictures, sprites,\n"
        "                      palettes, fonts, sounds and texts (docs/modding/assets.md)\n"
        "  --enable <id>       with --mods-dir: load only these mods, in this order (repeatable; default: all)\n"
        "  --write-synthetic-mod <folder>\n"
        "                      write a made-up mod for the synthetic data folder (smoke tests) and exit\n"
        "  --log-level <spec>  log levels, e.g. \"info,platform=debug,sdl=trace\" (default: OPENA4_LOG, then the\n"
        "                      build default: info for release, debug for debug builds)\n"
        "  --log-file <path>   also write a rotating log file\n"
        "  --crash-dir <dir>   folder for crash reports (default: the log file's folder, else <temp>/OpenA4/crash)\n"
        "  --frames <n>        exit after n frames (smoke tests)\n"
        "  --window <w>x<h>    window size in points (default: automatic)\n"
        "  --fps <n>           frame rate limit (default 60, 0 = vsync only)\n"
        "  --no-vsync          do not wait for the display refresh\n"
        "  --renderer <r>      gpu (default: SDL GPU driver, palette lookup in a shader, #461; falls back by itself),\n"
        "                      auto (SDL's default order), compatible, software\n"
        "  --headless          dummy video/audio drivers and software rendering (CI, no display)\n"
        "  --mute              open no sound device (dummy driver); also OA4_MUTE=1, always on with "
        "--headless/--frames\n"
        "  --crt               display effect (GPU renderer), the same as openA4 --crt (#442)\n"
        "  --curvature <0..100> barrel curvature of the effect; the mouse maps through it\n"
        "  --gpu-shot <png>    hidden window, GPU renderer: write the last frame as the GPU drew it (browser mode, "
        "needs\n"
        "                      --frames)\n"
        "  --tone              play the test tone at start\n");
}

struct Options {
    std::string log_level;
    std::filesystem::path log_file;
    std::filesystem::path crash_dir;
    std::filesystem::path data;  // browser mode when set
    std::filesystem::path map;   // map view mode when set
    std::filesystem::path exe;
    std::filesystem::path game;
    std::optional<oa4::render::Point> view;
    std::optional<int> hour;
    bool classic = false;
    bool extras = false;
    std::filesystem::path shot;
    oa4::render::Size window{};
    std::filesystem::path write_synthetic;
    std::filesystem::path write_synthetic_mod;
    std::filesystem::path mods_dir;
    std::vector<std::string> enable;
    std::filesystem::path export_all;
    std::filesystem::path ui_dump;
    bool ui_demo = false;
    bool selftest = false;
    std::uint64_t frames = 0;  // 0 = until closed
    std::int32_t fps = 60;
    bool vsync = true;
    oa4::platform::RendererChoice renderer = oa4::platform::RendererChoice::gpu;
    bool headless = false;
    bool mute = false;
    bool tone = false;
    oa4::render::EffectSpec effect;  // --crt, --curvature (#442)
    bool effect_given = false;
    std::filesystem::path gpu_shot;
};

// Accepts "--name value" and "--name=value". Returns true if `arg` was this option.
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

// Returns an exit code if the program should stop (help, version, usage error).
std::optional<int> parse(std::span<const std::string_view> args, Options& options) {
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
        std::string value;
        std::string error;
        if (arg == "--headless") {
            options.headless = true;
        } else if (arg == "--no-vsync") {
            options.vsync = false;
        } else if (take_option("--renderer", args, i, value, error)) {
            using oa4::platform::RendererChoice;
            if (value == "auto") {
                options.renderer = RendererChoice::automatic;
            } else if (value == "gpu") {
                options.renderer = RendererChoice::gpu;
            } else if (value == "compatible") {
                options.renderer = RendererChoice::compatible;
            } else if (value == "software") {
                options.renderer = RendererChoice::software;
            } else if (error.empty()) {
                error = "--renderer needs auto, gpu, compatible or software, got '" + value + "'";
            }
        } else if (arg == "--mute") {
            options.mute = true;
        } else if (arg == "--tone") {
            options.tone = true;
        } else if (arg == "--crt") {
            options.effect.preset = "crt";
            options.effect_given = true;
        } else if (take_option("--curvature", args, i, value, error)) {
            int pct = 0;
            if (error.empty() && (!parse_number(value, pct) || pct < 0 || pct > 100)) {
                error = "--curvature needs a number 0..100, got '" + value + "'";
            }
            options.effect.curvature = pct;
            options.effect_given = true;
        } else if (take_option("--gpu-shot", args, i, value, error)) {
            options.gpu_shot = std::filesystem::path{value};
        } else if (arg == "--ui-demo") {
            options.ui_demo = true;
        } else if (take_option("--ui-dump", args, i, value, error)) {
            options.ui_dump = std::filesystem::path{value};
        } else if (arg == "--selftest-load-all") {
            options.selftest = true;
        } else if (take_option("--map", args, i, value, error)) {
            options.map = std::filesystem::path{value};
        } else if (take_option("--exe", args, i, value, error)) {
            options.exe = std::filesystem::path{value};
        } else if (take_option("--game", args, i, value, error)) {
            options.game = std::filesystem::path{value};
        } else if (take_option("--view", args, i, value, error)) {
            const auto comma = value.find(',');
            oa4::render::Point p{};
            if (error.empty() &&
                (comma == std::string::npos || !parse_number(std::string_view{value}.substr(0, comma), p.x) ||
                 !parse_number(std::string_view{value}.substr(comma + 1), p.y) || p.x < 0 || p.x > 127 || p.y < 0 ||
                 p.y > 127)) {
                error = "--view needs two cell numbers 0..127 as x,y, got '" + value + "'";
            }
            options.view = p;
        } else if (take_option("--hour", args, i, value, error)) {
            int h = 0;
            if (error.empty() && (!parse_number(value, h) || h < 0 || h > 23)) {
                error = "--hour needs a number 0..23, got '" + value + "'";
            }
            options.hour = h;
        } else if (take_option("--shot", args, i, value, error)) {
            options.shot = std::filesystem::path{value};
        } else if (take_option("--window", args, i, value, error)) {
            const auto x = value.find('x');
            oa4::render::Size size{};
            if (error.empty() &&
                (x == std::string::npos || !parse_number(std::string_view{value}.substr(0, x), size.w) ||
                 !parse_number(std::string_view{value}.substr(x + 1), size.h) || size.w < 64 || size.h < 64 ||
                 size.w > 16384 || size.h > 16384)) {
                error = "--window needs a size like 1280x720 (64..16384), got '" + value + "'";
            }
            options.window = size;
        } else if (arg == "--classic") {
            options.classic = true;
        } else if (arg == "--extras") {
            options.extras = true;
        } else if (take_option("--data", args, i, value, error)) {
            options.data = std::filesystem::path{value};
        } else if (take_option("--export-all", args, i, value, error)) {
            options.export_all = std::filesystem::path{value};
        } else if (take_option("--write-synthetic-data", args, i, value, error)) {
            options.write_synthetic = std::filesystem::path{value};
        } else if (take_option("--write-synthetic-mod", args, i, value, error)) {
            options.write_synthetic_mod = std::filesystem::path{value};
        } else if (take_option("--mods-dir", args, i, value, error)) {
            options.mods_dir = std::filesystem::path{value};
        } else if (take_option("--enable", args, i, value, error)) {
            options.enable.push_back(value);
        } else if (take_option("--log-level", args, i, value, error)) {
            options.log_level = value;
        } else if (take_option("--log-file", args, i, value, error)) {
            options.log_file = std::filesystem::path{value};
        } else if (take_option("--crash-dir", args, i, value, error)) {
            options.crash_dir = std::filesystem::path{value};
        } else if (take_option("--frames", args, i, value, error)) {
            if (error.empty() && !parse_number(value, options.frames)) {
                error = "--frames needs a non-negative number, got '" + value + "'";
            }
        } else if (take_option("--fps", args, i, value, error)) {
            if (error.empty() && (!parse_number(value, options.fps) || options.fps < 0 || options.fps > 1000)) {
                error = "--fps needs a number 0..1000, got '" + value + "'";
            }
        } else {
            error = "unknown option '" + std::string{arg} + "'";
        }
        if (!error.empty()) {
            print(stderr, "openA4-viewer: " + error + "\n");
            print_usage(stderr);
            return kExitUsage;
        }
    }
    return std::nullopt;
}

std::filesystem::path crash_dir_for(const Options& options) {
    if (!options.crash_dir.empty()) {
        return options.crash_dir;
    }
    if (options.log_file.has_parent_path()) {
        return options.log_file.parent_path();
    }
    if (!options.log_file.empty()) {
        return std::filesystem::current_path();
    }
    std::error_code ec;
    const auto temp = std::filesystem::temp_directory_path(ec);
    return ec ? std::filesystem::path{"crash"} : temp / "OpenA4" / "crash";
}

// Everything the diagnostics panel shows or changes.
struct State {
    oa4::render::ScalingSettings scaling;
    oa4::render::Presentation presentation;
    oa4::render::Point mouse_window{};   // last absolute position, window pixels
    oa4::render::Point mouse_logical{};  // cursor in canvas pixels (game-drawn)
    double raw_x = 0;                    // relative mode: sub-pixel remainder of the raw deltas
    double raw_y = 0;
    double raw_total_x = 0;  // sum of raw deltas since start (diagnostics)
    double raw_total_y = 0;
    bool relative = false;
    bool vsync = true;
    float volume = 0.5F;
    bool running = true;
};

void play_tone(oa4::platform::AudioOutput* audio, const std::vector<std::int16_t>& tone) {
    if (audio == nullptr) {
        OA4_LOG_WARN("viewer", "test tone requested, but there is no audio output");
        return;
    }
    audio->play(tone, {.sample_rate = kToneRate, .channels = 1});
}

void handle_event(const oa4::platform::Event& event, State& state, oa4::platform::Window& window,
                  oa4::platform::AudioOutput* audio, const std::vector<std::int16_t>& tone) {
    using namespace oa4::platform;
    OA4_LOG_TRACE("viewer", "event: {}", describe(event));
    if (std::holds_alternative<QuitEvent>(event)) {
        OA4_LOG_INFO("viewer", "quit requested");
        state.running = false;
    } else if (const auto* key = std::get_if<KeyEvent>(&event); key != nullptr && key->down && !key->repeat) {
        if (window.ui_wants_keyboard()) {
            return;
        }
        if (key->keycode == keys::escape) {
            state.running = false;
        } else if (key->keycode == keys::ascii('t')) {
            play_tone(audio, tone);
        } else if (key->keycode == keys::ascii('r')) {
            state.relative = !state.relative;
            if (!window.set_relative_mouse(state.relative)) {
                state.relative = window.relative_mouse();
            }
        } else if (key->keycode == keys::f11) {
            window.set_fullscreen(!window.fullscreen());
        }
    } else if (const auto* motion = std::get_if<MouseMotionEvent>(&event); motion != nullptr) {
        state.mouse_window = {static_cast<std::int32_t>(std::floor(motion->x)),
                              static_cast<std::int32_t>(std::floor(motion->y))};
        if (state.relative) {
            // Raw counts move the game-drawn cursor 1:1 in canvas pixels (sensitivity setting comes later).
            state.raw_total_x += motion->dx;
            state.raw_total_y += motion->dy;
            state.raw_x += motion->dx;
            state.raw_y += motion->dy;
            const double wx = std::trunc(state.raw_x);
            const double wy = std::trunc(state.raw_y);
            state.raw_x -= wx;
            state.raw_y -= wy;
            state.mouse_logical = oa4::render::clamp_to_logical(
                state.presentation, {state.mouse_logical.x + static_cast<std::int32_t>(wx),
                                     state.mouse_logical.y + static_cast<std::int32_t>(wy)});
        } else {
            state.mouse_logical = oa4::render::window_to_logical(state.presentation, state.mouse_window);
        }
    } else if (const auto* win = std::get_if<WindowEvent>(&event); win != nullptr) {
        OA4_LOG_DEBUG("viewer", "{}", describe(event));
    }
}

void draw_panel(State& state, const oa4::platform::Window& window, const oa4::platform::Platform& platform,
                const oa4::platform::FramePacer& pacer, oa4::platform::AudioOutput* audio,
                const std::vector<std::int16_t>& tone, bool& vsync_changed) {
    const auto& p = state.presentation;
    const oa4::render::Size px = window.pixel_size();
    const oa4::render::Size pt = window.size();
    ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_FirstUseEver);
    ImGui::Begin("Diagnostics");
    ImGui::Text("%s", std::string{oa4::version_string()}.c_str());
    ImGui::Text("video %s, renderer %s", platform.info().video_driver.c_str(), window.renderer_info().name.c_str());
    ImGui::Separator();
    ImGui::Text("window %d x %d px (%d x %d pt, density %.2f)", px.w, px.h, pt.w, pt.h,
                static_cast<double>(window.pixel_density()));
    ImGui::Text("canvas %d x %d, scale k = %d%s", p.logical.w, p.logical.h, p.scale, p.smooth ? " (smooth fit)" : "");
    ImGui::Text("dest %d,%d %d x %d", p.dest.x, p.dest.y, p.dest.w, p.dest.h);
    ImGui::Text("mouse window %d,%d -> canvas %d,%d", state.mouse_window.x, state.mouse_window.y, state.mouse_logical.x,
                state.mouse_logical.y);
    ImGui::Text("raw mouse %s, total delta %.0f, %.0f", state.relative ? "on (R)" : "off (R)", state.raw_total_x,
                state.raw_total_y);
    ImGui::Text("%.1f fps, %.2f ms/frame, frame %llu", pacer.fps(), pacer.frame_ms(),
                static_cast<unsigned long long>(pacer.frames()));
    ImGui::Separator();
    int mode = static_cast<int>(state.scaling.mode);
    ImGui::Combo("aspect", &mode, "native\0ratio 4:3\0fixed 640x480\0fit 640x480\0");
    state.scaling.mode = static_cast<oa4::render::AspectMode>(mode);
    ImGui::SliderInt("zoom (0 = auto)", &state.scaling.zoom, 0, 8);
    vsync_changed = ImGui::Checkbox("vsync", &state.vsync);
    if (audio != nullptr) {
        if (ImGui::SliderFloat("volume", &state.volume, 0.0F, 1.0F)) {
            audio->set_volume(state.volume);
        }
        if (ImGui::Button("test tone (T)")) {
            play_tone(audio, tone);
        }
    } else {
        ImGui::TextUnformatted("no audio output");
    }
    ImGui::End();
}

int run_viewer(const Options& options, const std::string& command_line) {
    OA4_LOG_SCOPE("run_viewer", "headless={} frames={} fps={}", options.headless, options.frames, options.fps);
    OA4_LOG_INFO("viewer", "{} starting: {}", oa4::version_string(), command_line);
    oa4::platform::Platform platform({.app_name = "openA4-viewer", .headless = options.headless});
    if (options.mute || options.frames != 0) {
        oa4::platform::set_audio_silent(true);  // #448: scripted runs never open a sound device
    }
    // #453: scripted runs (--headless, --frames, --shot, --gpu-shot) never show a window on the desktop.
    oa4::platform::set_windows_hidden(options.headless || options.frames != 0 || !options.shot.empty() ||
                                      !options.gpu_shot.empty());
    oa4::render::DisplayEffect effect;
    if (options.effect_given && !options.headless) {
        std::string effect_error;
        if (const auto resolved = oa4::render::resolve_effect(options.effect, &effect_error)) {
            effect = *resolved;
        } else {
            OA4_LOG_WARN("viewer", "display effect ignored: {}", effect_error);
        }
    }
    const bool browser_mode = !options.data.empty();
    oa4::platform::Window window({.title = "OpenA4 viewer",
                                  .size = options.window.w > 0 ? options.window
                                          : browser_mode       ? oa4::render::Size{1400, 800}
                                                               : oa4::render::Size{},
                                  .vsync = options.vsync,
                                  .renderer = options.gpu_shot.empty() ? options.renderer
                                                                       : oa4::platform::RendererChoice::gpu,
                                  .want_effects = effect.enabled(),
                                  .hidden = !options.gpu_shot.empty()});
    if (effect.enabled()) {
        window.set_display_effect(effect);
    }

    std::optional<oa4::platform::AudioOutput> audio;
    try {
        audio.emplace(oa4::platform::AudioFormat{.sample_rate = kToneRate, .channels = 1});
    } catch (const oa4::platform::PlatformError& e) {
        OA4_LOG_WARN("viewer", "continuing without sound: {}", e.what());
    }
    if (!options.map.empty()) {
        const auto frames = oa4::viewer::run_map_viewer(window,
                                                        {.map = options.map,
                                                         .exe = options.exe,
                                                         .game = options.game,
                                                         .cell = options.view,
                                                         .hour = options.hour,
                                                         .classic = options.classic,
                                                         .extras = options.extras,
                                                         .shot = options.shot},
                                                        options.frames, options.fps);
        OA4_LOG_INFO("viewer", "map screen presented {} frames", frames);
        return kExitOk;
    }
    if (browser_mode && options.ui_demo) {
        const auto frames = oa4::viewer::run_ui_demo(window, options.data, options.frames, options.fps);
        OA4_LOG_INFO("viewer", "ui demo presented {} frames", frames);
        return kExitOk;
    }
    if (browser_mode) {
        const oa4::viewer::DataSet data = oa4::viewer::DataSet::scan(options.data);
        const auto mods = oa4::viewer::make_mod_assets(data, options.mods_dir, options.enable);
        oa4::viewer::Browser browser(data, audio ? &*audio : nullptr, mods.get());
        const auto frames = browser.run(window, options.frames, options.fps, options.gpu_shot);
        OA4_LOG_INFO("viewer", "browser presented {} frames", frames);
        return kExitOk;
    }
    const std::vector<std::int16_t> tone = oa4::viewer::make_tone(kToneRate, 440.0, 0.4, 0.5);
    State state;
    state.vsync = options.vsync;
    if (audio) {
        audio->set_volume(state.volume);
    }
    if (options.tone) {
        play_tone(audio ? &*audio : nullptr, tone);
    }

    const oa4::formats::Palette palette = oa4::viewer::palette_332();
    oa4::render::Framebuffer8 canvas;
    oa4::platform::FramePacer pacer(options.fps);
    oa4::render::Presentation logged{};
    std::uint64_t frame = 0;

    while (state.running) {
        state.presentation = oa4::render::compute_presentation(window.pixel_size(), state.scaling);
        state.presentation.curvature = window.effect_status().curvature;
        while (auto event = window.poll_event()) {
            handle_event(*event, state, window, audio ? &*audio : nullptr, tone);
        }
        state.presentation = oa4::render::compute_presentation(window.pixel_size(), state.scaling);
        state.presentation.curvature = window.effect_status().curvature;  // #442
        const auto& p = state.presentation;
        if (p != logged) {
            OA4_LOG_INFO("viewer", "presentation: window {}x{} px, mode {}, canvas {}x{}, k={}, dest {},{} {}x{}",
                         window.pixel_size().w, window.pixel_size().h, oa4::render::to_string(state.scaling.mode),
                         p.logical.w, p.logical.h, p.scale, p.dest.x, p.dest.y, p.dest.w, p.dest.h);
            logged = p;
        }
        if (canvas.size() != p.logical) {
            canvas.resize(p.logical);
            state.mouse_logical = oa4::render::clamp_to_logical(p, state.mouse_logical);
        }
        oa4::viewer::draw_test_pattern(canvas, state.mouse_logical);

        window.begin_ui_frame();
        bool vsync_changed = false;
        draw_panel(state, window, platform, pacer, audio ? &*audio : nullptr, tone, vsync_changed);
        if (vsync_changed) {
            window.set_vsync(state.vsync);
        }
        window.present_indexed({.pixels = &canvas, .base = &palette}, p);

        ++frame;
        if (options.frames != 0 && frame >= options.frames) {
            OA4_LOG_INFO("viewer", "stopping after {} frames (--frames)", frame);
            break;
        }
        pacer.wait();
    }
    OA4_LOG_INFO("viewer", "presented {} frames, last measured {:.1f} fps", frame, pacer.fps());
    return kExitOk;
}

int run(std::span<const std::string_view> args) {
    Options options;
    if (const auto stop = parse(args, options)) {
        return *stop;
    }
    std::string error;
    if (!oa4::log::parse_level_spec(options.log_level, &error)) {
        print(stderr, "openA4-viewer: --log-level: " + error + "\n");
        return kExitUsage;
    }
    if (!oa4::log::init({.levels = options.log_level, .file = options.log_file, .console = true}, &error)) {
        print(stderr, "openA4-viewer: " + error + "\n");
        return kExitError;
    }
    std::string command_line = "openA4-viewer";
    for (const auto arg : args) {
        command_line += " " + std::string{arg};
    }
    oa4::crash::install({.report_dir = crash_dir_for(options), .app_info = [command_line] {
                             return oa4::crash::AppInfo{{"app", "openA4-viewer"}, {"command line", command_line}};
                         }});

    int result = kExitError;
    try {
        if (!options.write_synthetic.empty() || !options.write_synthetic_mod.empty()) {
            if (!options.write_synthetic.empty()) {
                oa4::viewer::write_synthetic_data(options.write_synthetic);
            }
            if (!options.write_synthetic_mod.empty()) {
                oa4::viewer::write_synthetic_mod(options.write_synthetic_mod);
            }
            result = kExitOk;
        } else if (!options.ui_dump.empty()) {
            if (options.data.empty()) {
                print(stderr, "openA4-viewer: --ui-dump needs --data <folder>\n");
                result = kExitUsage;
            } else {
                const std::size_t written = oa4::viewer::dump_ui_scenes(options.data, options.ui_dump);
                print(stdout, std::to_string(written) + " files written\n");
                result = kExitOk;
            }
        } else if (options.ui_demo && options.data.empty()) {
            print(stderr, "openA4-viewer: --ui-demo needs --data <folder>\n");
            result = kExitUsage;
        } else if (!options.export_all.empty()) {
            if (options.data.empty()) {
                print(stderr, "openA4-viewer: --export-all needs --data <folder>\n");
                result = kExitUsage;
            } else {
                const oa4::viewer::DataSet data = oa4::viewer::DataSet::scan(options.data);
                const auto mods = oa4::viewer::make_mod_assets(data, options.mods_dir, options.enable);
                oa4::viewer::Browser browser(data, nullptr, mods.get());
                std::size_t failed = 0;
                const std::size_t written = browser.export_all(options.export_all, failed);
                print(stdout, std::to_string(written) + " files written, " + std::to_string(failed) + " failed\n");
                result = failed == 0 ? kExitOk : kExitError;
            }
        } else if (!options.map.empty() && options.exe.empty()) {
            print(stderr, "openA4-viewer: --map needs --exe <_.EXE> (the map view tables)\n");
            result = kExitUsage;
        } else if (options.selftest) {
            if (options.data.empty()) {
                print(stderr, "openA4-viewer: --selftest-load-all needs --data <folder>\n");
                result = kExitUsage;
            } else {
                result = oa4::viewer::run_selftest_command(options.data, options.mods_dir, options.enable);
            }
        } else {
            result = run_viewer(options, command_line);
        }
    } catch (const std::exception& e) {
        OA4_LOG_FATAL("viewer", "viewer failed: {}", e.what());
    }
    oa4::log::shutdown();
    return result;
}

}  // namespace

int main(int argc, char** argv) {
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    return run(args);
}
