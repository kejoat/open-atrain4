// Full-size map view, written from docs/spec/formats/maps.md (clean room, ADR 0009). Section names in the comments
// refer to that file; DS: offsets name the original's variables the code reproduces.
#include "oa4/render/map_view.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/core/piece_layer.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::render {
namespace {

using formats::FormatError;

template <class... Parts>
[[noreturn]] void fail(const Parts&... parts) {
    std::ostringstream os;
    (os << ... << parts);
    throw FormatError(os.str());
}

constexpr int kLevels = 16;
constexpr Point kWindowOrigin = MapViewport{}.origin;  // window 0 of the original, (32, 16)
constexpr int kTrackLevels = 12;
constexpr int kLevelPixels = 16;
constexpr int kGroundLevel = 3;      // levels 0..2 lie below the normal ground
constexpr int kGroundQuarters = 12;  // level 3 in quarter levels
constexpr int kAboveGround = 15;     // D in the normal view
constexpr std::uint16_t kNone = 0xFF;
constexpr std::uint16_t kPortalPiece = 0x08;  // map-edge portal (track kind -1)

// Sprite ids with a rule of their own.
constexpr std::uint16_t kWater = 0x34;
constexpr std::uint16_t kWaterB = 0x35;
constexpr std::uint16_t kSoil = 0x36;
constexpr std::uint16_t kTowerFirst = 0x96;
constexpr std::uint16_t kTowerLast = 0xA7;
constexpr std::uint16_t kTowerGround = 0x0B;
constexpr std::uint16_t kWaterOverlay = 0x3F;
constexpr std::uint16_t kComposite = 0x1F;

constexpr std::uint8_t kSoilColour = 0x67;
// The Modern map edge's earth band (#132): the brown of bare ground walls (0x1E, terrain_surface_pixel) and the darker
// brown below it in the last rows.
constexpr std::uint8_t kEarth = 0x1E;
constexpr std::uint8_t kEarthDeep = 0x1D;
constexpr int kEarthDeepRows = 4;
constexpr std::uint8_t kVoid = 0x20;  // dark neutral grey of the daylight palettes, behind the world's edge

int floor_div(int a, int b) noexcept {
    const int q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

int floor8(int v) noexcept {
    return floor_div(v, 8) * 8;
}

// The most frequent non-zero pixel of sprite `id` (0 when it has none): the colour of the water sprite.
std::uint8_t dominant_colour(const std::vector<formats::Sprite>& sprites, std::uint16_t id) {
    if (id >= sprites.size()) {
        return 0;
    }
    std::array<std::size_t, 256> count{};
    for (const std::uint8_t v : sprites[id].image.pixels) {
        ++count[v];
    }
    count[0] = 0;
    const auto it = std::ranges::max_element(count);
    return *it == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(it - count.begin());
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path, std::uint64_t min_size) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        fail(path.string(), ": file not found (the map view needs it from the game folder)");
    }
    const formats::FileSource source(path);
    if (source.size() < min_size) {
        fail(path.string(), ": expected at least ", min_size, " bytes, found ", source.size());
    }
    return source.read_vector(0, static_cast<std::size_t>(source.size()));
}

}  // namespace

MapGraphics MapGraphics::load(const std::filesystem::path& game_dir) {
    OA4_LOG_SCOPE("MapGraphics::load", "dir={}", game_dir.string());
    MapGraphics g;
    const formats::TileDirectory directory = formats::read_tile_dat(formats::FileSource(game_dir / "TILE.DAT"));
    g.sprites.resize(formats::kSpriteCount);
    for (std::size_t sheet = 0; sheet < formats::kSpriteCount / formats::kSpritesPerSheet; ++sheet) {
        const std::filesystem::path path = game_dir / ("T0" + std::to_string(sheet + 1) + ".X32");
        const formats::SpriteSheet tiles(sheet, formats::FileSource(path));
        for (std::size_t i = 0; i < formats::kSpritesPerSheet; ++i) {
            const std::size_t id = sheet * formats::kSpritesPerSheet + i;
            g.sprites[id] = tiles.sprite(directory, id);
        }
    }
    g.masks = read_file(game_dir / "MT.X32", kSlopeMaskCount * kSlopeMaskBytes);
    g.masks.resize(kSlopeMaskCount * kSlopeMaskBytes);
    g.tv = read_file(game_dir / "TV.DAT", world::kTotalSpriteIds);
    g.tv.resize(world::kTotalSpriteIds);
    g.masks16 = read_file(game_dir / "MT.X16", kSlopeMaskCount * kHalfMaskBytes);
    g.masks16.resize(kSlopeMaskCount * kHalfMaskBytes);
    g.wide = read_file(game_dir / "WIDE.DAT", world::kTotalSpriteIds);
    g.wide.resize(world::kTotalSpriteIds);
    OA4_LOG_DEBUG("render", "map graphics loaded from {}: {} sprites, {} mask bytes", game_dir.string(),
                  g.sprites.size(), g.masks.size());
    return g;
}

std::uint8_t recolour_vehicle_pixel(const world::ViewTables& tables, std::uint8_t model, std::uint8_t pixel) noexcept {
    const bool low = pixel >= 0x10 && pixel <= 0x13;
    const bool high = pixel >= 0xEC && pixel <= 0xEF;
    if ((!low && !high) || model >= tables.car_colour.size()) {
        return pixel;
    }
    // Colour code -> class (maps.md); other non-zero codes are undefined in the original: keep the pixel.
    static constexpr std::array<std::uint8_t, 12> kCodes{0xDB, 0xCE, 0xE3, 0xAE, 0xDD, 0xC4,
                                                         0xE4, 0xBD, 0xD4, 0xD9, 0x9C, 0xD3};
    const std::uint8_t code = tables.car_colour[model];
    const auto it = std::ranges::find(kCodes, code);
    if (code == 0 || it == kCodes.end()) {
        return pixel;
    }
    const auto cls = static_cast<std::size_t>(it - kCodes.begin());
    return low ? tables.recolour_low[4 * cls + (pixel - 0x10U)] : tables.recolour_high[4 * cls + (pixel - 0xECU)];
}

namespace {

// Neighbour of map cell (x, y) in direction d (transport.md 3.2): the axes 1, 3, 5, 7 by the row's parity, the
// diagonals 0 (two rows up), 2 (left), 4 (two rows down), 6 (right).
Point map_neighbour(int x, int y, int d) noexcept {
    constexpr std::array<std::array<int, 8>, 2> kDx{{{0, -1, -1, -1, 0, 0, 1, 0}, {0, 0, -1, 0, 0, 1, 1, 1}}};
    constexpr std::array<int, 8> kDy{-2, -1, 0, 1, 2, 1, 0, -1};
    const auto i = static_cast<std::size_t>(d & 7);
    return {x + kDx[static_cast<std::size_t>(y & 1)][i], y + kDy[i]};
}

// Track piece of map cell (x, y) at `level`; 0xFF outside the map or without one.
std::uint16_t map_piece(const world::MapFiles& files, int x, int y, int level) {
    if (x < 0 || x >= world::kMapSize || y < 0 || y >= world::kMapSize || level < 0 || level >= world::kDrLevels) {
        return 0xFF;
    }
    const auto i = static_cast<std::size_t>(y) * world::kMapSize + static_cast<std::size_t>(x);
    if (2 * i + 1 >= files.mr.size()) {
        return 0xFF;
    }
    const unsigned entry = static_cast<unsigned>(files.mr[2 * i] | (files.mr[2 * i + 1] << 8U)) & 0x3FFU;
    const std::size_t at = static_cast<std::size_t>(entry) * world::kDrLevels + static_cast<std::size_t>(level);
    if (entry == 0 || at >= files.dr.size()) {
        return 0xFF;
    }
    return files.dr[at];
}

// Some of the diamond of cell (x, y) at `level` lies inside kWorldPixels: screen column 2x + (y & 1) in 2 .. 250 and
// screen row y - 2L in 0 .. 114 (the same test as sim::transport::screen_visible).
bool world_visible(int x, int y, int level) noexcept {
    const int column = 2 * x + (y & 1);
    const int row = y - 2 * level;
    return column >= 2 && column <= 250 && row >= 0 && row <= 114;
}

}  // namespace

