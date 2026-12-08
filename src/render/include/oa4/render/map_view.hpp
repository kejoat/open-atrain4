#pragma once
// The full-size map view of the original (docs/spec/formats/maps.md "The isometric view", "Per-cell procedure",
// "Terrain", "Office towers"): draws the cells of a map window into the 8-bit framebuffer with the original's draw
// order, clipping and sprite rules, so the vanilla picture is pixel-identical to the DOS game.
//
//   const MapGraphics gfx = MapGraphics::load(game_dir);
//   MapRenderer renderer(gfx, world::read_exe_tables(exe));
//   renderer.draw(canvas, map, {.cell_x = 8, .cell_y = 0});
//
// Covered: full and half size (zoom 2), the cut/underground view (D < 15), the 180 degree view and the mesh option.
// Not covered (open or not needed, see maps.md): the overlay clip rectangle of the left sub-menus, partial level
// ranges (`152e:1002`, single-cell repaints) and row -1 (skipped).
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

#include "oa4/formats/sprites.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/hd_canvas.hpp"
#include "oa4/world/game_tables.hpp"
#include "oa4/world/map_data.hpp"
#include "oa4/world/sprite_resolver.hpp"

namespace oa4::render {

inline constexpr std::int32_t kSlopeMaskSide = 32;  // MT.X32: 32 x 32 masks
inline constexpr std::size_t kSlopeMaskCount = 18;
inline constexpr std::size_t kSlopeMaskBytes = 32 * 32;
inline constexpr std::int32_t kHalfMaskSide = 16;  // MT.X16: 16 x 16 masks
inline constexpr std::size_t kHalfMaskBytes = 16 * 16;

// Graphics of the map view from the game folder: the 512 sprites (TILE.DAT + T01..T08.X32), the slope masks
// (MT.X32, MT.X16), the mirror table (TV.DAT) and the half-size row parity (WIDE.DAT).
struct MapGraphics {
    std::vector<formats::Sprite> sprites;  // index = sprite id; empty sprites have height 0
    std::vector<std::uint8_t> masks;       // kSlopeMaskCount * kSlopeMaskBytes, values 0 (transparent), 1, 2
    std::vector<std::uint8_t> tv;          // world::kTotalSpriteIds bytes
    // Half size only (may be empty when zoom 2 is never drawn): MT.X16 (kSlopeMaskCount * kHalfMaskBytes) and
    // WIDE.DAT (world::kTotalSpriteIds bytes, bit 0 = row parity of the shrink).
    std::vector<std::uint8_t> masks16;
    std::vector<std::uint8_t> wide;

