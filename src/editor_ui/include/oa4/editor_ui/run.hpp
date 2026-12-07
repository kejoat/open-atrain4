#pragma once
// The editor's main loop in an existing window (openA4 --editor, or the title menu's "map editor" entry): events,
// the shell's ImGui frame, the map picture through the palette, presentation, autosave.
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "oa4/editor_ui/shell.hpp"

namespace oa4::platform {
class Window;
}

namespace oa4::editor_ui {

struct RunOptions {
    std::filesystem::path open{};     // map/save folder to open; empty = a new blank map
    std::filesystem::path save_as{};  // after the last frame: Save as into this folder (smoke tests)
    // #242: steps of script.hpp, run before the frames they ask for; the run ends with the script (or at `frames`);
    // a failing step ends it with exit code 1.
    std::filesystem::path script{};
    // Screenshots (openA4 --shot / --window-shot, issue #171): the last frame's map picture (the editor's 8-bit canvas
    // through its palette) and the whole window as shown, panels included (only with `frames`: it is read back while
    // the last frame is presented).
    std::filesystem::path shot{};
    std::filesystem::path window_shot{};
    std::uint64_t frames = 0;  // stop after n frames (0 = until closed)
    std::int32_t fps = 60;
    bool headless = false;  // no frame limit
    // Set to true when the editor's own Close/Quit ended the loop (not the window's close button and not --frames):
    // a caller that started the editor from the title screen returns there then.
    bool* closed_by_user = nullptr;
};

// Exit code: 0, or 1 when the folder cannot be opened or the final Save as fails.
[[nodiscard]] int run_editor(platform::Window& window, const EditorResources& resources, const EditorConfig& config,
                             const RunOptions& options);

// Crash-report lines of the running editor (empty when none runs).
[[nodiscard]] std::vector<std::pair<std::string, std::string>> crash_info();

}  // namespace oa4::editor_ui