PortalTunnel portal_tunnel(const world::MapFiles& files, const std::array<std::int8_t, 256>& track_kind, int x, int y,
                           int level) {
    constexpr int kExitSteps = 2;  // sim::transport::check_portal_build
    if (level < 0 || level >= world::kDrLevels || files.mr.size() < 2 * world::kMapCells) {
        return {};
    }
    int line = -1;  // direction of the line's neighbour
    bool chain = false;
    for (int d = 0; d < 8 && line < 0; ++d) {
        const Point c = map_neighbour(x, y, d);
        if (map_piece(files, c.x, c.y, level) == static_cast<std::uint16_t>(0x40 + (d & 3))) {
            line = d;
        }
    }
    for (const bool portals : {false, true}) {
        for (int d = 1; d < 8 && line < 0; d += 2) {
            const Point c = map_neighbour(x, y, d);
            const std::uint16_t t = map_piece(files, c.x, c.y, level);
            if (t != 0xFF && (portals ? t == kPortalPiece : track_kind[t] > 0)) {
                line = d;
                chain = portals;
            }
        }
    }
    if (line < 0) {
        return {};
    }
    PortalTunnel out;
    const int exit = (line + 4) & 7;
    switch (line & 3) {
        case 1:
            out = {.back = 0x44, .mouth = 0x45};
            break;
        case 3:
            out = {.back = 0x46, .mouth = 0x47};
            break;
        default:  // a diagonal line: its own straight under the mouth whose arch faces the line
            out = {.back = static_cast<std::uint16_t>(0x40 + (line & 3)),
                   .mouth = static_cast<std::uint16_t>(exit == 6 ? 0x47 : 0x45)};
            break;
    }
    if (!chain) {
        Point c{x, y};
        for (int k = 0; k < kExitSteps; ++k) {
            c = map_neighbour(c.x, c.y, exit);
            if (c.x < 0 || c.x >= world::kMapSize || c.y < 0 || c.y >= world::kMapSize ||
                !world_visible(c.x, c.y, level)) {
                out.exit = exit;
                break;
            }
        }
    }
    return out;
}

std::uint16_t portal_tunnel_piece(const world::MapFiles& files, const std::array<std::int8_t, 256>& track_kind, int x,
                                  int y, int level) {
    return portal_tunnel(files, track_kind, x, y, level).mouth;
}

std::vector<Point> portal_tunnel_cells(const world::MapFiles& files, const std::array<std::int8_t, 256>& track_kind,
                                       int x, int y, int level) {
    std::vector<Point> out;
    const int exit = portal_tunnel(files, track_kind, x, y, level).exit;
    if (exit < 0) {
        return out;
    }
    for (Point c = map_neighbour(x, y, exit); c.x >= 0 && c.x < world::kMapSize && c.y >= 0 && c.y < world::kMapSize &&
                                              map_piece(files, c.x, c.y, level) == 0xFF;
         c = map_neighbour(c.x, c.y, exit)) {
        out.push_back(c);
    }
    return out;
}

CellRange redraw_cells(const MapViewport& view) {
    // The original's formula takes screen coordinates for window 0's origin (32, 16), the only origin it uses. The
    // rectangle is measured from that origin, so a view moved with its origin (the widescreen Filialen preview)
    // visits the cells under its rectangle; for the origin (32, 16) nothing changes.
    const std::int32_t rx = view.redraw.x - (view.origin.x - kWindowOrigin.x);
    const std::int32_t ry = view.redraw.y - (view.origin.y - kWindowOrigin.y);
    const std::int32_t zoom = view.zoom;
    const std::int32_t x1 = rx + view.redraw.w;
    const std::int32_t y1 = ry + view.redraw.h;
    CellRange c;
    c.y0 = view.cell_y + ry / 8 - 3;  // the start is not scaled at half size
    c.y1 = std::min(world::kMapSize - 1, view.cell_y + zoom * (y1 / 8) + 30);
    c.x0 = view.cell_x + rx / 32 - 1;
    c.x1 = std::min(world::kMapSize - 1, view.cell_x + zoom * (x1 / 32) + 1 + (view.scroll.x != 0 ? 1 : 0));
    return c;
}

Rect world_screen_rect(const MapViewport& view) noexcept {
    const std::int32_t z = view.zoom == 2 ? 2 : 1;
    // Screen = origin + (map pixel - camera pixel - scroll) / zoom, rounded down (the scroll can be odd).
    const auto sx = [&](std::int32_t x) { return view.origin.x + floor_div(x - view.cell_x * 32 - view.scroll.x, z); };
    const auto sy = [&](std::int32_t y) { return view.origin.y + floor_div(y - view.cell_y * 8 - view.scroll.y, z); };
    const std::int32_t x0 = sx(kWorldPixels.x);
    const std::int32_t y0 = sy(kWorldPixels.y);
    return {x0, y0, sx(kWorldPixels.x + kWorldPixels.w) - x0, sy(kWorldPixels.y + kWorldPixels.h) - y0};
}

Point cell_screen_position(const MapViewport& view, std::int32_t x, std::int32_t y) {
    return {(x - view.cell_x) * 32 + (y & 1) * 16 + view.origin.x - 16 - view.scroll.x,
            (y - view.cell_y - 1) * 8 + view.origin.y - view.scroll.y};
}

std::uint8_t terrain_surface_pixel(std::uint8_t value, int colour, int flag) noexcept {
    if (colour == 1) {
        return static_cast<std::uint8_t>(value == 2 && flag != 0 ? 0x1E : 0x1F);
    }
    if (colour == kSoilColour) {
        return static_cast<std::uint8_t>(value == 2 ? 0x6B : kSoilColour);
    }
    if (value == 2 && (flag == 1 || flag == 4)) {
        return 0x77;
    }
    return static_cast<std::uint8_t>(colour);
}

TerrainShape terrain_shape(const world::ViewTables& t, const std::array<int, 4>& c, const TerrainFlags& f, bool water3,
                           int mesh, int cell_y) {
    TerrainShape out;
    if (water3 && std::ranges::all_of(c, [](int v) { return v < kGroundQuarters; })) {
        return out;
    }
    const int mn = std::ranges::min(c);
    const int mx = std::ranges::max(c);
    if (mx - mn > 4) {
        return out;
    }
    std::array<int, 4> d{};
    for (std::size_t i = 0; i < 4; ++i) {
        d[i] = c[i] - mn;
    }
    const auto at = [](int v) { return static_cast<std::size_t>(v); };
    const int base = 4 * (mx - mn - 4);
    const int bottom = t.wall_bottom[at(d[3])];
    const std::array<int, 2> side_d{d[1], d[2]};
    const std::array<int, 2> side_wall{t.wall_left[at(d[1])], t.wall_right[at(d[2])]};
    for (std::size_t i = 0; i < 2; ++i) {
        TerrainHalf& h = out.halves[i];
        h.shape = t.slope_shape[at(side_d[i] * 5 + d[0])];
        h.top = cell_y - t.shape_y[h.shape] - 4 * c[0];
        h.rows = t.shape_height[h.shape];
        h.wall = base - h.rows + std::max(bottom, side_wall[i]);
    }

    // Colours: surface left, surface right, wall left, wall right.
    const int u = ((f.p12 == 0 ? 6 : 0) + f.p7) * (f.p8 == 0 ? 1 : 0) + (f.p7 == 0 ? 1 : 0);
    const int avg = ((c[0] + c[1] + c[2] + c[3]) / 4) / 4;
    const int shade = avg < 2 ? 3 : (avg < 10 ? 2 : 0);
    const auto slope = [&](int i) {
        const int column = t.slope_colour_index[at(i + 40)];
        return static_cast<int>(t.slope_colours[at(17 * shade + column)]);
    };
    const bool top_left = c[0] == c[1];
    const bool top_right = c[0] == c[2];
    const bool left_right = c[1] == c[2];
    const bool right_bottom = c[2] == c[3];
    const bool left_bottom = c[1] == c[3];
    std::array<int, 4> colour{};
    if (top_left && top_right && right_bottom) {
        colour = {u, u, u, u};
    } else if (top_left && left_right) {
        const int w = slope(9 * d[3] - d[1] + d[2]);
        colour = {u, u, w, w};
    } else if (left_right && right_bottom) {
        const int s = slope(d[2] - d[1] - 9 * d[0]);
        colour = {s, s, u, u};
    } else if (top_left && left_bottom) {
        const int s = slope(9 * (d[3] - d[0]) + d[2]);
        colour = {u, s, u, s};
    } else if (top_right && right_bottom) {
        const int s = slope(9 * (d[3] - d[0]) - d[1]);
        colour = {s, u, s, u};
    } else {
        const int s = slope(9 * (d[3] - d[0]) - d[1] + d[2]);
        colour = {s, s, s, s};
    }
    if (f.p13 == 1) {
        std::array<bool, 4> mark{};
        const auto below = std::ranges::count_if(c, [](int v) { return v < kGroundQuarters; });
        if (f.p11 == 1 || below >= 2) {
            mark = {true, true, true, true};
        } else if (below == 1) {
            if (c[0] < kGroundQuarters) {
                mark = {true, true, false, false};  // top corner: both surfaces
            } else if (c[1] < kGroundQuarters) {
                mark = {true, false, true, false};  // left: left surface and wall
            } else if (c[2] < kGroundQuarters) {
                mark = {false, true, false, true};  // right: right surface and wall
            } else {
                mark = {false, false, true, true};  // bottom: both walls
            }
        }
        for (std::size_t i = 0; i < 4; ++i) {
            if (mark[i]) {
                colour[i] = f.p8 == 0 ? kSoilColour : 0;
            }
        }
    }
    out.halves[0].surface_colour = colour[0];
    out.halves[1].surface_colour = colour[1];
    out.halves[0].wall_colour = colour[2];
    out.halves[1].wall_colour = colour[3];
    out.flag = std::ranges::find(colour, kSoilColour) != colour.end() ? 1 : mesh;
    out.visible = true;
    return out;
}

