// The whole map as one picture (render/full_map.hpp).
#include "oa4/render/full_map.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"

namespace oa4::render {
namespace {

// Cells 0..126 are what the original draws (redraw_cells caps at kMapSize - 1); odd rows stand half a cell right.
constexpr std::int32_t kCellsWidth = 126 * 32 + 16 + 32;
constexpr std::int32_t kCellsHeight = 126 * 8 + 16;  // row 0 stands at the margin; the origin lies 8 below it

// Takes the renderer's HD target back when the draw ends, also by an exception.
class HdScope {
public:
    explicit HdScope(MapRenderer& r) : r_(r) {}
    HdScope(const HdScope&) = delete;
    HdScope& operator=(const HdScope&) = delete;
    ~HdScope() { r_.set_hd(nullptr, nullptr); }

private:
    MapRenderer& r_;
};

}  // namespace

Size full_map_size() noexcept {
    return {kFullMapMarginLeft + kCellsWidth + kFullMapMarginRight,
            kFullMapMarginTop + kCellsHeight + kFullMapMarginBottom};
}

MapViewport full_map_viewport() noexcept {
    const Size size = full_map_size();
    MapViewport v;
    v.cell_x = 0;
    v.cell_y = 0;
    // Cell (x, y) is drawn at X = x * 32 + (y & 1) * 16 + origin.x - 16, Y = (y - 1) * 8 + origin.y.
    v.origin = {kFullMapMarginLeft + 16, kFullMapMarginTop + 8};
    v.redraw = {0, 0, size.w, size.h};
    v.deepest_level = 15;
    v.zoom = 1;
    return v;
}

std::int32_t full_map_scale(std::span<const std::int32_t> available) noexcept {
    const Size size = full_map_size();
    const std::int64_t base = std::int64_t{size.w} * size.h;
    std::int32_t best = 1;
    for (const std::int32_t k : available) {
        if (k > best && base * k * k <= kFullMapMaxPixels && std::int64_t{size.w} * k <= kMaxFramebufferSide &&
            std::int64_t{size.h} * k <= kMaxFramebufferSide) {
            best = k;
        }
    }
    return best;
}

std::optional<Rgba32Image> render_full_map(MapRenderer& renderer, const world::MapData& map,
                                           const formats::Palette& palette, const FullMapOptions& options) {
    const Size size = full_map_size();
    const std::int32_t scale = options.hd != nullptr ? std::max<std::int32_t>(1, options.scale) : 1;
    OA4_LOG_SCOPE("FullMap", "{}x{} at {}x, hd art {}", size.w, size.h, scale, options.hd != nullptr);
    Framebuffer8 fb(size);
    HdCanvas hd;
    const HdScope scope(renderer);
    if (scale > 1) {
        hd.reset({0, 0, size.w, size.h}, scale);
        renderer.set_hd(&hd, options.hd);
    }
    MapViewport view = full_map_viewport();
    for (std::int32_t y = 0; y < size.h; y += kFullMapBand) {
        view.redraw = {0, y, size.w, std::min(kFullMapBand, size.h - y)};
        renderer.draw(fb, map, view, options.state);
        const int percent = static_cast<int>(std::int64_t{y + view.redraw.h} * 90 / size.h);
        if (options.progress && !options.progress(percent)) {
            OA4_LOG_INFO("render", "full map picture cancelled at {} %", percent);
            return std::nullopt;
        }
    }
    Rgba32Image rgba;
    if (scale > 1) {
        const formats::Palette& reference = options.hd->reference != nullptr ? *options.hd->reference : palette;
        to_rgba32(hd, palette, reference, {}, rgba);
    } else {
        to_rgba32(fb, palette, rgba);
    }
    if (options.progress && !options.progress(95)) {
        return std::nullopt;
    }
    return rgba;
}

}  // namespace oa4::render
