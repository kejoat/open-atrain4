#pragma once
// The editor's map view: the game's camera, zoom, cut level (underground view), 180 degree view and mesh option
// (render/camera.hpp, render/map_view.hpp) on a rectangle of the canvas, the map picture drawn by the game's
// MapRenderer, picking (render/picking.hpp) and the overlay geometry (cursor, brush, cell grid, markers). No ImGui:
// the shell draws the overlay shapes with the ImGui draw list on top of the picture, never into the 8-bit
// framebuffer, so the picture is pixel-identical to the game's with or without overlays.
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "oa4/render/camera.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::editor {
class Document;
}

namespace oa4::editor_ui {

// The document's layers as the renderer reads them (MB, MR, MH, MA, DB, DR, DC, AV, AT).
[[nodiscard]] world::MapData map_data(const editor::Document& doc);

class MapView {
public:
    // The canvas rectangle the map occupies (the central dock area). Keeps the camera inside the new bounds.
    void set_area(render::Rect area);
    [[nodiscard]] render::Rect area() const noexcept { return area_; }

    [[nodiscard]] const render::Camera& camera() const noexcept { return camera_; }
    void set_camera(render::Camera camera);
    void scroll_pixels(render::Point delta);
    void scroll_cells(render::ScrollDir dir, std::int32_t step = 1);
    // Puts map cell `cell` into the middle of the view.
    void centre_on(render::Point cell);

    [[nodiscard]] std::int32_t zoom() const noexcept { return zoom_; }
    void set_zoom(std::int32_t zoom);  // 1 or 2
    [[nodiscard]] std::int32_t deepest_level() const noexcept { return deepest_; }
    void set_deepest_level(std::int32_t d);  // clamped to 0..15
    [[nodiscard]] bool rotated() const noexcept { return rotated_; }
    void set_rotated(bool rotated) noexcept { rotated_ = rotated; }

    // The camera clamp of the game (camera_limits of the area at the zoom); rows need not be even (smooth scroll).
    [[nodiscard]] render::CameraBounds bounds() const;
    // The renderer's viewport: in the 180 degree view the mirrored camera (rotated_camera), like the game.
    [[nodiscard]] render::MapViewport viewport() const;

private:
    render::Rect area_{0, 0, 640, 480};
    render::Camera camera_{.cell_x = 8, .cell_y = 0};
    std::int32_t zoom_ = 1;
    std::int32_t deepest_ = 15;
    bool rotated_ = false;
};

// Draws the map picture into `fb`: the view's area is cleared to index 0 (no cell beyond the map edges), then the
// game's renderer draws it. The only writer of the editor's framebuffer.
void draw_map_picture(render::MapRenderer& renderer, render::Framebuffer8& fb, const world::MapData& map,
                      const render::MapViewport& view, const render::MapViewState& state);

// --- overlays ---------------------------------------------------------------------------------------------------

struct OverlayOptions {
    bool enabled = true;  // master switch (F2)
    bool cursor = true;
    bool brush = true;
    bool grid = false;
    bool markers = true;
};

enum class OverlayKind : std::uint8_t { grid, brush, cursor, marker, selection };

struct OverlayShape {
    OverlayKind kind = OverlayKind::cursor;
    render::Diamond diamond{};
    friend bool operator==(const OverlayShape&, const OverlayShape&) = default;
};

// Cells of a square brush of `size` (1..9) cells around `centre` in map coordinates, clipped to the map.
[[nodiscard]] std::vector<render::Point> brush_cells(render::Point centre, std::int32_t size);

struct OverlayInput {
    std::optional<render::Point> cursor{};     // map cell under the pointer
    std::optional<render::Point> selection{};  // selected cell (select tool)
    std::int32_t brush = 1;                    // brush size; 1 = the cursor cell only
    bool show_brush = false;                   // the current tool paints with the brush
    std::span<const render::Point> markers{};  // validation markers
    std::optional<std::int32_t> working_level{};
};

// The shapes to draw on top of the picture (canvas pixels), in drawing order. Empty when overlays are off.
[[nodiscard]] std::vector<OverlayShape> build_overlays(const render::MapViewport& view,
                                                       std::span<const std::uint8_t> mh, const OverlayOptions& options,
                                                       const OverlayInput& input);

}  // namespace oa4::editor_ui
