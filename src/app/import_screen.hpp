#pragma once
// The first-run import screen of openA4 (ADR 0018): shown when the player data folder holds no imported game. Dear
// ImGui, not an original window: the original's fonts and windows are part of the data that is not imported yet.
// Logic and texts: oa4/app/first_run.hpp.
#include <cstdint>
#include <filesystem>

#include "oa4/app/texts.hpp"

namespace oa4::platform {
class Window;
}

namespace oa4::app {

struct ImportScreenConfig {
    std::filesystem::path target;  // data folder to import into
    Language language = Language::en;
    std::filesystem::path shot;    // --shot: the last frame (with --frames) as a PNG
    std::uint64_t max_frames = 0;  // 0 = until the player starts the game or closes the window (--frames)
};

enum class ImportScreenResult : std::uint8_t {
    imported,  // the data folder now holds a finished import: start the game
    closed,    // the player closed the window (or --frames ran out)
};

[[nodiscard]] ImportScreenResult run_import_screen(platform::Window& window, const ImportScreenConfig& config);

}  // namespace oa4::app