    // Throws formats::FormatError naming the file for a missing or malformed file.
    [[nodiscard]] static MapGraphics load(const std::filesystem::path& game_dir);
};

// One map window (maps.md: top-left cell, screen origin, redraw rectangle = clip, deepest visible level).
struct MapViewport {
    std::int32_t cell_x = 0;  // top-left cell (vx, vy)
    std::int32_t cell_y = 0;
    Point origin{32, 16};             // screen origin (ox, oy) of the window
    Rect redraw{32, 16, 448, 432};    // rectangle to redraw; also the clip rectangle (main view: 32..479, 16..447)
    std::int32_t deepest_level = 15;  // D: 15 = above ground; smaller values cut the view (DS:0x0ED4 + 2w)
    std::int32_t zoom = 1;            // 1 = full size, 2 = half size (DS:0x0ECA + 2w)
    // The 180 degree picture (DS:0x0ED2 = 1 while it is drawn): cells are read mirrored. cell_x/cell_y must already
    // be the mirrored camera (render/camera.hpp rotated_camera).
    bool rotated = false;
    // Remake extra (smooth scrolling, render/camera.hpp): the picture moves left/up by this many pixels
    // (0 <= x < 32, 0 <= y < 8). (0, 0) = the original's view.
    Point scroll{};
    // Remake extra (Modern, issue #132): draw only the part of the map the original's camera limits can ever show
    // (kWorldPixels, maps.md "Camera limits") and an earth slab edge below its front and beside its left/right edge
    // (water colour under water cells) on a neutral background. A view larger than that part (widescreen, half size)
    // then shows a clean edge on the cleared background instead of the never-shown border cells. false = the original's
    // picture.
    bool world_edge = false;
    // Remake extra (Modern, owner decision on issue #133): every map-edge portal (track piece 0x08, the shipped maps'
    // and the player's) is drawn as the game's tunnel mouth of its line (portal_tunnel), and the cells from it to the
    // map edge as that tunnel (#218), so the track visibly runs into a tunnel that leaves the map. false = the
    // original's portal piece.
    bool portal_tunnels = false;
    // Remake extra (Modern, issue #185): terrain clips per pixel at the left and right edge of `redraw` (full and half
    // size) instead of the original's whole 8-pixel columns, so a view whose edges are off the 8-pixel grid (the
    // widescreen right panel, the dual view's movable divider) neither draws into its neighbour nor leaves a black
    // strip. false = the original's columns.
    bool pixel_clip = false;
    // Remake extra (Modern, issue #149): a Super Project guideway over water that has no pillar and lies beside another
    // such cell (the gap a ship lane makes, super-projects.md 13) is drawn with a deeper girder, the deck copied up to
    // three pixels lower, so the longer span looks built for it. Picture only; false = the original's picture.
    bool project_girders = false;
};

// The tunnel picture of a portal at map cell (x, y, level) with MapViewport::portal_tunnels. The line is found like
// sim::transport::portal_axis: the first neighbour in direction 0..7 (transport.md 3.2) that holds the flat straight of
// its own direction (0x40 + (d & 3)); failing that the first in direction 1, 3, 5, 7 with a track piece (kind > 0 in
// `track_kind`), then one with another portal. Axis lines get the game's tunnel piece (0x45 with its back half 0x44
// for 1 / 5, 0x47 with 0x46 for 3 / 7); a diagonal line, which has no tunnel piece in the game, its own straight (0x40,
// 0x42) under the mouth whose arch faces the line (0x45, or 0x47 for a line leaving to the right).
struct PortalTunnel {
    std::uint16_t back = 0;   // drawn before the vehicles; 0 = no tunnel (drawn as the portal piece)
    std::uint16_t mouth = 0;  // drawn after them
    // The direction the line leaves the map in (opposite its neighbour), when the line leaves the visible map within
    // two cells (sim::transport::check_portal_build); -1 otherwise (a chain of portals, a portal far from the edge).
    int exit = -1;
};
[[nodiscard]] PortalTunnel portal_tunnel(const world::MapFiles& files, const std::array<std::int8_t, 256>& track_kind,
                                         int x, int y, int level);
// portal_tunnel(...).mouth.
[[nodiscard]] std::uint16_t portal_tunnel_piece(const world::MapFiles& files,
                                                const std::array<std::int8_t, 256>& track_kind, int x, int y,
                                                int level);
// The cells the tunnel of a portal covers beyond it (#218): from the portal in its exit direction to the map edge, each
// cell without a track piece at the portal's level, up to the first one with a piece. Map cells (x, y).
[[nodiscard]] std::vector<Point> portal_tunnel_cells(const world::MapFiles& files,
                                                     const std::array<std::int8_t, 256>& track_kind, int x, int y,
                                                     int level);

// The map pixels the original's camera limits can ever bring into view, at both zooms: x from column 1 to the right
// end of column 124 (x 32 .. 3999: camera x 1 .. 125 - w / 32 plus the view width), y from the top of row 0 to the
// middle of row 114 (0 .. 911: camera y 0 .. 115 - h / 8). Map pixel (X, Y) = (cell x * 32 + stagger, row * 8).
inline constexpr Rect kWorldPixels{32, 0, 3968, 912};
inline constexpr std::int32_t kWorldEdgeSide = 12;  // width of the earth sides left and right of the world (full size)
inline constexpr std::int32_t kWorldEdgeBand = 24;  // depth of the earth band below the front edge (full size)
// kWorldPixels on the screen of `view` (camera, origin, zoom and pixel scroll applied).
[[nodiscard]] Rect world_screen_rect(const MapViewport& view) noexcept;

// Game variables the view reads (DGROUP), with their values at the Berlin start.
struct MapViewState {
    // DS:0x0EE2, the mesh (grid) option of the Options window: 4 = mesh (default, DIP.DAT), 0 = none. Added to
    // the ground sprite ids 0 and 1, and the terrain's colour flag.
    std::uint16_t mesh = 4;
    std::uint16_t sprite_c7 = 0;  // DS:0x61B4: what sprite 0xC7 shows
};

// Livery of a car pixel (maps.md "Vehicle recolouring"): colour code of `model` -> class -> replacement of the pixel
// values 0x10-0x13 and 0xEC-0xEF; every other value, a model without a code and an unknown code keep the pixel.
[[nodiscard]] std::uint8_t recolour_vehicle_pixel(const world::ViewTables& tables, std::uint8_t model,
                                                  std::uint8_t pixel) noexcept;

// One draw operation, recorded when a trace is set (tests, comparisons with the spec's draw lists).
struct MapDrawCall {
    enum class Kind : std::uint8_t { sprite, terrain };
    Kind kind = Kind::sprite;
    std::int32_t cell_x = 0;
    std::int32_t cell_y = 0;
    std::int32_t level = 0;
    std::uint16_t id = 0;  // sprite drawn (after all replacements); terrain: 0
    Point at{};            // sprite: top-left corner; terrain: (X, Y) of the cell
    bool mirrored = false;
    // Terrain only: corner heights as passed (capped) and the flags p7, p8, p11, p12, p13 of maps.md.
    std::array<int, 4> corners{};
    std::array<int, 5> flags{};
    bool operator==(const MapDrawCall&) const = default;
};

// Cells the redraw of a rectangle visits (maps.md "Redraw of a screen rectangle", with view.zoom), half-open ranges.
// The rectangle counts from the view's origin as if that were the original's (32, 16), so a moved view (origin and
// rectangle shifted together) visits the same cells. Rows may start at -1 (the original reads outside the map there;
// the renderer skips negative rows and columns).
// With a horizontal pixel scroll one more column is visited (it can reach into the clip rectangle).
struct CellRange {
    std::int32_t x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    bool operator==(const CellRange&) const = default;
};
[[nodiscard]] CellRange redraw_cells(const MapViewport& view);
// Screen position (X, Y) of cell (x, y): X = (x - vx) * 32 + (y & 1) * 16 + ox - 16, Y = (y - vy - 1) * 8 + oy
// (minus the pixel scroll). At half size these are the virtual full-size coordinates the per-cell procedure uses.
[[nodiscard]] Point cell_screen_position(const MapViewport& view, std::int32_t x, std::int32_t y);

// Terrain of one cell (maps.md "Terrain", steps 1-5): the two halves with mask number, top y, surface rows, wall
// rows and colours as the original's colour routine returns them (0 = not drawn; 7 is drawn as 0x78).
struct TerrainFlags {
    int p7 = 0;   // 0 = flat-style call, 1 = slope call
    int p8 = 0;   // 2 = water variant
    int p11 = 2;  // 2 when D = 15, 1 for water below the surface
    int p12 = 1;  // 0 if a corner was capped by D
    int p13 = 0;  // 1 if the lowest corner level < 3
};
struct TerrainHalf {
    std::uint16_t shape = 0;  // mask number in MT.X32
    int top = 0;              // screen y of mask row 0
    int rows = 0;             // surface rows
    int wall = 0;             // wall rows below the surface
    int surface_colour = 0;
    int wall_colour = 0;
    bool operator==(const TerrainHalf&) const = default;
};
struct TerrainShape {
    bool visible = false;                 // false: steps 1-2 draw nothing
    std::array<TerrainHalf, 2> halves{};  // left, right
    int flag = 0;                         // "season" flag of the surface colours (DS:0x0EE2, 1 with soil)
};
// `c` = corners (top, left, right, bottom) in quarter levels, already capped to 4 D; cell_y = the cell's Y;
// `mesh` = DS:0x0EE2.
[[nodiscard]] TerrainShape terrain_shape(const world::ViewTables& tables, const std::array<int, 4>& c,
                                         const TerrainFlags& flags, bool water3, int mesh, int cell_y);
// The half-size version of one terrain half (maps.md "Half-size view" step 5): x and top y on the screen, surface
// rows (H + 1) / 2 and wall rows (e + 1) / 2; `half_x` = (X - ox) / 2 + ox, `half_y` = (Y - 17 - oy) / 2 + oy.
struct HalfTerrain {
    int x = 0;
    int top = 0;
    int rows = 0;
    int wall = 0;
    bool operator==(const HalfTerrain&) const = default;
};
[[nodiscard]] HalfTerrain half_terrain(const world::ViewTables& tables, const TerrainHalf& full, int top_corner,
                                       int half_x, int half_y, bool right) noexcept;
// Pixel of a surface mask value (1 or 2) in a surface colour (maps.md "Terrain" step 7).
[[nodiscard]] std::uint8_t terrain_surface_pixel(std::uint8_t value, int colour, int flag) noexcept;

// HD sprites of one scale (D6 (b), docs/design/hd-art.md): index = sprite id, an empty image = no HD art for that id
// (the original sprite is drawn as blocks).
struct HdSpriteSet {
    std::int32_t scale = 0;
    std::vector<formats::HdImage> sprites;
    // The palette true-colour sprites were anchored to (liveries keep their detail with it); may be null.
    const formats::Palette* reference = nullptr;