HalfTerrain half_terrain(const world::ViewTables& t, const TerrainHalf& full, int top_corner, int half_x, int half_y,
                         bool right) noexcept {
    const std::size_t s = std::min<std::size_t>(full.shape, t.half_shape_y.size() - 1);
    return {.x = half_x + (right ? 8 : 0),
            .top = half_y - t.half_shape_y[s] - 2 * top_corner + 9,
            .rows = (full.rows + 1) / 2,
            .wall = (full.wall + 1) / 2};
}

MapRenderer::MapRenderer(const MapGraphics& graphics, world::GameTables tables)
    : graphics_(graphics), view_tables_(tables.view), resolver_(std::move(tables), graphics.tv) {
    if (graphics_.sprites.size() != formats::kSpriteCount) {
        fail("map graphics hold ", graphics_.sprites.size(), " sprites, expected ", formats::kSpriteCount);
    }
    if (graphics_.masks.size() < kSlopeMaskCount * kSlopeMaskBytes) {
        fail("map graphics hold ", graphics_.masks.size(), " mask bytes, expected ", kSlopeMaskCount * kSlopeMaskBytes);
    }
    for (std::size_t i = 0; i < view_tables_.slope_shape.size(); ++i) {
        if (view_tables_.slope_shape[i] >= view_tables_.shape_y.size()) {
            fail("slope shape entry ", i, " is ", view_tables_.slope_shape[i], ", expected 0..",
                 view_tables_.shape_y.size() - 1);
        }
    }
    for (std::size_t i = 0; i < view_tables_.slope_colour_index.size(); ++i) {
        if (view_tables_.slope_colour_index[i] < 0 || view_tables_.slope_colour_index[i] >= 17) {
            fail("slope colour index entry ", i, " is ", view_tables_.slope_colour_index[i], ", expected 0..16");
        }
    }
}

// Draws the cells of one redraw (maps.md "Per-cell procedure"); one instance per draw() call.
class CellPainter {
public:
    CellPainter(MapRenderer& r, Framebuffer8& fb, const world::MapData& map, const MapViewport& view,
                const MapViewState& state)
        : CellPainter(r, fb, map.files(), map.rotated(), view, state) {
        for (const world::VehicleCar& car : map.vehicle_cars()) {
            cars_[car_index(car.x, car.y, car.level)].push_back(car);
        }
        if (view.portal_tunnels) {
            find_tunnels();
        }
    }
    // Without a map: only lone_sprite() may be used (the cell accessors would read empty layers).
    CellPainter(MapRenderer& r, Framebuffer8& fb, const world::MapFiles& files, bool map_rotated,
                const MapViewport& view, const MapViewState& state)
        : r_(r),
          t_(r.view_tables_),
          fb_(fb),
          files_(files),
          view_(view),
          state_(state),
          d_(view.deepest_level),
          half_(view.zoom == 2),
          rot_(view.rotated || map_rotated) {
        hd_ = r.hd_canvas_;
        if (hd_ != nullptr && r.hd_sprites_ != nullptr && !half_ && r.hd_sprites_->scale == hd_->scale()) {
            hd_set_ = r.hd_sprites_;
        }
        clip_x0_ = std::max(view.redraw.x, 0);
        clip_y0_ = std::max(view.redraw.y, 0);
        clip_x1_ = std::min(view.redraw.x + view.redraw.w, fb.width());
        clip_y1_ = std::min(view.redraw.y + view.redraw.h, fb.height());
        // Terrain clips in 8-pixel columns: x0 and (x1 + 1) rounded down to multiples of 8 (step 6 of "Terrain").
        terrain_x0_ = std::max(floor8(view.redraw.x), 0);
        terrain_x1_ = std::min(floor8(view.redraw.x + view.redraw.w), fb.width());  // exclusive
        // Half size: the terrain's bottom limit B is the row below the view, inclusive (maps.md, B = 448).
        half_terrain_y1_ = std::min(view.redraw.y + view.redraw.h, fb.height() - 1);
        // The per-cell clip tests run in virtual full-size coordinates (scaled about the view origin).
        vclip_y0_ = virtual_y(view.redraw.y);
        vclip_y1_ = virtual_y(view.redraw.y + view.redraw.h);
    }

    // `152e:2066` for one sprite outside the cell loop (the A4.FMT tile pictures, ui.md 2.10): `frame` stands for
    // bits 6-7 of the height byte the routine reads.
    void lone_sprite(std::uint16_t id, int x, int y, int frame) {
        f_ = frame & 3;
        special(id, x, y);
    }

    // HD writes go to `rec` instead of the HD target (full size only).
    void record(HdMapRecording* rec) noexcept {
        if (rec != nullptr && !half_) {
            rec_ = rec;
            hd_ = nullptr;
            hd_set_ = nullptr;
            rec_->clip = {clip_x0_, clip_y0_, clip_x1_ - clip_x0_, clip_y1_ - clip_y0_};
        }
    }

    // Remake extra (MapViewport::world_edge): the finished edge of `world`, clipped to `outer` (the caller's redraw
    // rectangle), drawn after the cells: the earth slab (kWorldEdgeBand rows below the front edge, kWorldEdgeSide
    // columns beside the left and right edge, half of both at half size; the water colour where the edge cell has
    // water on its ground level, the outermost rows/columns darker) and the neutral void colour on everything else.
    // HD gets the same pixels as blocks.
    void edge_frame(Rect outer, Rect world, std::uint8_t water) {
        const int z = half_ ? 2 : 1;
        const Rect screen{0, 0, fb_.width(), fb_.height()};
        const Rect clip = intersect(outer, screen);
        if (rec_ != nullptr) {
            rec_->clip = clip;  // the draw covers all of `outer`
        }
        if (clip.empty()) {
            return;
        }
        const int band = kWorldEdgeBand / z;
        const int side = kWorldEdgeSide / z;
        const Rect slab{world.x - side, world.y, world.w + 2 * side, world.h + band};
        const int deep_y = slab.y + slab.h - kEarthDeepRows / z;
        constexpr int kEdgeRow = (kWorldPixels.y + kWorldPixels.h) / 8;  // 114: its middle is the front edge
        const int deep_w = std::max(1, kEarthDeepRows / z);
        const auto wet_cell = [&](int cx, int row) {
            if (cx < 0 || cx >= world::kMapSize || row < 0 || row >= world::kMapSize) {
                return false;
            }
            type_ = type_at(cx, row);
            const int rows = static_cast<int>(files_.db.size() / world::kDbLevels);
            return type_ < rows && (db(kGroundLevel) == kWater || db(kGroundLevel) == kWaterB);
        };
        const auto fill = [&](Rect r, std::uint8_t c) {
            r = intersect(r, clip);
            // A recorded terrain op covers at most 16 columns (its column mask): wider areas go in pieces.
            for (int x = r.x; x < r.x + r.w; x += 16) {
                const Rect piece{x, r.y, std::min(16, r.x + r.w - x), r.h};
                if (piece.empty()) {
                    continue;
                }
                fb_.fill_rect(piece, c);
                if (hd_ != nullptr) {
                    hd_->fill(piece, c);
                }
                if (rec_ != nullptr) {
                    rec_->ops.push_back(
                        {.kind = HdMapOp::Kind::terrain,
                         .wall = piece.h,
                         .wall_index = c,
                         .columns = static_cast<std::uint16_t>((1U << static_cast<unsigned>(piece.w)) - 1U),
                         .at = {piece.x, piece.y},
                         .box = piece});
                }
            }
        };
        // Neutral background around the slab.
        fill({clip.x, clip.y, clip.w, slab.y - clip.y}, kVoid);
        fill({clip.x, slab.y + slab.h, clip.w, clip.y + clip.h - slab.y - slab.h}, kVoid);
        fill({clip.x, slab.y, slab.x - clip.x, slab.h}, kVoid);
        fill({slab.x + slab.w, slab.y, clip.x + clip.w - slab.x - slab.w, slab.h}, kVoid);
        const Rect rows = intersect(slab, clip);
        if (rows.empty()) {
            return;
        }
        // Front band: a run of one kind per at most 16 columns.
        const int front_stagger = (kEdgeRow & 1) * 16;
        const auto wet_front = [&](int x) {
            const int map_x = (std::clamp(x, world.x, world.x + world.w - 1) - view_.origin.x) * z + view_.cell_x * 32 +
                              view_.scroll.x;
            return wet_cell(floor_div(map_x + 16 - front_stagger, 32), kEdgeRow);
        };
        const Rect front{slab.x, world.y + world.h, slab.w, band};
        const Rect fr = intersect(front, clip);
        for (int x = fr.x; x < fr.x + fr.w;) {
            const bool wet = wet_front(x);
            int end = x + 1;
            while (end < fr.x + fr.w && end - x < 16 && wet_front(end) == wet) {
                ++end;
            }
            if (wet) {
                fill({x, front.y, end - x, front.h}, water);
            } else {
                fill({x, front.y, end - x, deep_y - front.y}, kEarth);
                fill({x, deep_y, end - x, front.y + front.h - deep_y}, kEarthDeep);
            }
            x = end;
        }
        // Side bands: runs of rows, the cell of the world's first or last column in that row.
        const auto wet_side = [&](int y, bool right) {
            const int map_y = (y - view_.origin.y) * z + view_.cell_y * 8 + view_.scroll.y;
            const int row = floor_div(map_y, 8);
            const int stagger = (row & 1) * 16;
            const int map_x = right ? kWorldPixels.x + kWorldPixels.w - 1 : kWorldPixels.x;
            return wet_cell(floor_div(map_x + 16 - stagger, 32), row);
        };
        const int y0 = std::max(world.y, clip.y);
        const int y1 = std::min(world.y + world.h, clip.y + clip.h);
        for (const bool right : {false, true}) {
            const int x = right ? world.x + world.w : world.x - side;
            const int deep_x = right ? x + side - deep_w : x;
            for (int y = y0; y < y1;) {
                const bool wet = wet_side(y, right);
                int end = y + 1;
                while (end < y1 && wet_side(end, right) == wet) {
                    ++end;
                }
                if (wet) {
                    fill({x, y, side, end - y}, water);
                } else {
                    fill({x, y, side, end - y}, kEarth);
                    fill({deep_x, y, deep_w, end - y}, kEarthDeep);
                }
                y = end;
            }
        }
    }

