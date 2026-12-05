#pragma once
// Map screen of openA4-viewer (M3): the original's frame (ui::draw_map_screen) around the map view, with the camera
// and its clamp, scrolling (Right Shift + arrows, digit keys, the panel's pad and movement index), the satellite map
// (click, scroll bar, stage arrows), the view options of the train panel (half size, cut level, 180 degree view) and
// the mesh option, and the season/hour palette. The canvas follows the window (ADR 0007 native mode: a wider window
// shows more map, the frame keeps its size); Classic switches to the fixed 640x480 reference canvas. Remake extras
// (smooth scrolling, middle-button drag, edge scrolling, wheel) are off by default. An ImGui overlay shows camera,
// canvas and frame rate and changes the settings live.
#include <cstdint>
#include <filesystem>
#include <optional>

#include "oa4/platform/window.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::viewer {

struct MapViewerOptions {
    std::filesystem::path map;   // map or save folder (MB.DAT ...)
    std::filesystem::path exe;   // unpatched German CD _.EXE (map view tables, cursor, clock names)
    std::filesystem::path game;  // game folder (TILE.DAT, T0n.X32, MT.X32, TV.DAT, PLTn.COL, MENU*.256, A4.FMT, fonts);
                                 // empty = exe folder
    std::optional<render::Point> cell;  // first top-left cell; default: the map's own window-0 position (AV.DAT)
    std::optional<int> hour;            // palette hour 0..23; default: the map's hour
    bool classic = false;               // start in the Classic 640x480 canvas
    bool extras = false;                // start with all remake extras on
    int zoom = 1;                       // 1 = full size, 2 = half size
    int cut = 15;                       // deepest visible level D 0..15
    bool rotated = false;               // the 180 degree view
    int mesh = 4;                       // mesh option DS:0x0EE2: 4 = grid (default), 0 = none
    std::filesystem::path shot;         // non-empty: write the first frame's canvas to this PNG (game data!)
};

// Loads everything (throws formats::FormatError / std::runtime_error naming the file on bad data), then runs until
// the window closes, Esc is pressed or `max_frames` frames were shown (0 = no limit). Returns the frames presented.
std::uint64_t run_map_viewer(platform::Window& window, const MapViewerOptions& options, std::uint64_t max_frames,
                             std::int32_t fps);

}  // namespace oa4::viewer