    [[nodiscard]] const formats::HdImage* find(std::uint16_t id) const noexcept {
        return id < sprites.size() && !sprites[id].empty() ? &sprites[id] : nullptr;
    }
};

// One HD write of the map renderer at full size (render/hd_map.hpp): a sprite or one half of a cell's terrain, with
// everything that decides its pixels, so it can be drawn again into part of an HD canvas (MapRenderer::replay_hd).
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct HdMapOp {
    enum class Kind : std::uint8_t { sprite, terrain };
    Kind kind = Kind::sprite;
    bool mirrored = false;        // sprite: mirrored (TV.DAT); terrain: the right half of the mask
    bool car = false;             // sprite: a vehicle car, drawn in the livery of `model`
    std::uint8_t model = 0;       // sprite: the car's model
    bool surface = false;         // terrain: the surface rows are drawn
    std::uint16_t id = 0;         // sprite: id; terrain: mask number in MT.X32
    std::int32_t rows = 0;        // sprite: rows drawn from the top; terrain: surface rows (the wall starts below)
    std::int32_t wall = 0;        // terrain: wall rows below the surface (0 = no wall)
    std::uint8_t mask_one = 0;    // terrain: pixel of mask value 1 (terrain_surface_pixel), any value but 0 and 2
    std::uint8_t mask_two = 0;    // terrain: pixel of mask value 2
    std::uint8_t wall_index = 0;  // terrain: palette index of the wall
    std::uint16_t columns = 0;    // terrain: bit c = pixel column c of the half is drawn (the 8-column clip)
    Point at{};                   // sprite: top-left corner; terrain: (x, top) of the half
    Rect box{};                   // the framebuffer pixels it can write, clipped to the redraw rectangle
};
// The HD writes of one draw() (MapRenderer::record_hd), in draw order.
struct HdMapRecording {
    Rect clip{};  // the draw's redraw rectangle (sprites are clipped to it, terrain rows too)
    std::vector<HdMapOp> ops;
};
// NOLINTEND(readability-redundant-member-init)

class MapRenderer {
public:
    // `graphics` must outlive the renderer. Throws formats::FormatError for inconsistent tables or graphics.
    MapRenderer(const MapGraphics& graphics, world::GameTables tables);