    void run() {
        const CellRange cells = redraw_cells(view_);
        OA4_LOG_TRACE("render", "map view: cells x {}..{} y {}..{}, D {}, zoom {}, rotated {}", cells.x0, cells.x1 - 1,
                      cells.y0, cells.y1 - 1, d_, view_.zoom, rot_);
        for (int y = std::max(cells.y0, 0); y < cells.y1; ++y) {
            for (int x = std::max(cells.x0, 0); x < cells.x1; ++x) {
                cell(x, y);
            }
        }
    }

private:
    enum class Next : std::uint8_t { level, stop_cell };

    static int car_index(int x, int y, int level) noexcept { return (y * world::kMapSize + x) * kLevels + level; }

    // MapViewport::portal_tunnels (#218): the cells from every portal near the map edge to the edge, drawn as its
    // tunnel. Portals stand only there (the edge band, the portal band of sim::transport::in_portal_band: rows up to
    // 2 x 11 + 1 and from 113, columns 0, 1 and from 124), so only those cells are searched.
    void find_tunnels() {
        constexpr int kTopRows = 2 * (world::kDrLevels - 1) + 2;
        constexpr int kBottomRow = 113;
        constexpr int kSideColumns = 2;
        constexpr int kRightColumn = 124;
        for (int y = 0; y < world::kMapSize; ++y) {
            const bool whole_row = y < kTopRows || y >= kBottomRow;
            for (int x = 0; x < world::kMapSize; ++x) {
                if (!whole_row && x >= kSideColumns && x < kRightColumn) {
                    x = kRightColumn - 1;
                    continue;
                }
                for (int level = 0; level < world::kDrLevels; ++level) {
                    if (map_piece(files_, x, y, level) != kPortalPiece) {
                        continue;
                    }
                    const PortalTunnel tunnel = portal_tunnel(files_, t_.track_kind, x, y, level);
                    for (const Point c : portal_tunnel_cells(files_, t_.track_kind, x, y, level)) {
                        tunnels_.emplace(car_index(c.x, c.y, level), tunnel);
                    }
                }
            }
        }
    }

    // --- layers (the accessors of maps.md; the 180 degree view reads the mirrored cell) ---------------------------

    [[nodiscard]] std::size_t phys(int x, int y) const noexcept {
        const int px = rot_ ? world::kMapSize - 1 - x : x;
        const int py = rot_ ? world::kMapSize - 1 - y : y;
        return static_cast<std::size_t>(py) * world::kMapSize + static_cast<std::size_t>(px);
    }
    [[nodiscard]] std::uint16_t mr_at(std::size_t i) const noexcept {
        return static_cast<std::uint16_t>(files_.mr[2 * i] | (files_.mr[2 * i + 1] << 8U));
    }
    [[nodiscard]] int type_at(int x, int y) const noexcept {
        const std::size_t i = phys(x, y);
        const int ext = files_.mx.empty() ? 0 : files_.mx[i] << 9;  // unlimited catalogue (saves.md 13)
        return static_cast<int>(files_.mb[i] + (((mr_at(i) >> 12U) & 3U) << 8U)) + ext;
    }
    // Height accessor `1f6e:1c2e`: rotated, bits 0-5 come from the next linear cell after the mirrored one (its
    // right neighbour; the byte after the layer reads as 0 here), bits 6-7 from the mirrored cell.
    [[nodiscard]] int height_at(int x, int y) const noexcept {
        const std::size_t i = phys(x, y);
        if (!rot_) {
            return files_.mh[i];
        }
        const int corner = i + 1 < files_.mh.size() ? (files_.mh[i + 1] & 0x3F) : 0;
        return corner | (files_.mh[i] & 0xC0);
    }
    [[nodiscard]] world::CornerHeights corners_at(int x, int y) const noexcept {
        const auto clamp = [](int v) { return std::clamp(v, 0, world::kMapSize - 1); };
        const auto h = [&](int cx, int cy) { return height_at(clamp(cx), clamp(cy)) & 0x3F; };
        const int xs = x + (y & 1);
        return world::CornerHeights{{h(xs, y - 1), h(x, y), h(x + 1, y), h(xs, y + 1)}};
    }
    [[nodiscard]] std::uint16_t db(int level) const {
        return files_.db[static_cast<std::size_t>(type_) * world::kDbLevels + static_cast<std::size_t>(level)];
    }
    [[nodiscard]] std::uint16_t dr(int level) const {
        return files_.dr[static_cast<std::size_t>(entry_) * world::kDrLevels + static_cast<std::size_t>(level)];
    }

    // --- coordinates ---------------------------------------------------------------------------------------------

    [[nodiscard]] int virtual_y(int y) const noexcept { return half_ ? 2 * (y - view_.origin.y) + view_.origin.y : y; }
    // Screen position of a sprite at virtual position (x, y) (`152e:1cfe` maps it back at half size; C division).
    [[nodiscard]] Point to_screen(int x, int y) const noexcept {
        if (!half_) {
            return {x, y};
        }
        return {(x - view_.origin.x) / 2 + view_.origin.x, (y - view_.origin.y) / 2 + view_.origin.y};
    }

    // --- primitives -------------------------------------------------------------------------------------------

    [[nodiscard]] const formats::Sprite* sprite_of(std::uint16_t id) const {
        const std::vector<formats::Sprite>& set = half_ ? r_.half_sprites_ : r_.graphics_.sprites;
        return id < set.size() ? &set[id] : nullptr;
    }

    // Copies `rows` rows of sprite `id` (all if negative; the half sprite at half size) with its top-left corner at
    // (x, y), clipped, index 0 transparent.
    void blit(std::uint16_t id, int x, int y, bool mirrored, int rows = -1, const world::VehicleCar* car = nullptr) {
        const formats::Sprite* s = sprite_of(id);
        if (s == nullptr) {
            OA4_LOG_WARN("render", "cell ({}, {}) level {}: sprite id {:#x} does not exist; skipped", x_, y_, level_,
                         id);
            return;
        }
        const int height = static_cast<int>(s->image.height);
        const int count = rows < 0 ? height : std::min(rows, height);
        if (count <= 0) {
            return;  // empty sprite: nothing drawn, nothing traced
        }
        if (r_.trace_ != nullptr) {
            r_.trace_->push_back({.kind = MapDrawCall::Kind::sprite,
                                  .cell_x = x_,
                                  .cell_y = y_,
                                  .level = level_,
                                  .id = id,
                                  .at = {x, y},
                                  .mirrored = mirrored});
        }
        const int width = static_cast<int>(s->image.width);
        if (rec_ != nullptr) {
            const Rect box = intersect({x, y, width, count}, rec_->clip);
            if (!box.empty()) {
                rec_->ops.push_back({.kind = HdMapOp::Kind::sprite,
                                     .mirrored = mirrored,
                                     .car = car != nullptr,
                                     .model = car != nullptr ? car->model : std::uint8_t{0},
                                     .id = id,
                                     .rows = count,
                                     .at = {x, y},
                                     .box = box});
            }
        }
        // HD art of this sprite (D6 (b)): drawn from its own image; the 8-bit framebuffer keeps the original.
        const formats::HdImage* hd_image = hd_set_ != nullptr ? hd_set_->find(id) : nullptr;
        for (int row = 0; row < count; ++row) {
            const int sy = y + row;
            if (sy < clip_y0_ || sy >= clip_y1_) {
                continue;
            }
            const std::span<std::uint8_t> line = fb_.row(sy);
            const std::size_t src_row = static_cast<std::size_t>(row) * s->image.width;
            for (int col = 0; col < width; ++col) {
                const int sx = x + col;
                if (sx < clip_x0_ || sx >= clip_x1_) {
                    continue;
                }
                const int src_col = mirrored ? width - 1 - col : col;
                std::uint8_t v = s->image.pixels[src_row + static_cast<std::size_t>(src_col)];
                if (v == 0) {
                    continue;
                }
                if (car != nullptr) {
                    v = recolour_vehicle_pixel(t_, car->model, v);
                }
                line[static_cast<std::size_t>(sx)] = v;
                if (hd_image == nullptr) {
                    hd_put(sx, sy, v);
                }
            }
        }
        if (hd_image != nullptr) {
            std::array<std::uint8_t, 256> livery{};
            if (car != nullptr) {
                for (std::size_t i = 0; i < livery.size(); ++i) {
                    livery[i] = recolour_vehicle_pixel(t_, car->model, static_cast<std::uint8_t>(i));
                }
            }
            hd_->blit(*hd_image, {x, y}, {clip_x0_, clip_y0_, clip_x1_ - clip_x0_, clip_y1_ - clip_y0_},
                      {.mirrored = mirrored,
                       .transparent_zero = true,
                       .max_rows = rows < 0 ? -1 : count,
                       .remap = car != nullptr ? &livery : nullptr,
                       .reference = hd_set_->reference});
        }
    }

