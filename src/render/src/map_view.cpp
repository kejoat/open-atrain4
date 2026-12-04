// Full-size map view, written from docs/spec/formats/maps.md (clean room, ADR 0009). Section names in the comments
// refer to that file; DS: offsets name the original's variables the code reproduces.
#include "oa4/render/map_view.hpp"

#include <algorithm>
#include <span>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>

#include "oa4/core/log.hpp"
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
constexpr int kTrackLevels = 12;
constexpr int kLevelPixels = 16;
constexpr int kGroundLevel = 3;      // levels 0..2 lie below the normal ground
constexpr int kGroundQuarters = 12;  // level 3 in quarter levels
constexpr int kAboveGround = 15;     // D in the normal view
constexpr std::uint16_t kNone = 0xFF;
constexpr int kCellTypes = 512;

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

int floor_div(int a, int b) noexcept {
    const int q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

int floor8(int v) noexcept {
    return floor_div(v, 8) * 8;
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

CellRange redraw_cells(const MapViewport& view, std::int32_t zoom) {
    const Rect& r = view.redraw;
    const std::int32_t x1 = r.x + r.w;
    const std::int32_t y1 = r.y + r.h;
    CellRange c;
    c.y0 = view.cell_y + r.y / 8 - 3;
    c.y1 = std::min(world::kMapSize - 1, view.cell_y + zoom * (y1 / 8) + 30);
    c.x0 = view.cell_x + r.x / 32 - 1;
    c.x1 = std::min(world::kMapSize - 1, view.cell_x + zoom * (x1 / 32) + 1 + (view.scroll.x != 0 ? 1 : 0));
    return c;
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
                           int season_shift, int cell_y) {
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
    out.flag = std::ranges::find(colour, kSoilColour) != colour.end() ? 1 : season_shift;
    out.visible = true;
    return out;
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
        : r_(r), t_(r.view_tables_), fb_(fb), map_(map), view_(view), state_(state), d_(view.deepest_level) {
        clip_x0_ = std::max(view.redraw.x, 0);
        clip_y0_ = std::max(view.redraw.y, 0);
        clip_x1_ = std::min(view.redraw.x + view.redraw.w, fb.width());
        clip_y1_ = std::min(view.redraw.y + view.redraw.h, fb.height());
        // Terrain clips in 8-pixel columns: x0 and (x1 + 1) rounded down to multiples of 8 (step 6 of "Terrain").
        terrain_x0_ = std::max(floor8(view.redraw.x), 0);
        terrain_x1_ = std::min(floor8(view.redraw.x + view.redraw.w), fb.width());  // exclusive
        for (const world::VehicleCar& car : map.vehicle_cars()) {
            cars_[key(car.x, car.y, car.level)].push_back(car);
        }
    }

    void run() {
        const CellRange cells = redraw_cells(view_);
        OA4_LOG_TRACE("render", "map view: cells x {}..{} y {}..{}, D {}", cells.x0, cells.x1 - 1, cells.y0,
                      cells.y1 - 1, d_);
        for (int y = std::max(cells.y0, 0); y < cells.y1; ++y) {
            for (int x = std::max(cells.x0, 0); x < cells.x1; ++x) {
                cell(x, y);
            }
        }
    }

private:
    enum class Next : std::uint8_t { level, stop_cell };

    static int key(int x, int y, int level) noexcept { return (y * world::kMapSize + x) * kLevels + level; }

    // --- primitives -------------------------------------------------------------------------------------------

    // Copies `rows` rows of sprite `id` (all if negative) with its top-left corner at (x, y), clipped, index 0
    // transparent.
    void blit(std::uint16_t id, int x, int y, bool mirrored, int rows = -1, const world::VehicleCar* car = nullptr) {
        if (id >= r_.graphics_.sprites.size()) {
            OA4_LOG_WARN("render", "cell ({}, {}) level {}: sprite id {:#x} does not exist; skipped", x_, y_, level_,
                         id);
            return;
        }
        const formats::Sprite& s = r_.graphics_.sprites[id];
        const int height = static_cast<int>(s.image.height);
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
        const int width = static_cast<int>(s.image.width);
        for (int row = 0; row < count; ++row) {
            const int sy = y + row;
            if (sy < clip_y0_ || sy >= clip_y1_) {
                continue;
            }
            const std::span<std::uint8_t> line = fb_.row(sy);
            const std::size_t src_row = static_cast<std::size_t>(row) * s.image.width;
            for (int col = 0; col < width; ++col) {
                const int sx = x + col;
                if (sx < clip_x0_ || sx >= clip_x1_) {
                    continue;
                }
                const int src_col = mirrored ? width - 1 - col : col;
                std::uint8_t v = s.image.pixels[src_row + static_cast<std::size_t>(src_col)];
                if (v == 0) {
                    continue;
                }
                if (car != nullptr) {
                    v = recolour_vehicle_pixel(t_, car->model, v);
                }
                line[static_cast<std::size_t>(sx)] = v;
            }
        }
    }

    [[nodiscard]] int offset_of(std::uint16_t id) const {
        return id < r_.graphics_.sprites.size() ? static_cast<int>(r_.graphics_.sprites[id].y_offset) : 0;
    }

    // `152e:2066`: special ids and mirroring; (sx, sy) = sprite position before its own y offset.
    void special(std::uint16_t id, int sx, int sy, const world::VehicleCar* car = nullptr) {
        if (id == 0x38 || id == 0x3B) {
            id = 0x0C;
        } else if (id == 0xC7) {
            id = state_.sprite_c7;
        }
        int dy = 0;
        if (id >= 0x14C && id <= 0x18B && id % 16 >= 12) {
            dy += (id % 16 - f_ - 12) * 4;
        }
        if (id >= 0x70 && id <= 0x77) {
            const int r = t_.water_rows[static_cast<std::size_t>(4 * (id - 0x70) + f_)];
            const int rows = static_cast<int>(r_.graphics_.sprites[kWaterOverlay].image.height) - r;
            if (rows > 0) {
                blit(kWaterOverlay, sx, sy + offset_of(kWaterOverlay) + r, false, rows);
            }
            dy -= 4 * f_;
        }
        if (id == kComposite) {
            blit(1, sx, sy + offset_of(1), false);
            blit(kComposite, sx, sy + offset_of(kComposite) + 8, false);
            blit(kComposite, sx, sy + offset_of(kComposite), false);
            return;
        }
        const world::ResolvedSprite m = r_.resolver_.mirror(id);
        blit(m.id, sx, sy + dy + offset_of(m.id), m.mirrored, -1, car);
    }

    // `152e:1cfe`: the sprite filter, then the variant, then special() at Yc - 16.
    void level_sprite(std::uint16_t id, int level, int yc) {
        if (level > d_ || (level != d_ && id == kSoil) || ((id == kWater || id == kWaterB) && r_.water_skip_) ||
            (id == 0x0F && level < d_)) {
            return;
        }
        if (level == d_) {
            // TODO(spec): ids 0x101..0x110 become 2 at the deepest level under a corner condition (open in maps.md).
            if (id == 0xBD) {
                id = 9;
            } else if (id == 0xBC) {
                id = 6;
            } else if (id == 0xB3) {
                id = 0xA;
            }
        }
        const int saved = level_;
        level_ = level;
        special(r_.resolver_.variant(id, x_, y_, level, mr_), sx_, yc - kLevelPixels);
        level_ = saved;
    }

    [[nodiscard]] std::uint16_t season_id(std::uint16_t id) const noexcept {
        return id < 2 ? static_cast<std::uint16_t>(id + state_.season_shift) : id;
    }

    [[nodiscard]] bool terrain_id(std::uint16_t id) const noexcept {
        return std::ranges::find(t_.terrain_ids, id) != t_.terrain_ids.end();
    }

    // --- terrain ("Terrain") ---------------------------------------------------------------------------------------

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
        const TerrainShape shape = terrain_shape(t_, c, f, water3_, state_.season_shift, sy_);
        if (!shape.visible) {
            return;
        }
        for (std::size_t i = 0; i < shape.halves.size(); ++i) {
            half(shape.halves[i], i == 1, sx_ + 16 * static_cast<int>(i), shape.flag);
        }
    }

    // Pixel column hx + col of a terrain half: the original clips whole 8-pixel columns (cell x positions are
    // multiples of 16 there); with the remake's pixel scroll the columns are no longer aligned, so it clips per pixel.
    [[nodiscard]] bool terrain_column_visible(int hx, int col) const noexcept {
        if (view_.scroll.x != 0) {
            const int x = hx + col;
            return x >= clip_x0_ && x < clip_x1_;
        }
        const int cx = hx + (col & ~7);
        return cx >= terrain_x0_ && cx + 8 <= terrain_x1_;
    }

    // `2f1f:0002`: one half (16 pixels) = surface rows from the mask, then a wall rectangle below them.
    void half(const TerrainHalf& h, bool right, int hx, int flag) {
        const int surface_colour = h.surface_colour == 7 ? 0x78 : h.surface_colour;
        const int wall_colour = h.wall_colour == 7 ? 0x78 : h.wall_colour;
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
                        line[static_cast<std::size_t>(hx + col)] = terrain_surface_pixel(v, surface_colour, flag);
                    }
                }
            }
        }
        if (h.wall >= 1 && wall_colour != 0) {
            const int colour = wall_colour == 1 ? 0x1F : (wall_colour == 0x11 ? kSoilColour : wall_colour);
            for (int row = 0; row < h.wall; ++row) {
                const int y = h.top + h.rows + row;
                if (y < clip_y0_ || y >= clip_y1_) {
                    continue;
                }
                const std::span<std::uint8_t> line = fb_.row(y);
                for (int col = 0; col < 16; ++col) {
                    if (terrain_column_visible(hx, col)) {
                        line[static_cast<std::size_t>(hx + col)] = static_cast<std::uint8_t>(colour);
                    }
                }
            }
        }
    }

    // --- per cell ----------------------------------------------------------------------------------------------

    // Step 3: the terrain part of a level. Returns whether the sprite part (step 4) follows.
    bool terrain_part(std::uint16_t id, int k, int yc) {
        const std::array<int, 4>& c = raw_.c;
        const bool flat = c[0] == c[1] && c[1] == c[2] && c[2] == c[3] && (c[0] & 3) == 0;
        const bool k57 = k == 5 || k == 7;
        if (flat) {
            const bool keep = (id == kNone && level_ >= kGroundLevel && raw_.max() <= kGroundQuarters) ||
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
                level_sprite(season_id(id), level_, yc);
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
        const auto it = cars_.find(key(x_, y_, level_));
        if (it == cars_.end()) {
            return;
        }
        for (const world::VehicleCar& car : it->second) {
            int raise = 0;
            if (car.sprite < 0x18C && car.sprite % 16 >= 12) {
                raise = (track % 4) * 4;
            }
            special(car.sprite, sx_, yc - kLevelPixels - raise, &car);
        }
    }

    // Step 4 for an office tower ("Office towers"). Advances `level` / `yc` past the tower.
    Next tower(std::uint16_t id, int& level, int& yc) {
        const std::size_t k = static_cast<std::size_t>(id - kTowerFirst);
        const int a = map_.ma_raw(x_, y_);
        const int n = (a & 7) + 1;
        const world::TowerEntry& entry = t_.towers[k];
        const int base = level;
        for (int i = 0; i < n; ++i) {
            const int yi = yc - kLevelPixels * i;
            if (yi < clip_y0_ - kLevelPixels) {
                return Next::stop_cell;
            }
            if (yi >= clip_y1_ + kLevelPixels) {
                continue;
            }
            if (i == 0) {
                level_sprite(kTowerGround, base, yi);
            }
            level_sprite(static_cast<std::uint16_t>(0x100 + entry.storey[static_cast<std::size_t>(i)]), base + i, yi);
        }
        if (d_ != m_ && d_ > n + 1) {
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
                if (yr < clip_y0_ - kLevelPixels) {
                    return Next::stop_cell;
                }
                if (yr < clip_y1_ + kLevelPixels) {
                    level_sprite(roof, roof_level, yr);
                }
            }
        }
        // Quirk: the counter ends one level above the roof while the screen y stays at the roof.
        level = base + n + 1;
        yc -= kLevelPixels * n;
        return Next::level;
    }

    // Step 4: the sprite part of a level.
    Next sprite_part(std::uint16_t id, std::uint16_t track, int k, int& level, int& yc) {
        r_.water_skip_ = true;
        if (d_ >= kGroundLevel && id >= kTowerFirst && id <= kTowerLast) {
            return tower(id, level, yc);
        }
        if (yc < clip_y0_ - kLevelPixels) {
            return Next::stop_cell;
        }
        if (yc >= clip_y1_ + kLevelPixels) {
            return Next::level;
        }
        if (type_ != 0 && id < kNone) {
            level_sprite(season_id(id), level, yc);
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

    [[nodiscard]] std::uint16_t db(int level) const { return map_.db_sprite(static_cast<std::size_t>(type_), level); }

    void cell(int x, int y) {
        x_ = x;
        y_ = y;
        type_ = map_.cell_type(x, y);
        if (type_ >= kCellTypes) {
            OA4_LOG_WARN("render", "cell ({}, {}) has cell type {}, DB.DAT holds only {}; cell skipped", x, y, type_,
                         kCellTypes);
            return;
        }
        entry_ = map_.track_entry(x, y);
        mr_ = map_.mr_word(x, y);
        f_ = map_.height_flags(x, y);
        raw_ = map_.corners(x, y);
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
            const std::uint16_t track = level < kTrackLevels ? map_.dr_sprite(entry_, level) : kNone;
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
    const world::MapData& map_;
    const MapViewport& view_;
    const MapViewState& state_;
    const int d_;
    int clip_x0_ = 0, clip_y0_ = 0, clip_x1_ = 0, clip_y1_ = 0;
    int terrain_x0_ = 0, terrain_x1_ = 0;
    std::unordered_map<int, std::vector<world::VehicleCar>> cars_;

    // Current cell and level.
    int x_ = 0, y_ = 0, level_ = 0;
    int type_ = 0;
    std::uint16_t entry_ = 0;
    std::uint16_t mr_ = 0;
    int f_ = 0;  // MH bits 6-7
    world::CornerHeights raw_{};
    int raw_low_ = 0;
    int m_ = 0;  // lowest corner level capped to D
    bool water3_ = false;
    int sx_ = 0, sy_ = 0;  // cell screen position (X, Y)
};

void MapRenderer::draw(Framebuffer8& fb, const world::MapData& map, const MapViewport& view,
                       const MapViewState& state) {
    OA4_LOG_SCOPE("MapRenderer::draw", "cell=({}, {}) origin=({}, {}) D={}", view.cell_x, view.cell_y, view.origin.x,
                  view.origin.y, view.deepest_level);
    if (view.deepest_level < 0 || view.deepest_level >= kLevels) {
        fail("map view: deepest level ", view.deepest_level, " is outside 0..15");
    }
    if (map.rotated()) {
        OA4_LOG_WARN("render", "the 180 degree view is not specified completely yet; drawn without its id remaps");
    }
    CellPainter painter(*this, fb, map, view, state);
    painter.run();
}

}  // namespace oa4::render
