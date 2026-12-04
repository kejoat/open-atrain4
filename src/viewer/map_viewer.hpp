#pragma once
// Map mode of openA4-viewer (M3.5): the original's full-size map view in the Classic 640x480 canvas, scrolled by
// whole cells with the arrow keys or by dragging with the left mouse button. M3.6 adds the real camera and
// widescreen.
#include <cstdint>
#include <filesystem>

#include "oa4/platform/window.hpp"

namespace oa4::viewer {

struct MapViewerOptions {
    std::filesystem::path map;   // map or save folder (MB.DAT ...)
    std::filesystem::path exe;   // unpatched German CD _.EXE (map view tables)
    std::filesystem::path game;  // game folder with TILE.DAT, T0n.X32, MT.X32, TV.DAT, PLT1.COL; empty = exe folder
    std::int32_t cell_x = 8;     // first top-left cell (the Berlin start position)
    std::int32_t cell_y = 0;
};

// Loads everything (throws formats::FormatError with file names on bad data), then runs until the window closes,
// Esc is pressed or `max_frames` frames were shown (0 = no limit). Returns the number of frames presented.
std::uint64_t run_map_viewer(platform::Window& window, const MapViewerOptions& options, std::uint64_t max_frames,
                             std::int32_t fps);

}  // namespace oa4::viewer
