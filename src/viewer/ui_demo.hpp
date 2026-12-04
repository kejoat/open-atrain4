#pragma once
// `openA4-viewer --ui-demo`: the title screen with the System menu and a sample message box (M4 UI layer), clickable
// with mouse and keyboard; `--ui-dump <folder>` renders the same scenes headless into PNG files (local pixel checks
// against raw captures; the files are game data and must stay out of the repository).
#include <cstdint>
#include <filesystem>

#include "oa4/platform/window.hpp"

namespace oa4::viewer {

// Throws std::exception (missing files are named in the message).
std::uint64_t run_ui_demo(platform::Window& window, const std::filesystem::path& data, std::uint64_t max_frames,
                          std::int32_t fps);
// Returns the number of files written.
std::size_t dump_ui_scenes(const std::filesystem::path& data, const std::filesystem::path& out_dir);

}  // namespace oa4::viewer