    // Redraws view.redraw of `fb`. Pixels outside the clip rectangle are never touched, with one exception of the
    // original kept on purpose: at half size the terrain clip includes the row just below the view (maps.md
    // "Half-size view" step 5, B = 448 for the main view). Those pixels are also listed in overflow(). Without
    // view.pixel_clip, terrain at a clip whose x edges are off the 8-pixel grid keeps the original's whole columns
    // (full size: unless pixel-scrolled; half size: whole 8-pixel halves): up to 7 pixels left of the clip.
    // Throws formats::FormatError for D outside 0..15, a zoom other than 1/2 or missing half-size graphics.
    void draw(Framebuffer8& fb, const world::MapData& map, const MapViewport& view, const MapViewState& state = {});

    // The map's sprite routine `152e:2066` for one sprite at full size in the normal view: sprite `id` with the
    // special ids, the MH-driven shifts (`frame` = bits 6-7 of the height byte the routine reads, 0..3) and the
    // mirror table, its own y offset added to at.y, index 0 transparent, clipped to `clip`. Used by the A4.FMT tile
    // pictures (ui.md 2.10). An id without a sprite is logged and skipped.
    void draw_sprite(Framebuffer8& fb, std::uint16_t id, Point at, int frame, Rect clip,
                     const MapViewState& state = {});