    // The block of a pixel just written to the framebuffer, in the HD target (if any).
    void hd_put(int x, int y, std::uint8_t v) noexcept {
        if (hd_ != nullptr) {
            hd_->put({x, y}, v);
        }
    }

    // The sprite's own y offset ((offset + 1) / 2 at half size).
    [[nodiscard]] int offset_of(std::uint16_t id) const {
        const formats::Sprite* s = sprite_of(id);
        return s != nullptr ? static_cast<int>(s->y_offset) : 0;
    }

    // 180 degree view (maps.md "180 degree view"): ids that are not drawn, and the remap of the rest.
    [[nodiscard]] static bool rotation_drops(std::uint16_t id) noexcept {
        return (id >= 0x12 && id <= 0x1B) || id == 0x1D || id == 0xC6 || (id >= 0x140 && id <= 0x18B) ||
               (id >= 0x190 && id <= 0x196) || id == 0x1A5;
    }
    [[nodiscard]] std::uint16_t rotation_remap(std::uint16_t id) const noexcept {
        const auto& m = t_.rotate_remap;
        if (id < 0xE0) {
            return m[id];
        }
        if (id >= 0x128 && id <= 0x133) {
            return static_cast<std::uint16_t>(0x100 + m[id - 0x48U]);
        }
        if (id >= 0x1D0 && id <= 0x1D3) {
            return static_cast<std::uint16_t>(0x100 + m[id - 0xE4U]);
        }
        if (id >= 0x1EC && id <= 0x1EF) {
            return static_cast<std::uint16_t>(0x100 + m[id - 0xFCU]);
        }
        return id;
    }

    // `152e:2066`: special ids and mirroring; (sx, sy) = screen position of the sprite before its own y offset.
    void special(std::uint16_t id, int sx, int sy, const world::VehicleCar* car = nullptr) {
        if (id == 0x38 || id == 0x3B) {
            id = 0x0C;
        } else if (id == 0xC7) {
            id = state_.sprite_c7;
        }
        if (rot_) {
            if (rotation_drops(id)) {
                return;
            }
            id = rotation_remap(id);
        }
        const int unit = half_ ? 2 : 4;  // pixels per step of the MH-driven shifts
        int dy = 0;
        if (id >= 0x14C && id <= 0x18B && id % 16 >= 12) {
            dy += (id % 16 - f_ - 12) * unit;
        }
        if (id >= 0x70 && id <= 0x77) {
            int r = t_.water_rows[static_cast<std::size_t>(4 * (id - 0x70) + f_)];
            if (half_) {
                r /= 2;  // partial drawer: height[0x3F] / 2 (the half sprite's height), frame offset r / 2
            }
            const formats::Sprite* overlay = sprite_of(kWaterOverlay);
            const int rows = (overlay != nullptr ? static_cast<int>(overlay->image.height) : 0) - r;
            if (rows > 0) {
                blit(kWaterOverlay, sx, sy + offset_of(kWaterOverlay) + r, false, rows);
            }
            dy -= unit * f_;
        }
        if (id == kComposite) {
            blit(1, sx, sy + offset_of(1), false);
            blit(kComposite, sx, sy + offset_of(kComposite) + (half_ ? 4 : 8), false);
            blit(kComposite, sx, sy + offset_of(kComposite), false);
            return;
        }
        const world::ResolvedSprite m = r_.resolver_.mirror(id);
        blit(m.id, sx, sy + dy + offset_of(m.id), m.mirrored, -1, car);
    }

    // `152e:1cfe`: the sprite filter, then the variant, then special() at Yc - 16. `flag_level` = the level the
    // "above the cut" flag DS:0x5D58 was last set for (differs from `level` only for the tower roof).
    void level_sprite(std::uint16_t id, int level, int yc, int flag_level) {
        if ((id == kSoil && level != d_) || d_ < flag_level || ((id == kWater || id == kWaterB) && r_.water_skip_) ||
            (id == 0x0F && level < d_)) {
            return;
        }
        if (level == d_) {
            if (id == 0xBD) {
                id = 9;
            } else if (id == 0xBC) {
                id = 6;
            } else if (id == 0xB3) {
                id = 0xA;
            } else if (id >= 0x101 && id <= 0x110 && raw_low_ == d_) {
                id = 2;  // a tower storey on ground at the cut level shows as ground (no mesh offset)
            }
        }
        const int saved = level_;
        level_ = level;
        // Variants use the view coordinates and the unmirrored MR word (maps.md, also in the 180 degree view).
        const Point p = to_screen(sx_, yc - kLevelPixels);
        const auto [vx, vy] = piece_rule_cell(level);
        special(r_.resolver_.variant(id, vx, vy, level, mr_view_), p.x, p.y);
        level_ = saved;
    }
    void level_sprite(std::uint16_t id, int level, int yc) { level_sprite(id, level, yc, level); }

    // The view cell whose position rule picks the piece at `level` (#195, world::MapData::piece_rule_cell): the cell
    // itself, or for a freely placed building the cell moved back by its piece entry's shift (map coordinates, so the
    // 180 degree view mirrors there and back).
    [[nodiscard]] std::pair<int, int> piece_rule_cell(int level) const noexcept {
        if (files_.pieces.empty()) {
            return {x_, y_};
        }
        const std::uint16_t e = files_.pieces[phys(x_, y_)];
        if (!core::pieces::present(e) || core::pieces::level_of(e) != level) {
            return {x_, y_};
        }
        const int px = rot_ ? world::kMapSize - 1 - x_ : x_;
        const int py = rot_ ? world::kMapSize - 1 - y_ : y_;
        const core::pieces::MapCell r = core::pieces::rule_cell(px, py, level, e);
        return rot_ ? std::pair{world::kMapSize - 1 - r.x, world::kMapSize - 1 - r.y} : std::pair{r.x, r.y};
    }

    [[nodiscard]] std::uint16_t mesh_id(std::uint16_t id) const noexcept {
        return id < 2 ? static_cast<std::uint16_t>(id + state_.mesh) : id;
    }

    [[nodiscard]] bool terrain_id(std::uint16_t id) const noexcept {
        return std::ranges::find(t_.terrain_ids, id) != t_.terrain_ids.end();
    }

    // --- terrain ("Terrain", "Half-size view" steps 5-6) ---------------------------------------------------------

    void terrain(int p7, int p8, int p11) {
        std::array<int, 4> c = raw_.c;
        TerrainFlags f{.p7 = p7, .p8 = p8, .p11 = p11, .p12 = 1, .p13 = raw_low_ < kGroundLevel ? 1 : 0};
        for (int& v : c) {
            if (v > 4 * d_) {
                v = 4 * d_;
                f.p12 = 0;
            }
        }
        if (r_.trace_ != nullptr) {
            r_.trace_->push_back({.kind = MapDrawCall::Kind::terrain,
                                  .cell_x = x_,
                                  .cell_y = y_,
                                  .level = level_,
                                  .at = {sx_, sy_},
                                  .corners = c,
                                  .flags = {f.p7, f.p8, f.p11, f.p12, f.p13}});
        }
        const TerrainShape shape = terrain_shape(t_, c, f, water3_, state_.mesh, sy_);
        if (!shape.visible) {
            return;
        }
        if (!half_) {
            for (std::size_t i = 0; i < shape.halves.size(); ++i) {
                full_half(shape.halves[i], i == 1, sx_ + 16 * static_cast<int>(i), shape.flag);
            }
            return;
        }
        // Half size: whole 8-pixel halves are clipped horizontally.
        const int hx = (sx_ - view_.origin.x) / 2 + view_.origin.x;
        const int hy = (sy_ - 17 - view_.origin.y) / 2 + view_.origin.y;
        const int left = clip_x0_;
        const int right = clip_x1_ - 1;
        bool draw_left = true;
        bool draw_right = true;
        if (view_.pixel_clip) {
            // Each half that reaches into the clip; put_half cuts its pixels at the clip's edges.
            draw_left = hx + 7 >= left && hx <= right;
            draw_right = hx + 15 >= left && hx + 8 <= right;
        } else if (hx < left) {
            draw_left = false;
            draw_right = hx + 15 >= left;
        } else if (right < hx + 15) {
            draw_right = false;
            draw_left = right >= hx;
        }
        for (std::size_t i = 0; i < 2; ++i) {
            if ((i == 0 && draw_left) || (i == 1 && draw_right)) {
                half_half(half_terrain(t_, shape.halves[i], c[0], hx, hy, i == 1), shape.halves[i], i == 1, shape.flag);
            }
        }
    }

