#include "oa4/editor_ui/run.hpp"

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "oa4/core/log.hpp"
#include "oa4/editor_ui/script.hpp"
#include "oa4/editor_ui/ui_scale.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/platform/events.hpp"
#include "oa4/platform/frame_pacer.hpp"
#include "oa4/platform/window.hpp"
#include "oa4/render/scaling.hpp"

namespace oa4::editor_ui {

namespace {

std::atomic<const EditorShell*> g_shell{nullptr};  // for the crash report

struct ShellRegistration {
    explicit ShellRegistration(const EditorShell& shell) { g_shell.store(&shell); }
    ShellRegistration(const ShellRegistration&) = delete;
    ShellRegistration& operator=(const ShellRegistration&) = delete;
    ShellRegistration(ShellRegistration&&) = delete;
    ShellRegistration& operator=(ShellRegistration&&) = delete;
    ~ShellRegistration() { g_shell.store(nullptr); }
};

// Screenshot as PNG; logs and returns false when it cannot be written.
bool write_png(const std::filesystem::path& path, const render::Rgba32Image& img, std::string_view what) {
    try {
        formats::write_png_rgba(path, static_cast<std::uint32_t>(img.size.w), static_cast<std::uint32_t>(img.size.h),
                                img.bytes);
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("editor.ui", "{} {}x{} not written to {}: {}", what, img.size.w, img.size.h, log::path_str(path),
                      e.what());
        return false;
    }
    OA4_LOG_INFO("editor.ui", "last frame ({}) {}x{} written to {}", what, img.size.w, img.size.h, log::path_str(path));
    return true;
}

// Script host of the loop (#242): frames to wait and the screenshots to take after the next frame.
class LoopHost final : public ScriptHost {
public:
    explicit LoopHost(bool can_grab_window) : can_grab_window_(can_grab_window) {}
    void wait_frames(std::uint64_t n) override { wait_ += n; }
    bool shot(const std::filesystem::path& file, bool window) override {
        if (window && !can_grab_window_) {
            return false;
        }
        (window ? window_shot_ : map_shot_) = file;
        // One frame lets the panels settle on the steps so far (ImGui builds a panel from last frame's state), the
        // picture is written in the next one: a final shot needs no "frames" step before it.
        wait_ += 2;
        return true;
    }
    std::uint64_t wait_ = 0;
    std::filesystem::path map_shot_{};
    std::filesystem::path window_shot_{};

private:
    bool can_grab_window_;
};

}  // namespace

std::vector<std::pair<std::string, std::string>> crash_info() {
    const EditorShell* shell = g_shell.load();
    return shell != nullptr ? shell->crash_info() : std::vector<std::pair<std::string, std::string>>{};
}

int run_editor(platform::Window& window, const EditorResources& resources, const EditorConfig& config,
               const RunOptions& o) {
    OA4_LOG_SCOPE("run_editor", "open={} frames={} headless={}", log::path_str(o.open), o.frames, o.headless);
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    EditorShell shell(resources, config);
    const ShellRegistration registration(shell);
    if (o.open.empty()) {
        shell.new_blank();
    } else if (!shell.open(o.open)) {
        OA4_LOG_ERROR("editor.ui", "{}: {}", log::path_str(o.open), shell.status());
        return 1;
    }
    window.set_title(tr(Str::app_title, config.lang) + std::string{" - OpenA4"});
    shell.set_display_scale(window.display_scale());
    shell.set_display_height(window.display_height_px());

    if (!o.window_shot.empty() && o.frames == 0) {
        OA4_LOG_WARN("editor.ui", "--window-shot {} needs --frames: no window picture is written",
                     log::path_str(o.window_shot));
    }
    std::optional<Script> script;
    if (!o.script.empty()) {
        std::ifstream in(o.script, std::ios::binary);
        if (!in) {
            OA4_LOG_ERROR("editor.script", "script {} cannot be read", log::path_str(o.script));
            return 1;
        }
        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        std::string error;
        script = parse_script(text, error);
        if (!script) {
            OA4_LOG_ERROR("editor.script", "script {}: {}", log::path_str(o.script), error);
            return 1;
        }
        OA4_LOG_INFO("editor.script", "script {}: {} steps", log::path_str(o.script), script->steps.size());
    }
    LoopHost host(true);
    std::size_t next_step = 0;
    int result = 0;

    platform::FramePacer pacer(o.headless ? 0 : o.fps);
    render::Rgba32Image rgba;
    std::uint64_t frame = 0;
    bool running = true;
    while (running && !shell.quit_requested()) {
        // Script steps run between frames, until one asks to wait (frames, shot) or the script ends.
        while (script && host.wait_ == 0 && next_step < script->steps.size() && result == 0) {
            const ScriptStep& step = script->steps[next_step++];
            OA4_LOG_DEBUG("editor.script", "line {}: {}", step.line, step.json.dump(false));
            if (const std::string why = run_script_step(shell, host, step); !why.empty()) {
                OA4_LOG_ERROR("editor.script", "{}:{}: {} -> {}", log::path_str(o.script), step.line,
                              step.json.dump(false), why);
                result = 1;
            }
        }
        if (result != 0 || (script && host.wait_ == 0 && next_step >= script->steps.size())) {
            OA4_LOG_INFO("editor.script", "script ends ({} of {} steps)", next_step, script->steps.size());
            break;
        }
        while (auto e = window.poll_event()) {
            if (std::holds_alternative<platform::QuitEvent>(*e)) {
                running = false;
            } else if (const auto* k = std::get_if<platform::KeyEvent>(&*e); k != nullptr && k->down) {
                if (k->keycode == platform::keys::f11) {
                    window.set_fullscreen(!window.fullscreen());
                } else if ((k->mods & platform::mods::ctrl) != 0) {
                    namespace pk = platform::keys;
                    if (k->keycode == pk::plus || k->keycode == pk::equals || k->keycode == pk::keypad_plus) {
                        shell.step_ui_scale(+1);
                    } else if (k->keycode == pk::minus || k->keycode == pk::keypad_minus) {
                        shell.step_ui_scale(-1);
                    } else if (k->keycode == pk::ascii('0') || k->keycode == pk::keypad_0) {
                        shell.set_ui_scale(kUiScaleAuto);
                    }
                }
            }
        }
        // The display can change (window moved to another monitor); Auto follows it.
        shell.set_display_scale(window.display_scale());
        shell.set_display_height(window.display_height_px());
        if (const float want = static_cast<float>(shell.ui_scale_percent()) / 100.0F; want != window.ui_scale()) {
            window.set_ui_scale(want);
        }
        render::ScalingSettings scaling;
        scaling.mode = render::AspectMode::native;
        render::Presentation where = render::compute_presentation(window.pixel_size(), scaling);
        where.curvature = window.effect_status().curvature;  // the mouse maps through the same warp (#442)
        window.begin_ui_frame();
        shell.frame(where);
        if (!o.window_shot.empty() && o.frames != 0 && frame + 1 == o.frames) {
            window.grab_next_frame(
                [path = o.window_shot](const render::Rgba32Image& img) { write_png(path, img, "window"); });
        }
        const bool shot_frame = host.wait_ <= 1;  // the last of the frames a shot step asked for
        if (shot_frame && !host.map_shot_.empty()) {
            render::to_rgba32(shell.framebuffer(), resources.palette, rgba);
            if (!write_png(host.map_shot_, rgba, "map picture")) {
                result = 1;
            }
            host.map_shot_.clear();
        }
        if (shot_frame && !host.window_shot_.empty()) {
            window.grab_next_frame([path = std::move(host.window_shot_)](const render::Rgba32Image& img) {
                write_png(path, img, "window");
            });
            host.window_shot_.clear();
        }
        // The palette lookup runs on the GPU where it can (#461); the picture is the same as to_rgba32's.
        window.present_indexed({.pixels = &shell.framebuffer(), .base = &resources.palette}, where);
        host.wait_ -= std::min<std::uint64_t>(host.wait_, 1);
        shell.autosave_tick(std::chrono::steady_clock::now());
        ++frame;
        if (o.frames != 0 && frame >= o.frames) {
            OA4_LOG_INFO("editor.ui", "stopping after {} frames (--frames)", frame);
            break;
        }
        pacer.wait();
    }
    if (o.closed_by_user != nullptr) {
        *o.closed_by_user = running && shell.to_title();
    }
    if (!o.shot.empty()) {
        render::to_rgba32(shell.framebuffer(), resources.palette, rgba);
        if (!write_png(o.shot, rgba, "map picture")) {
            result = 1;
        }
    }
    if (!o.save_as.empty() && !shell.save_as(o.save_as)) {
        result = 1;
    }
    if (const editor::Document* doc = shell.document(); doc != nullptr && doc->dirty()) {
        OA4_LOG_WARN("editor.ui", "editor closed with unsaved changes in '{}' (the autosave keeps the last state)",
                     doc->name());
    }
    OA4_LOG_INFO("editor.ui", "editor ends after {} frames", frame);
    return result;
}

}  // namespace oa4::editor_ui