    // Pixels the last draw() wrote below view.redraw (half size only): a caller that draws the bottom bar after the
    // map puts them back on top to show what the original shows.
    struct Pixel {
        Point at{};
        std::uint8_t index = 0;
    };
    [[nodiscard]] const std::vector<Pixel>& overflow() const noexcept { return overflow_; }

    // HD target (nullptr = off, the default): every pixel the next draw()/draw_sprite() calls write into the 8-bit
    // framebuffer is also written into `canvas` as a block, except sprites that `sprites` has at the canvas scale,
    // which are drawn from their HD image (full size only; the half-size view draws the originals). Both must outlive
    // the calls. The framebuffer's picture does not change.
    void set_hd(HdCanvas* canvas, const HdSpriteSet* sprites = nullptr) noexcept {
        hd_canvas_ = canvas;
        hd_sprites_ = sprites;
    }

    // HD recording (nullptr = off, the default): the next full-size draw() calls append their HD writes to `rec`
    // (cleared first) instead of drawing them; replay_hd draws them later, only where needed (render/hd_map.hpp).
    // Takes precedence over set_hd. The framebuffer's picture does not change.
    void record_hd(HdMapRecording* rec) noexcept { hd_record_ = rec; }
    // Draws ops[i] for every i of `which` (in that order) into `canvas`, clipped to `clip` (logical pixels) and to
    // what the recording's draw clipped: exactly the HD pixels set_hd would have written there. Sprites with art of
    // the canvas scale in `sprites` come from their HD image, the rest from the original as blocks.
    void replay_hd(HdCanvas& canvas, const HdSpriteSet* sprites, const HdMapRecording& rec,
                   std::span<const std::uint32_t> which, Rect clip) const;

    // The sprites of the graphics were replaced in place (cosmetic mods): the half-size copies are made again.
    void graphics_changed() noexcept {
        half_sprites_.clear();
        water_colour_ = 0;
    }

    // Records every draw operation of the next draw() calls into `trace` (nullptr = off).
    void set_trace(std::vector<MapDrawCall>* trace) noexcept { trace_ = trace; }

private:
    friend class CellPainter;

    const MapGraphics& graphics_;
    world::ViewTables view_tables_;
    world::SpriteResolver resolver_;
    std::vector<MapDrawCall>* trace_ = nullptr;
    HdCanvas* hd_canvas_ = nullptr;
    const HdSpriteSet* hd_sprites_ = nullptr;
    HdMapRecording* hd_record_ = nullptr;
    std::vector<formats::Sprite> half_sprites_;  // shrink_half of every sprite with its WIDE.DAT parity (lazy)
    std::vector<Pixel> overflow_;
    std::uint8_t water_colour_ = 0;  // MapViewport::world_edge: the water sprite's main colour (lazy, 0 = not yet)
    // DS:0x74DA: while set, water ids 0x34/0x35 are skipped; global in the original, so it carries over between
    // cells and frames.
    bool water_skip_ = true;
};

}  // namespace oa4::render