    // Pixel column hx + col of a terrain half: the original clips whole 8-pixel columns (cell x positions are
    // multiples of 16 there); with the remake's pixel scroll the columns are no longer aligned, so it clips per pixel.
    [[nodiscard]] bool terrain_column_visible(int hx, int col) const noexcept {
        if (view_.scroll.x != 0 || view_.pixel_clip) {
            const int x = hx + col;
            return x >= clip_x0_ && x < clip_x1_;
        }
        const int cx = hx + (col & ~7);
        return cx >= terrain_x0_ && cx + 8 <= terrain_x1_;
    }

    [[nodiscard]] static int wall_index(int colour) noexcept {
        if (colour == 7) {
            return 0x78;
        }
        return colour == 1 ? 0x1F : (colour == 0x11 ? kSoilColour : colour);
    }

    // `2f1f:0002`: one half (16 pixels) = surface rows from the mask, then a wall rectangle below them.
    void full_half(const TerrainHalf& h, bool right, int hx, int flag) {
        const int surface_colour = h.surface_colour == 7 ? 0x78 : h.surface_colour;
        if (rec_ != nullptr) {
            record_half(h, right, hx, surface_colour, flag);
        }
        if (h.rows >= 1 && surface_colour != 0) {
            const std::size_t mask = static_cast<std::size_t>(h.shape) * kSlopeMaskBytes;
            for (int row = 0; row < h.rows && row < kSlopeMaskSide; ++row) {
                const int y = h.top + row;
                if (y < clip_y0_ || y >= clip_y1_) {
                    continue;
                }
                const std::span<std::uint8_t> line = fb_.row(y);
                for (int col = 0; col < 16; ++col) {
                    if (!terrain_column_visible(hx, col)) {
                        continue;
                    }
                    const std::uint8_t v =
                        r_.graphics_
                            .masks[mask + static_cast<std::size_t>(row * kSlopeMaskSide + col + (right ? 16 : 0))];
                    if (v != 0) {
                        const std::uint8_t px = terrain_surface_pixel(v, surface_colour, flag);
                        line[static_cast<std::size_t>(hx + col)] = px;
                        hd_put(hx + col, y, px);
                    }
                }
            }
        }
        if (h.wall >= 1 && h.wall_colour != 0) {
            const auto colour = static_cast<std::uint8_t>(wall_index(h.wall_colour));
            for (int row = 0; row < h.wall; ++row) {
                const int y = h.top + h.rows + row;
                if (y < clip_y0_ || y >= clip_y1_) {
                    continue;
                }
                const std::span<std::uint8_t> line = fb_.row(y);
                for (int col = 0; col < 16; ++col) {
                    if (terrain_column_visible(hx, col)) {
                        line[static_cast<std::size_t>(hx + col)] = colour;
                        hd_put(hx + col, y, colour);
                    }
                }
            }
        }
    }

    // The HD write of full_half: which rows and columns it draws in which colours.
    void record_half(const TerrainHalf& h, bool right, int hx, int surface_colour, int flag) {
        const bool surface = h.rows >= 1 && surface_colour != 0;
        const bool wall = h.wall >= 1 && h.wall_colour != 0;
        std::uint16_t columns = 0;
        int c0 = 16;
        int c1 = 0;
        for (int col = 0; col < 16; ++col) {
            if (terrain_column_visible(hx, col)) {
                columns = static_cast<std::uint16_t>(columns | (1U << static_cast<unsigned>(col)));
                c0 = std::min(c0, col);
                c1 = col + 1;
            }
        }
        if ((!surface && !wall) || columns == 0) {
            return;
        }
        const int y0 = surface ? h.top : h.top + h.rows;
        const int y1 = wall ? h.top + h.rows + h.wall : h.top + std::min(h.rows, kSlopeMaskSide);
        const Rect rows_box =
            intersect({hx + c0, y0, c1 - c0, y1 - y0}, {hx + c0, rec_->clip.y, c1 - c0, rec_->clip.h});
        if (rows_box.empty()) {
            return;
        }
        rec_->ops.push_back(
            {.kind = HdMapOp::Kind::terrain,
             .mirrored = right,
             .surface = surface,
             .id = h.shape,
             .rows = h.rows,
             .wall = wall ? h.wall : 0,
             .mask_one = surface ? terrain_surface_pixel(1, surface_colour, flag) : std::uint8_t{0},
             .mask_two = surface ? terrain_surface_pixel(2, surface_colour, flag) : std::uint8_t{0},
             .wall_index = wall ? static_cast<std::uint8_t>(wall_index(h.wall_colour)) : std::uint8_t{0},
             .columns = columns,
             .at = {hx, h.top},
             .box = rows_box});
    }

    // Half-size terrain pixel: rows T..B inclusive (B is the row below the view, listed in overflow()).
    void put_half(int x, int y, std::uint8_t v) {
        if (y < clip_y0_ || y > half_terrain_y1_ || x < 0 || x >= fb_.width()) {
            return;
        }
        if (view_.pixel_clip && (x < clip_x0_ || x >= clip_x1_)) {
            return;
        }
        fb_.row(y)[static_cast<std::size_t>(x)] = v;
        hd_put(x, y, v);
        if (y >= clip_y1_) {
            r_.overflow_.push_back({{x, y}, v});
        }
    }

    // `2f1f:0002` in half mode: the 16 x 16 mask drawn into an 8-pixel column, rows top..top + rows inclusive (one
    // more than the surface height), then the wall rows top + rows .. top + rows + wall inclusive.
    void half_half(const HalfTerrain& h, const TerrainHalf& full, bool right, int flag) {
        const int surface_colour = full.surface_colour == 7 ? 0x78 : full.surface_colour;
        const std::vector<std::uint8_t>& masks = r_.graphics_.masks16;
        if (h.rows >= 1 && surface_colour != 0) {
            const std::size_t mask = static_cast<std::size_t>(full.shape) * kHalfMaskBytes;
            for (int row = 0; row <= h.rows; ++row) {
                for (int col = 0; col < 8; ++col) {
                    // A row past 15 reads on into the next mask, as the original's copy does.
                    const std::size_t at = mask + static_cast<std::size_t>(row * kHalfMaskSide + col + (right ? 8 : 0));
                    const std::uint8_t v = at < masks.size() ? masks[at] : std::uint8_t{0};
                    if (v != 0) {
                        put_half(h.x + col, h.top + row, terrain_surface_pixel(v, surface_colour, flag));
                    }
                }
            }
        }
        if (h.wall >= 1 && full.wall_colour != 0) {
            const auto colour = static_cast<std::uint8_t>(wall_index(full.wall_colour));
            for (int y = h.top + h.rows; y <= h.top + h.rows + h.wall; ++y) {
                for (int col = 0; col < 8; ++col) {
                    put_half(h.x + col, y, colour);
                }
            }
        }
    }

    // --- per cell ----------------------------------------------------------------------------------------------

    // Step 3: the terrain part of a level. Returns whether the sprite part (step 4) follows.
    bool terrain_part(std::uint16_t id, int k, int yc) {
        // The tests use the corners capped to 4 D; the raw values are named as such.
        std::array<int, 4> c = raw_.c;
        for (int& v : c) {
            v = std::min(v, 4 * d_);
        }
        const bool flat = c[0] == c[1] && c[1] == c[2] && c[2] == c[3] && (c[0] & 3) == 0;
        const bool k57 = k == 5 || k == 7;
        if (flat) {
            const bool keep = (id == kNone && level_ >= kGroundLevel && raw_.max() > kGroundQuarters) ||
                              (id == kNone && level_ < kGroundLevel) || terrain_id(id);
            if (!keep) {
                return true;
            }
        }
        const int p11 = d_ == kAboveGround ? 2 : 0;
        const bool water = id == kWater || id == kWaterB;
        bool three = false;
        for (const int v : c) {
            if ((v & 3) == 0 && std::ranges::count(c, v) >= 3) {
                three = true;
            }
        }
        if (three && raw_low_ <= level_) {
            if (id < kNone && type_ != 0) {
                if (water) {
                    if (d_ == kAboveGround) {
                        level_sprite(id, level_, yc);
                        terrain(0, 2, p11);
                        return true;
                    }
                    terrain(0, 0, 1);
                    return k57;
                }
                level_sprite(mesh_id(id), level_, yc);
            }
            terrain(0, 0, p11);
            return k57;
        }
        if (water && water3_) {
            level_sprite(id, level_, yc);
            terrain(1, 2, p11);
            return true;
        }
        if (!(level_ < kGroundLevel && id == kNone && !terrain_id(db(kGroundLevel)))) {
            terrain(1, 0, p11);
        }
        if (t_.kind_continues[static_cast<std::size_t>(k + 128)] == 1 || (id >= 0x20 && id < 0x30)) {
            return true;
        }
        return k57;
    }

