// Satellite map, written from docs/spec/formats/maps.md "Satellite map" and ui.md 4.4 (clean room, ADR 0009).
#include "oa4/render/satellite.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::render {
namespace {

// Right end of the map box per stage, relative to x_sat (the per-stage hit-table patch, ui.md 4.4).
constexpr std::array<std::int32_t, 3> kBoxRight{35, 75, 138};
constexpr std::int32_t kBoxLeft = 18;
constexpr std::int32_t kRowToY = 1;    // map row r at y = r + 17 = panel y + 1 + r
constexpr std::int32_t kBarTop = 129;  // y 145..152 for the panel at y 16
constexpr std::int32_t kBarBottom = 136;
constexpr std::uint8_t kFrameLight = 0xBF;
constexpr std::uint8_t kFrameDark = 0xBB;
constexpr std::uint8_t kBarTrack = 0x0F;
constexpr std::uint8_t kThumbOutline = 0x90;
constexpr std::uint8_t kThumbInside = 0xBF;
constexpr int kGroundLevel = 3;

struct Half {
    std::int32_t w = 0;  // z Wc
    std::int32_t h = 0;  // z Hh
};

Half marker_half(Rect view, int zoom) noexcept {
    const int z = zoom == 2 ? 2 : 1;
    return {z * (view.w / 32), z * ((view.h / 8) / 2)};
}

int stage_index(int stage) noexcept {
    return std::clamp(stage, 1, 3) - 1;
}

void put(Framebuffer8& fb, std::int32_t x, std::int32_t y, std::uint8_t v) noexcept {
    fb.put({x, y}, v);
}

}  // namespace

SatelliteGeometry satellite_geometry(int stage, Point panel, bool wide) noexcept {
    const int s = stage_index(stage);
    SatelliteGeometry g;
    g.stage = s + 1;
    g.x1 = panel.x + kBoxLeft;
    g.x2 = panel.x + kBoxRight[static_cast<std::size_t>(s)];
    g.y1 = panel.y + kRowToY + kSatelliteFirstRow;
    g.y2 = panel.y + kRowToY + kSatelliteRowEnd - 1;
    g.bar_y1 = panel.y + kBarTop;
    g.bar_y2 = panel.y + kBarBottom;
    g.columns = (kBoxRight[static_cast<std::size_t>(s)] - kBoxLeft) / 2 + (s == 0 ? 4 : 0);
    if (wide && s == 2) {
        g.wide = true;
        g.x2 = panel.x + kWideBoxRight;
        g.columns = (kWideBoxRight - kBoxLeft) / 2;
    }
    return g;
}

SatelliteRect satellite_marker(const SatelliteGeometry& g, int scroll, Point camera, Rect view, int zoom) noexcept {
    const int z = zoom == 2 ? 2 : 1;
    const Half half = marker_half(view, zoom);
    const std::int32_t cx = g.x1 + 2 * (camera.x - scroll) + half.w + 2 * z * (view.x / 32 - 1);
    const std::int32_t cy = camera.y + g.y1 + half.h;
    return {cx - half.w, cy - half.h, cx + half.w, cy + half.h};
}

