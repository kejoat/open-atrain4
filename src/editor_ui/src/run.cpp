#include "oa4/editor_ui/run.hpp"

#include <imgui.h>

#include <atomic>
#include <chrono>
#include <variant>

#include "oa4/core/log.hpp"
#include "oa4/editor_ui/ui_scale.hpp"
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

    platform::FramePacer pacer(o.headless ? 0 : o.fps);
    render::Rgba32Image rgba;
    std::uint64_t frame = 0;
    bool running = true;
    while (running && !shell.quit_requested()) {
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
        const render::Presentation where = render::compute_presentation(window.pixel_size(), scaling);
        window.begin_ui_frame();
        shell.frame(where);
        render::to_rgba32(shell.framebuffer(), resources.palette, rgba);
        window.present(rgba, where);
        shell.autosave_tick(std::chrono::steady_clock::now());
        ++frame;
        if (o.frames != 0 && frame >= o.frames) {
            OA4_LOG_INFO("editor.ui", "stopping after {} frames (--frames)", frame);
            break;
        }
        pacer.wait();
    }
    if (o.closed_by_user != nullptr) {
        *o.closed_by_user = running && shell.quit_requested();
    }
    int result = 0;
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