    void vehicles(int yc, std::uint16_t track) {
        const int px = rot_ ? world::kMapSize - 1 - x_ : x_;  // records hold map coordinates
        const int py = rot_ ? world::kMapSize - 1 - y_ : y_;
        const auto it = cars_.find(car_index(px, py, level_));
        if (it == cars_.end()) {
            return;
        }
        for (const world::VehicleCar& car : it->second) {
            int raise = 0;
            if (car.sprite < 0x18C && car.sprite % 16 >= 12) {
                raise = (track % 4) * 4;
            }
            const Point p = to_screen(sx_, yc - kLevelPixels - raise);
            special(car.sprite, p.x, p.y, &car);
        }
    }

    // Step 4 for an office tower ("Office towers"). Advances `level` / `yc` past the tower.
    Next tower(std::uint16_t id, int& level, int& yc) {
        const std::size_t k = static_cast<std::size_t>(id - kTowerFirst);
        const int a = files_.ma[phys(x_, y_)];
        const int n = (a & 7) + 1;
        const world::TowerEntry& entry = t_.towers[k];
        const int base = level;
        for (int i = 0; i < n; ++i) {
            const int yi = yc - kLevelPixels * i;
            if (yi < vclip_y0_ - kLevelPixels) {
                return Next::stop_cell;
            }
            if (yi >= vclip_y1_ + kLevelPixels) {
                continue;
            }
            if (i == 0) {
                level_sprite(kTowerGround, base, yi);
            }
            level_sprite(static_cast<std::uint16_t>(0x100 + entry.storey[static_cast<std::size_t>(i)]), base + i, yi);
        }
        if (d_ != raw_low_ && d_ > n + 1) {
            const int lo = a & 7;
            const int hi = (a >> 4) & 7;
            std::uint16_t roof = kNone;
            if (lo < hi) {
                roof = t_.roof_growing[k];
                if (roof == 0x115 && (x_ + y_) % 9 == 2) {
                    roof = 0x100;
                }
            } else if ((a & 8) != 0) {
                roof = t_.roof_done[k];
                if (roof == 0x117 && (x_ + y_) % 11 == 6) {
                    roof = 0x116;
                }
            }
            const int roof_level = base + n - ((k == 5 && entry.variant == 7) ? 1 : 0);
            const int yr = yc - kLevelPixels * (roof_level - base);
            if (roof != kNone) {
                if (yr < vclip_y0_ - kLevelPixels) {
                    return Next::stop_cell;
                }
                if (yr < vclip_y1_ + kLevelPixels) {
                    // The cut flag is not set again for the roof: it keeps the last storey's.
                    level_sprite(roof, roof_level, yr, base + n - 1);
                }
            }
        }
        // Quirk: the counter ends one level above the roof while the screen y stays at the roof.
        level = base + n + 1;
        yc -= kLevelPixels * n;
        return Next::level;
    }

    // The track piece at view cell (x, y) on `level`, kNone off the map.
    [[nodiscard]] std::uint16_t piece_at(int x, int y, int level) const {
        if (x < 0 || y < 0 || x >= world::kMapSize || y >= world::kMapSize) {
            return kNone;
        }
        const auto entry = static_cast<std::size_t>(mr_at(phys(x, y)) & 0x3FFU);
        return files_.dr[entry * world::kDrLevels + static_cast<std::size_t>(level)];
    }
    [[nodiscard]] bool water_cell(int x, int y) const {
        const int type = type_at(x, y);
        if (static_cast<std::size_t>(type + 1) * world::kDbLevels > files_.db.size()) {
            return false;
        }
        const std::uint16_t id = files_.db[static_cast<std::size_t>(type) * world::kDbLevels + kGroundLevel];
        return id == kWater || id == kWaterB || (id >= 0x70 && id <= 0x77);  // sea, lake and the animated water
    }
    // Modern (#149): a Super Project guideway over water without a pillar (0x66 / 0x67) that has another one beside it,
    // i.e. a gap of more than the original's single pillar-less cell - where a ship lane takes the pillars away.
    [[nodiscard]] bool deep_girder(std::uint16_t track) const {
        if ((track != 0x66 && track != 0x67) || dr(kGroundLevel) == 0x37 || !water_cell(x_, y_)) {
            return false;
        }
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                const std::uint16_t n = piece_at(x_ + dx, y_ + dy, 4);
                if ((dx != 0 || dy != 0) && (n == 0x66 || n == 0x67) && water_cell(x_ + dx, y_ + dy)) {
                    return true;
                }
            }
        }
        return false;
    }

    // Step 4: the sprite part of a level.
    Next sprite_part(std::uint16_t id, std::uint16_t track, int k, int& level, int& yc) {
        r_.water_skip_ = true;
        if (d_ >= kGroundLevel && id >= kTowerFirst && id <= kTowerLast) {
            return tower(id, level, yc);
        }
        if (yc < vclip_y0_ - kLevelPixels) {
            return Next::stop_cell;
        }
        if (yc >= vclip_y1_ + kLevelPixels) {
            return Next::level;
        }
        if (type_ != 0 && id < kNone) {
            level_sprite(mesh_id(id), level, yc);
        }
        if (!tunnels_.empty() && level < kTrackLevels) {
            const int px = rot_ ? world::kMapSize - 1 - x_ : x_;
            const int py = rot_ ? world::kMapSize - 1 - y_ : y_;
            if (const auto it = tunnels_.find(car_index(px, py, level)); it != tunnels_.end()) {
                // Modern (#218): a cell between a portal and the map edge, drawn as the portal's tunnel.
                level_sprite(it->second.back, level, yc);
                level_sprite(it->second.mouth, level, yc);
                return Next::level;
            }
        }
        if (level >= kTrackLevels || entry_ == 0 || k == 0) {
            return Next::level;
        }
        if (level < kGroundLevel && d_ > level && (k == 4 || k == 8)) {
            const unsigned q = track & 3U;
            level_sprite(q <= 1 ? 0x3A : 0x39, level, yc);
            if (f_ == 3 && (q == 0 || q == 2)) {
                level_sprite(q == 0 ? 0x39 : 0x3A, level, yc);
            } else if (f_ == 0 && (q == 1 || q == 3)) {
                level_sprite(q == 1 ? 3 : 7, level, yc);
            }
        }
        if (track == kPortalPiece && view_.portal_tunnels) {
            // Modern (#133): the portal drawn as the tunnel mouth of its line, back half, vehicles, front half.
            const int px = rot_ ? world::kMapSize - 1 - x_ : x_;
            const int py = rot_ ? world::kMapSize - 1 - y_ : y_;
            if (const PortalTunnel tunnel = portal_tunnel(files_, t_.track_kind, px, py, level); tunnel.mouth != 0) {
                level_sprite(tunnel.back, level, yc);
                vehicles(yc, tunnel.mouth);
                level_sprite(tunnel.mouth, level, yc);
                return Next::level;
            }
        }

        if (view_.project_girders && level == 4 && deep_girder(track)) {
            // Modern (#149): a span without a pillar (a ship lane) gets a deeper girder, the deck copied a little
            // lower.
            for (int n = 3; n >= 1; n -= half_ ? 2 : 1) {  // virtual pixels: half size shows 3 as 1
                level_sprite(track, level, yc + n);
            }
        }
        if (k == 5 || k == 7 || k == 9 || k == 10 || k == 12 || k == 13) {
            level_sprite(static_cast<std::uint16_t>(track - 1), level, yc);
            vehicles(yc, track);
            level_sprite(track, level, yc);
        } else {
            level_sprite(track, level, yc);
            vehicles(yc, track);
        }
        return Next::level;
    }

    void cell(int x, int y) {
        x_ = x;
        y_ = y;
        type_ = type_at(x, y);
        if (const int rows = static_cast<int>(files_.db.size() / world::kDbLevels); type_ >= rows) {
            OA4_LOG_WARN("render", "cell ({}, {}) has cell type {}, DB.DAT holds only {}; cell skipped", x, y, type_,
                         rows);
            return;
        }
        entry_ = static_cast<std::uint16_t>(mr_at(phys(x, y)) & 0x3FFU);
        mr_view_ = mr_at(static_cast<std::size_t>(y) * world::kMapSize + static_cast<std::size_t>(x));
        f_ = height_at(x, y) >> 6;
        raw_ = corners_at(x, y);
        raw_low_ = raw_.lowest_level();
        m_ = std::min(raw_low_, d_);
        water3_ = db(kGroundLevel) == kWater && d_ == kAboveGround;
        const Point p = cell_screen_position(view_, x, y);
        sx_ = p.x;
        sy_ = p.y;
        const bool flat_corners = raw_.min() == raw_.max();

        for (int level = 0, yc = sy_; level < kLevels; ++level, yc -= kLevelPixels) {
            level_ = level;
            if (water3_) {
                r_.water_skip_ = false;
            }
            const std::uint16_t id = db(level);
            const std::uint16_t track = level < kTrackLevels ? dr(level) : kNone;
            const int k = (entry_ != 0 && level < kTrackLevels) ? t_.track_kind[track] : -1;
            const bool may_terrain =
                (k != -3 && id != kSoil && m_ <= level && (d_ >= kGroundLevel || flat_corners || d_ >= m_)) ||
                level < kGroundLevel;
            const bool terrain_here = may_terrain && (level == m_ || (level == kGroundLevel && water3_));
            if (terrain_here && !terrain_part(id, k, yc)) {
                continue;
            }
            if (sprite_part(id, track, k, level, yc) == Next::stop_cell) {
                return;
            }
        }
    }

    MapRenderer& r_;
    const world::ViewTables& t_;
    Framebuffer8& fb_;
    const world::MapFiles& files_;
    const MapViewport& view_;
    const MapViewState& state_;
    const int d_;
    const bool half_;
    const bool rot_;
    HdCanvas* hd_ = nullptr;                                     // HD target (D6 (b)), null = off
    const HdSpriteSet* hd_set_ = nullptr;                        // HD sprites at the target's scale (full size only)
    HdMapRecording* rec_ = nullptr;                              // HD recording (replaces hd_), null = off
    int clip_x0_ = 0, clip_y0_ = 0, clip_x1_ = 0, clip_y1_ = 0;  // real screen clip, exclusive x1/y1
    int terrain_x0_ = 0, terrain_x1_ = 0;
    int half_terrain_y1_ = 0;          // inclusive
    int vclip_y0_ = 0, vclip_y1_ = 0;  // per-cell tests, virtual coordinates
    std::unordered_map<int, std::vector<world::VehicleCar>> cars_;
    std::unordered_map<int, PortalTunnel> tunnels_;  // find_tunnels: cell and level -> the tunnel drawn there

    // Current cell and level.
    int x_ = 0, y_ = 0, level_ = 0;
    int type_ = 0;
    std::uint16_t entry_ = 0;
    std::uint16_t mr_view_ = 0;  // MR word at the view coordinates (variants)
    int f_ = 0;                  // MH bits 6-7
    world::CornerHeights raw_{};
    int raw_low_ = 0;
    int m_ = 0;  // lowest corner level capped to D
    bool water3_ = false;
    int sx_ = 0, sy_ = 0;  // cell screen position (X, Y), virtual at half size
};