namespace {

struct Band {
    SatelliteRect rect;
    Point centre;  // the cursor moved with the band (2844:0102 hands it back to the click)
};

// 2844:0102: the band cursor - left .. cursor + right, cursor - up .. cursor + down; with `snap` > 1 moved left by
// (x0 - box.x0) mod snap (C remainder), then shifted into `box` (a band wider than the box becomes the box, its
// centre the box's middle); y only shifted (top edge first, then the bottom edge wins).
Band rubber_band(Point c, std::int32_t left, std::int32_t right, std::int32_t up, std::int32_t down, std::int32_t snap,
                 const SatelliteRect& box) noexcept {
    Band b{{c.x - left, c.y - up, c.x + right, c.y + down}, c};
    SatelliteRect& r = b.rect;
    if (snap > 1) {
        const std::int32_t d = (r.x0 - box.x0) % snap;
        r.x0 -= d;
        r.x1 -= d;
        b.centre.x -= d;
    }
    if (box.x1 - box.x0 < r.x1 - r.x0) {
        r.x0 = box.x0;
        r.x1 = box.x1;
        b.centre.x = box.x0 + (box.x1 - box.x0) / 2;
    } else {
        if (r.x0 < box.x0) {
            const std::int32_t d = box.x0 - r.x0;
            r.x0 += d;
            r.x1 += d;
            b.centre.x += d;
        }
        if (box.x1 < r.x1) {
            const std::int32_t d = box.x1 - r.x1;
            r.x0 += d;
            r.x1 += d;
            b.centre.x += d;
        }
    }
    if (r.y0 < box.y0) {
        const std::int32_t d = box.y0 - r.y0;
        r.y0 += d;
        r.y1 += d;
        b.centre.y += d;
    }
    if (box.y1 < r.y1) {
        const std::int32_t d = box.y1 - r.y1;
        r.y0 += d;
        r.y1 += d;
        b.centre.y += d;
    }
    return b;
}

constexpr std::int32_t kMapBandSnap = 2;  // DS:0x3FBA for the map box (1 for the bar: no snap)
constexpr std::int32_t kBarBandUp = 3;    // 6a1a:752e: the bar band reaches 3 rows up and 4 down
constexpr std::int32_t kBarBandDown = 4;

Band map_band(const SatelliteGeometry& g, Point cursor, Rect view, int zoom) noexcept {
    const Half half = marker_half(view, zoom);
    return rubber_band(cursor, half.w, half.w, half.h, half.h, kMapBandSnap, {g.x1, g.y1, g.x2, g.y2});
}

}  // namespace

SatelliteRect satellite_hover(const SatelliteGeometry& g, Point cursor, Rect view, int zoom) noexcept {
    return map_band(g, cursor, view, zoom).rect;
}

SatelliteRect satellite_bar_hover(const SatelliteGeometry& g, const world::SatelliteTables& t, Point cursor) noexcept {
    const auto s = static_cast<std::size_t>(stage_index(g.stage));
    return rubber_band(cursor, t.thumb_left[s], t.thumb_right[s], kBarBandUp, kBarBandDown, 0,
                       {g.x1, g.bar_y1, g.x2, g.bar_y2})
        .rect;
}

Point satellite_click_camera(const SatelliteGeometry& g, int scroll, Point cursor, Rect view, int zoom,
                             int column_adjust) noexcept {
    const Half half = marker_half(view, zoom);
    const Point c = map_band(g, cursor, view, zoom).centre;
    return {(c.x - g.x1 - half.w) / 2 + scroll - column_adjust, c.y - g.y1 - half.h};
}

bool satellite_in_box(const SatelliteGeometry& g, Point p) noexcept {
    return p.x >= g.x1 && p.x <= g.x2 && p.y >= g.y1 && p.y <= g.y2;
}

bool satellite_in_bar(const SatelliteGeometry& g, Point p) noexcept {
    return p.x >= g.x1 && p.x <= g.x2 && p.y >= g.bar_y1 && p.y <= g.bar_y2;
}

namespace {

SatelliteThumb thumb_at(const SatelliteGeometry& g, const world::SatelliteTables& t, std::int32_t c) noexcept {
    const auto s = static_cast<std::size_t>(stage_index(g.stage));
    const int k = std::max<int>(t.thumb_step[s], 1);
    const int a = t.thumb_left[s];
    const int b = t.thumb_right[s];
    if (c + b > g.x2) {
        c = g.x2 - b;
    }
    if (c - a < g.x1) {
        c = g.x1 + a;
    }
    return {c - a, c + b, ((c - a - g.x1) * k) / 2};
}

}  // namespace

SatelliteThumb satellite_thumb(const SatelliteGeometry& g, const world::SatelliteTables& t, int scroll) noexcept {
    const auto s = static_cast<std::size_t>(stage_index(g.stage));
    const int k = std::max<int>(t.thumb_step[s], 1);
    return thumb_at(g, t, 2 * scroll / k + t.thumb_left[s] + g.x1);
}

int satellite_scroll_at(const SatelliteGeometry& g, const world::SatelliteTables& t, std::int32_t x) noexcept {
    return thumb_at(g, t, x).scroll;
}

