#pragma once
// The whole map as one picture, 1:1 as the game draws it (issue #125, BESSERE BILDER): every cell the original's map
// view can draw (columns and rows 0..126), all levels, buildings and vehicles, in the current palette, with the HD art
// when there is some. It is the map renderer itself, drawn into a framebuffer big enough for the whole map instead of
// the 448 x 432 view, so the picture of a part equals what the view shows at that place:
//
//   MapRenderer renderer(graphics, tables);
//   auto picture = render_full_map(renderer, map, palette, {.progress = [](int percent) { return true; }});
//
// The picture is drawn in horizontal bands (the original's own partial redraw), which is what the progress callback
// reports; band by band equals one draw of everything (tests/render/full_map_test.cpp).
#include <cstdint>
#include <functional>
#include <optional>

#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/map_view.hpp"

namespace oa4::render {

// Pixels around the map cells: room for what sticks out (office towers, levels above the ground, the walls under
// the last row).
inline constexpr std::int32_t kFullMapMarginLeft = 32;
inline constexpr std::int32_t kFullMapMarginRight = 32;
inline constexpr std::int32_t kFullMapMarginTop = 192;
inline constexpr std::int32_t kFullMapMarginBottom = 64;
inline constexpr std::int32_t kFullMapBand = 96;  // rows per draw call
// The largest picture (width * height of the HD canvas, pixels) render_full_map() is asked for by the app; art scales
// beyond it are not used (a 4x picture of the whole map would be hundreds of megabytes).
inline constexpr std::int64_t kFullMapMaxPixels = 64LL * 1000 * 1000;

// The size of the picture at scale 1 (4,16x.. px wide, some 1,3xx px high).
[[nodiscard]] Size full_map_size() noexcept;
// The viewport of the full-map draw: cell (0, 0) at the top-left margin, zoom 1, all levels (D = 15), not rotated.
[[nodiscard]] MapViewport full_map_viewport() noexcept;
// The largest of `available` (art scales) whose picture stays within kFullMapMaxPixels; 1 when none is.
[[nodiscard]] std::int32_t full_map_scale(std::span<const std::int32_t> available) noexcept;

struct FullMapOptions {
    MapViewState state{};
    // HD sprites of `scale` (null or scale 1: the original sprites, at `scale` as blocks).
    const HdSpriteSet* hd = nullptr;
    std::int32_t scale = 1;
    // Called after every band with 0..100; false cancels (render_full_map returns nullopt).
    std::function<bool(int percent)> progress{};
};

// `palette` is the palette to show (the current one); HD true-colour sprites are anchored to hd->reference. Throws
// what MapRenderer::draw throws (formats::FormatError); nullopt when cancelled.
[[nodiscard]] std::optional<Rgba32Image> render_full_map(MapRenderer& renderer, const world::MapData& map,
                                                         const formats::Palette& palette,
                                                         const FullMapOptions& options = {});

}  // namespace oa4::render
