// Remake approximation of the satellite map; see satellite.hpp for what is approximated (TODO(M3.3)).
#include "oa4/render/satellite.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::render {
namespace {

constexpr Point kAreaInset{17, 7};  // from the panel picture's corner (observed on a capture)
constexpr std::int32_t kAreaHeight = 121;
constexpr std::int32_t kAreaRightMargin = 17;

constexpr std::uint16_t kNone = 0xFF;
constexpr std::uint16_t kSoil = 0x36;
constexpr std::uint16_t kWater = 0x34;
constexpr std::uint16_t kWaterB = 0x35;
constexpr std::uint16_t kTowerFirst = 0x96;
constexpr std::uint16_t kTowerLast = 0xA7;
constexpr int kLevels = 16;
constexpr int kGroundLevel = 3;
constexpr int kCellTypes = 512;

std::uint8_t most_frequent_index(const formats::Sprite& sprite) {
    std::array<std::uint32_t, 256> counts{};
    for (const std::uint8_t v : sprite.image.pixels) {
        ++counts[v];
    }
    counts[0] = 0;  // transparent
    const auto it = std::ranges::max_element(counts);
    return *it == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(it - counts.begin());
}

}  // namespace

Rect satellite_area(Point panel, std::int32_t panel_width) noexcept {
    return {panel.x + kAreaInset.x, panel.y + kAreaInset.y, std::max(0, panel_width - kAreaInset.x - kAreaRightMargin),
            kAreaHeight};
}

Point satellite_first_cell(Rect area, const Camera& camera, Size view_cells) noexcept {
    const std::int32_t cols = area.w / kSatelliteCellWidth;
    const std::int32_t rows = area.h;
    const std::int32_t x = camera.cell_x + view_cells.w / 2 - cols / 2;
    const std::int32_t y = camera.cell_y + view_cells.h / 2 - rows / 2;
    return {std::clamp(x, 0, std::max(0, world::kMapSize - cols)),
            std::clamp(y, 0, std::max(0, world::kMapSize - rows))};
}

Point satellite_pixel(const SatelliteView& view, Point cell) noexcept {
    return {view.area.x + kSatelliteCellWidth * (cell.x - view.first.x) + (cell.y & 1),
            view.area.y + cell.y - view.first.y};
}

std::optional<Point> satellite_cell_at(const SatelliteView& view, Point pixel) noexcept {
    if (!view.area.contains(pixel)) {
        return std::nullopt;
    }
    const std::int32_t y = view.first.y + pixel.y - view.area.y;
    const std::int32_t dx = pixel.x - view.area.x - (y & 1);
    const std::int32_t x = view.first.x + (dx < 0 ? -1 : dx / kSatelliteCellWidth);
    if (x < 0 || y < 0 || x >= world::kMapSize || y >= world::kMapSize) {
        return std::nullopt;
    }
    return Point{x, y};
}

SatelliteApprox::SatelliteApprox(const MapGraphics& graphics, world::GameTables tables)
    : graphics_(graphics), tables_(std::move(tables)), resolver_(tables_, graphics.tv) {
    // The terrain colour lookups index these tables; reject what MapRenderer rejects.
    const world::ViewTables& v = tables_.view;
    for (std::size_t i = 0; i < v.slope_shape.size(); ++i) {
        if (v.slope_shape[i] >= v.shape_y.size()) {
            throw formats::FormatError(
                std::format("slope shape entry {} is {}, expected 0..{}", i, v.slope_shape[i], v.shape_y.size() - 1));
        }
    }
    for (std::size_t i = 0; i < v.slope_colour_index.size(); ++i) {
        if (v.slope_colour_index[i] < 0 || v.slope_colour_index[i] >= 17) {
            throw formats::FormatError(
                std::format("slope colour index entry {} is {}, expected 0..16", i, v.slope_colour_index[i]));
        }
    }
    const std::size_t n = std::min(graphics_.sprites.size(), colours_.size());
    for (std::size_t i = 0; i < n; ++i) {
        colours_[i] = most_frequent_index(graphics_.sprites[i]);
    }
}