void MapRenderer::draw(Framebuffer8& fb, const world::MapData& map, const MapViewport& view,
                       const MapViewState& state) {
    OA4_LOG_SCOPE("MapRenderer::draw", "cell=({}, {}) origin=({}, {}) D={} zoom={} rotated={}", view.cell_x,
                  view.cell_y, view.origin.x, view.origin.y, view.deepest_level, view.zoom, view.rotated);
    if (view.deepest_level < 0 || view.deepest_level >= kLevels) {
        fail("map view: deepest level ", view.deepest_level, " is outside 0..15");
    }
    if (view.zoom != 1 && view.zoom != 2) {
        fail("map view: zoom ", view.zoom, " is not 1 (full size) or 2 (half size)");
    }
    overflow_.clear();
    if (view.zoom == 2 && half_sprites_.empty()) {
        if (graphics_.wide.size() < world::kTotalSpriteIds ||
            graphics_.masks16.size() < kSlopeMaskCount * kHalfMaskBytes) {
            fail("map view: the half-size view needs WIDE.DAT (", world::kTotalSpriteIds, " bytes, have ",
                 graphics_.wide.size(), ") and MT.X16 (", kSlopeMaskCount * kHalfMaskBytes, " bytes, have ",
                 graphics_.masks16.size(), ")");
        }
        half_sprites_.reserve(graphics_.sprites.size());
        for (std::size_t id = 0; id < graphics_.sprites.size(); ++id) {
            half_sprites_.push_back(formats::shrink_half(graphics_.sprites[id], graphics_.wide[id] & 1U));
        }
        OA4_LOG_DEBUG("render", "half-size sprites made for {} ids", half_sprites_.size());
    }
    if (!view.world_edge) {
        CellPainter painter(*this, fb, map, view, state);
        if (hd_record_ != nullptr) {
            hd_record_->ops.clear();
            painter.record(hd_record_);
        }
        painter.run();
        return;
    }
    // Modern edge (#132): the cells only inside the part the original can show, then the band below it.
    const Rect world = world_screen_rect(view);
    MapViewport inner = view;
    inner.redraw = intersect(view.redraw, world);
    CellPainter painter(*this, fb, map, inner, state);
    if (hd_record_ != nullptr) {
        hd_record_->ops.clear();
        painter.record(hd_record_);
    }
    if (!inner.redraw.empty()) {
        painter.run();
    }
    if (water_colour_ == 0) {
        water_colour_ = dominant_colour(graphics_.sprites, kWater);
    }
    painter.edge_frame(view.redraw, world, water_colour_ != 0 ? water_colour_ : kEarth);
}

void MapRenderer::replay_hd(HdCanvas& canvas, const HdSpriteSet* sprites, const HdMapRecording& rec,
                            std::span<const std::uint32_t> which, Rect clip) const {
    const std::int32_t k = canvas.scale();
    const HdSpriteSet* set = sprites != nullptr && sprites->scale == k ? sprites : nullptr;
    const Rect sprite_clip = intersect(clip, rec.clip);
    const Rect terrain_clip = intersect(clip, {clip.x, rec.clip.y, clip.w, rec.clip.h});
    std::array<std::uint8_t, 256> livery{};
    for (const std::uint32_t i : which) {
        const HdMapOp& op = rec.ops[i];
        if (op.kind == HdMapOp::Kind::sprite) {
            const Rect box = intersect(op.box, sprite_clip);
            if (box.empty() || op.id >= graphics_.sprites.size()) {
                continue;
            }
            if (op.car) {
                for (std::size_t v = 0; v < livery.size(); ++v) {
                    livery[v] = recolour_vehicle_pixel(view_tables_, op.model, static_cast<std::uint8_t>(v));
                }
            }
            if (const formats::HdImage* hd = set != nullptr ? set->find(op.id) : nullptr; hd != nullptr) {
                canvas.blit(*hd, op.at, box,
                            {.mirrored = op.mirrored,
                             .transparent_zero = true,
                             .max_rows = op.rows,
                             .remap = op.car ? &livery : nullptr,
                             .reference = set->reference});
                continue;
            }
            const formats::IndexedImage& img = graphics_.sprites[op.id].image;
            const auto width = static_cast<std::int32_t>(img.width);
            for (std::int32_t y = box.y; y < box.y + box.h; ++y) {
                const std::uint8_t* src = img.pixels.data() + static_cast<std::size_t>(y - op.at.y) * img.width;
                for (std::int32_t x = box.x; x < box.x + box.w; ++x) {
                    const std::int32_t col = x - op.at.x;
                    std::uint8_t v = src[op.mirrored ? width - 1 - col : col];
                    if (v != 0) {
                        canvas.put({x, y}, op.car ? livery[v] : v);
                    }
                }
            }
            continue;
        }
        const Rect box = intersect(op.box, terrain_clip);
        if (box.empty()) {
            continue;
        }
        const std::size_t mask = static_cast<std::size_t>(op.id) * kSlopeMaskBytes + (op.mirrored ? 16U : 0U);
        for (std::int32_t y = box.y; y < box.y + box.h; ++y) {
            const std::int32_t row = y - op.at.y;
            const bool surface = op.surface && row < std::min(op.rows, kSlopeMaskSide);
            const bool wall = row >= op.rows && row < op.rows + op.wall;
            if (!surface && !wall) {
                continue;
            }
            for (std::int32_t x = box.x; x < box.x + box.w; ++x) {
                const std::int32_t col = x - op.at.x;
                if ((op.columns & (1U << static_cast<unsigned>(col))) == 0) {
                    continue;
                }
                if (wall) {
                    canvas.put({x, y}, op.wall_index);
                } else if (const std::uint8_t v =
                               graphics_.masks[mask + static_cast<std::size_t>(row) * kSlopeMaskSide +
                                               static_cast<std::size_t>(col)];
                           v != 0) {
                    canvas.put({x, y}, v == 2 ? op.mask_two : op.mask_one);
                }
            }
        }
    }
}

void MapRenderer::draw_sprite(Framebuffer8& fb, std::uint16_t id, Point at, int frame, Rect clip,
                              const MapViewState& state) {
    static const world::MapFiles kNoMap{};
    const MapViewport view{.origin = {0, 0}, .redraw = clip};
    CellPainter painter(*this, fb, kNoMap, false, view, state);
    painter.lone_sprite(id, at.x, at.y, frame);
}

}  // namespace oa4::render