SatelliteMap::SatelliteMap(world::SatelliteTables tables) : tables_(tables) {
    for (std::size_t i = 0; i < tables_.thumb_step.size(); ++i) {
        if (tables_.thumb_step[i] == 0) {
            throw formats::FormatError(
                std::format("satellite stage {}: thumb step is 0 (DS:0x{:04X})", i + 1, 0x4898 + i + 1));
        }
    }
}

std::uint8_t SatelliteMap::cell_colour(const world::MapData& map, int x, int y) const {
    const std::uint16_t entry = map.track_entry(x, y);
    if (entry != 0) {
        for (int level = world::kDrLevels - 1; level >= 0; --level) {
            const std::uint8_t id = map.dr_sprite(entry, level);
            if (id != world::kNoSprite && tables_.colour[id] != 0) {
                return tables_.colour[id];
            }
        }
    }
    const std::uint16_t type = map.cell_type(x, y);
    if (type != 0 && type < map.cell_types()) {
        const int level = std::max(kGroundLevel, map.corners(x, y).lowest_level());
        const std::uint8_t c = tables_.colour[map.db_sprite(type, std::min(level, world::kDbLevels - 1))];
        if (c != 0) {
            return c;
        }
    }
    return kSatelliteNoColour;
}

std::uint8_t SatelliteMap::route_colour(const world::MapData& map, int x, int y, bool remap) const {
    constexpr std::uint8_t kEmpty = 0xB2;
    constexpr std::uint8_t kWater = 0xD3;
    const std::uint16_t entry = map.track_entry(x, y);
    if (entry != 0) {
        for (int level = world::kDrLevels - 1; level >= 0; --level) {
            const std::uint8_t id = map.dr_sprite(entry, level);
            if (id == world::kNoSprite || tables_.colour[id] == 0) {
                continue;
            }
            const std::uint8_t c = tables_.colour[id];
            if (!remap) {
                return c;
            }
            switch (c) {
                case 0xFF:
                    return 0xE2;
                case 0xD4:
                    return 0xD5;
                case 0xD5:
                    return 0xEB;
                default:
                    return c;
            }
        }
    }
    const std::uint16_t type = map.cell_type(x, y);
    if (type == 0 || type >= map.cell_types()) {
        return kEmpty;
    }
    const int level = std::max(kGroundLevel, map.corners(x, y).lowest_level());
    const std::uint8_t c = tables_.colour[map.db_sprite(type, std::min(level, world::kDbLevels - 1))];
    return c == kWater ? kWater : 0;
}

void SatelliteMap::draw_route_map(Framebuffer8& fb, const world::MapData& map, Point at) const {
    std::uint8_t carried = 0;
    for (int r = kSatelliteFirstRow; r < kSatelliteRowEnd; ++r) {
        const std::int32_t y = at.y + r - kSatelliteFirstRow;
        const bool odd = (r & 1) != 0;
        for (int g = 0; g < world::kMapSize; g += 4) {
            std::array<std::uint8_t, 4> c{};
            for (std::size_t i = 0; i < c.size(); ++i) {
                c[i] = route_colour(map, g + static_cast<int>(i), r);
            }
            const std::array<std::uint8_t, 8> px =
                odd ? std::array<std::uint8_t, 8>{carried, c[0], c[0], c[1], c[1], c[2], c[2], c[3]}
                    : std::array<std::uint8_t, 8>{c[0], c[0], c[1], c[1], c[2], c[2], c[3], c[3]};
            for (std::size_t i = 0; i < px.size(); ++i) {
                put(fb, at.x + 2 * g + static_cast<std::int32_t>(i), y, px[i]);
            }
            if (odd) {
                carried = c[3];
            }
        }
    }
}