std::uint8_t SatelliteApprox::cell_colour(const world::MapData& map, int x, int y) const {
    const std::uint16_t type = map.cell_type(x, y);
    if (type >= kCellTypes) {
        return kSatelliteGround;
    }
    const std::uint16_t entry = map.track_entry(x, y);
    const std::uint16_t mr = map.mr_word(x, y);
    const auto colour_of = [&](std::uint16_t id, int level) -> std::uint8_t {
        if (id == kNone || id == kSoil) {
            return 0;
        }
        if (id == kWater || id == kWaterB) {
            return colours_[kWater];
        }
        if (id >= kTowerFirst && id <= kTowerLast) {  // towers are built from storey sprites 0x100 + n
            id = static_cast<std::uint16_t>(0x100 +
                                            tables_.view.towers[static_cast<std::size_t>(id - kTowerFirst)].storey[0]);
        } else if (id < 2) {
            id = static_cast<std::uint16_t>(id + tables_.view.season_shift);
        }
        const std::uint16_t drawn = resolver_.resolve(id, x, y, level, mr).id;
        return drawn < colours_.size() ? colours_[drawn] : std::uint8_t{0};
    };
    for (int level = kLevels - 1; level >= 0; --level) {
        if (entry != 0 && level < world::kDrLevels) {  // the track piece is drawn after the cell sprite
            if (const std::uint8_t c = colour_of(map.dr_sprite(entry, level), level); c != 0) {
                return c;
            }
        }
        if (const std::uint8_t c = colour_of(map.db_sprite(type, level), level); c != 0) {
            return c;
        }
        if (level == kGroundLevel) {
            break;  // below the ground only soil and tunnels
        }
    }
    // Bare ground: the colour of the cell's left terrain surface as the main view computes it for a slope call
    // (maps.md "Terrain"), so hills look like in the main view; flat ground gives kSatelliteGround.
    const world::CornerHeights corners = map.corners(x, y);
    if (corners.min() == corners.max()) {
        return kSatelliteGround;
    }
    const TerrainShape shape =
        terrain_shape(tables_.view, corners.c, TerrainFlags{.p7 = 1}, false, tables_.view.season_shift, 0);
    if (!shape.visible || shape.halves[0].surface_colour == 0) {
        return kSatelliteGround;
    }
    const int colour = shape.halves[0].surface_colour == 7 ? 0x78 : shape.halves[0].surface_colour;
    return terrain_surface_pixel(1, colour, shape.flag);
}

void SatelliteApprox::draw(Framebuffer8& fb, const world::MapData& map, const SatelliteView& view, const Camera& camera,
                           Size view_cells) const {
    const Rect clip{std::max(view.area.x, 0), std::max(view.area.y, 0),
                    std::min(view.area.x + view.area.w, fb.width()) - std::max(view.area.x, 0),
                    std::min(view.area.y + view.area.h, fb.height()) - std::max(view.area.y, 0)};
    if (clip.empty()) {
        return;
    }
    const auto put = [&](Point p, std::uint8_t c) {
        if (clip.contains(p)) {
            fb.row(p.y)[static_cast<std::size_t>(p.x)] = c;
        }
    };
    for (std::int32_t row = 0; row < view.area.h; ++row) {
        const std::int32_t y = view.first.y + row;
        if (y < 0 || y >= world::kMapSize) {
            continue;
        }
        for (std::int32_t x = std::max(view.first.x, 0); x < world::kMapSize; ++x) {
            const Point p = satellite_pixel(view, {x, y});
            if (p.x >= clip.x + clip.w) {
                break;
            }
            const std::uint8_t c = cell_colour(map, x, y);
            put(p, c);
            put({p.x + 1, p.y}, c);
        }
    }
    // Outline of the main view.
    const Point a = satellite_pixel(view, {camera.cell_x, camera.cell_y});
    const std::int32_t x1 = a.x - (camera.cell_y & 1) + kSatelliteCellWidth * view_cells.w;
    const std::int32_t y1 = a.y + view_cells.h - 1;
    const std::int32_t x0 = a.x - (camera.cell_y & 1);
    for (std::int32_t x = x0; x <= x1; ++x) {
        put({x, a.y}, kSatelliteOutline);
        put({x, y1}, kSatelliteOutline);
    }
    for (std::int32_t y = a.y; y <= y1; ++y) {
        put({x0, y}, kSatelliteOutline);
        put({x1, y}, kSatelliteOutline);
    }
    OA4_LOG_TRACE("render", "satellite approximation: area {},{} {}x{}, first cell ({}, {})", view.area.x, view.area.y,
                  view.area.w, view.area.h, view.first.x, view.first.y);
}

}  // namespace oa4::render