void SatelliteMap::draw_rows(Framebuffer8& fb, const world::MapData& map, const SatelliteGeometry& g, int scroll,
                             int row_begin, int row_end) const {
    const int first = std::max(row_begin, kSatelliteFirstRow);
    const int end = std::min(row_end, kSatelliteRowEnd);
    const int groups = (g.columns + 3) / 4;
    const auto in_box = [&g](std::int32_t x) { return !g.wide || x <= g.x2; };  // wide: the last group is cut
    const bool stage1 = g.stage == 1;
    std::array<std::uint8_t, 4> c{};
    for (int r = first; r < end; ++r) {
        const std::int32_t y = g.y1 + (r - kSatelliteFirstRow);
        const bool odd = (r & 1) != 0;
        std::uint8_t previous = 0;  // last colour of the previous group (hidden under the frame for group 0)
        for (int gi = 0; gi < groups; ++gi) {
            for (std::size_t i = 0; i < 4; ++i) {
                const int column = scroll + 4 * gi + static_cast<int>(i);
                c[i] = column >= 0 && column < world::kMapSize ? cell_colour(map, column, r) : kSatelliteNoColour;
            }
            const std::array<std::uint8_t, 8> even_px{c[0], c[0], c[1], c[1], c[2], c[2], c[3], c[3]};
            const std::array<std::uint8_t, 8> odd_px{previous, c[0], c[0], c[1], c[1], c[2], c[2], c[3]};
            const std::array<std::uint8_t, 8>& px = odd ? odd_px : even_px;
            const std::int32_t x = g.x1 + 8 * gi;
            if (stage1 && gi == groups - 1) {
                // Stage 1: the last group shows two pixels, then the right frame.
                static constexpr std::array<std::uint8_t, 6> kRightFrame{kFrameDark,  kFrameLight, kFrameLight,
                                                                         kFrameLight, kFrameDark,  kFrameDark};
                put(fb, x, y, px[0]);
                put(fb, x + 1, y, px[1]);
                for (std::size_t i = 0; i < kRightFrame.size(); ++i) {
                    put(fb, x + 2 + static_cast<std::int32_t>(i), y, kRightFrame[i]);
                }
            } else {
                for (std::size_t i = 0; i < px.size(); ++i) {
                    if (in_box(x + static_cast<std::int32_t>(i))) {
                        put(fb, x + static_cast<std::int32_t>(i), y, px[i]);
                    }
                }
            }
            previous = c[3];
        }
        put(fb, g.x1, y, kFrameLight);  // the first two pixels of every row are the left frame
        put(fb, g.x1 + 1, y, kFrameDark);
    }
}

int SatelliteMap::draw_bar(Framebuffer8& fb, const SatelliteGeometry& g, int scroll) const {
    fb.fill_rect({g.x1, g.bar_y1, g.x2 - g.x1 + 1, g.bar_y2 - g.bar_y1 + 1}, kBarTrack);
    const SatelliteThumb t = satellite_thumb(g, tables_, scroll);
    fb.fill_rect({t.x0, g.bar_y1, t.x1 - t.x0 + 1, g.bar_y2 - g.bar_y1 + 1}, kThumbOutline);
    fb.fill_rect({t.x0 + 1, g.bar_y1 + 1, t.x1 - t.x0 - 1, g.bar_y2 - g.bar_y1 - 1}, kThumbInside);
    OA4_LOG_TRACE("render", "satellite stage {}: thumb {}..{}, scroll {} -> {}", g.stage, t.x0, t.x1, scroll, t.scroll);
    return t.scroll;
}

void SatelliteMap::xor_rect(Framebuffer8& fb, const SatelliteGeometry& g, const SatelliteRect& r) noexcept {
    xor_rect(fb, {g.x1, g.y1, g.x2, g.y2}, r, kSatelliteXor);
}

void SatelliteMap::xor_rect(Framebuffer8& fb, const SatelliteRect& clip, const SatelliteRect& r,
                            std::uint8_t colour) noexcept {
    const auto flip = [&](std::int32_t x, std::int32_t y) {
        if (x < clip.x0 || x > clip.x1 || y < clip.y0 || y > clip.y1 || x < 0 || y < 0 || x >= fb.width() ||
            y >= fb.height()) {
            return;
        }
        std::uint8_t& p = fb.row(y)[static_cast<std::size_t>(x)];
        p = static_cast<std::uint8_t>(p ^ colour);
    };
    for (std::int32_t x = r.x0; x <= r.x1; ++x) {
        flip(x, r.y0);
        flip(x, r.y1);
    }
    for (std::int32_t y = r.y0; y <= r.y1; ++y) {
        flip(r.x0, y);
        flip(r.x1, y);
    }
}

}  // namespace oa4::render
