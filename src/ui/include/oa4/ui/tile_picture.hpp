#pragma once
// The small map pictures of `A4.FMT` `I` records and of the office tool's storey rows (docs/spec/ui.md 2.10):
// a grid of tile codes composed off screen with the map's sprite routine, then copied centred and shifted into a box.
//
//   TilePictures pictures([&](auto& fb, auto id, auto at, auto frame, auto clip) {
//       renderer.draw_sprite(fb, id, at, frame, clip);
//   });
//   pictures.draw(canvas, &record, p0, p1, p2, cells, box);  // composed once per key, then copied
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <utility>

#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/ui/canvas.hpp"

namespace oa4::ui {

inline constexpr std::int32_t kPictureColumns = 7;
inline constexpr std::int32_t kPictureRows = 5;
inline constexpr std::size_t kPictureCells = 35;  // row-major: index = row * 7 + column
inline constexpr std::uint16_t kEmptyCell = 255;
inline constexpr std::int32_t kGridPictureBase = 512;  // p0 >= 512: a grid picture, k = p0 - 512

// The map's sprite routine `152e:2066` at full size: sprite `id` at `at` (before its own y offset), `frame` = bits
// 6-7 of the height byte it reads (0..3), clipped to `clip` (framebuffer coordinates).
using TileSpriteDrawer =
    std::function<void(render::Framebuffer8& fb, std::uint16_t id, render::Point at, int frame, render::Rect clip)>;

// Draw mode of grid picture k (2.10 step 2): 6 -> 2, 7 -> 1, 8 -> 13, 20 -> 12, 21/26 -> 3, 22/27 -> 6, 23/28 -> 5,
// 24/29 -> 4, 30 -> 9, 31 -> 10, 32 -> 11, else 0.
[[nodiscard]] int tile_picture_mode(int k) noexcept;

// `I` shift fields p1 / p2: a value >= 100 means -(value - 100).
[[nodiscard]] constexpr std::int32_t tile_picture_shift(std::int32_t v) noexcept {
    return v >= 100 ? 100 - v : v;
}

// Cells of the built-in grid pictures k >= 60 (`2282:36e2`, the office tool's storey rows): every cell empty except
// the ones the entry k - 60 (0..14) fills with 0x100 + a byte of the 9-byte table at DS:0x0215. `table(i)` returns
// the byte at DS:0x0215 + i. An entry outside 0..14 gives an empty grid.
[[nodiscard]] std::array<std::uint16_t, kPictureCells> builtin_picture_cells(
    int k, const std::function<std::uint8_t(std::size_t)>& table);

// Composes the work image of a picture (2.10 steps 1-3). `p0` < 512: tile p0 alone (32 x 32); else the 7 x 5 grid of
// `cells` (35 codes; missing ones count as empty) in the draw mode of k = p0 - 512. `box` = width and height of the
// target box: the ground cover runs over a range derived from it, as in the original.
[[nodiscard]] render::Framebuffer8 compose_tile_picture(const TileSpriteDrawer& draw, std::int32_t p0,
                                                        std::span<const std::uint16_t> cells, render::Size box);

// Copies a work image into `box` (screen rectangle): centred ((box - work) / 2, rounded towards zero), shifted by the
// decoded p1 / p2, opaque, clipped to the box (and the screen).
void place_tile_picture(Canvas& canvas, const render::Framebuffer8& work, render::Rect box, std::int32_t p1,
                        std::int32_t p2);

// Composer with a cache: each picture is composed once per key (an `A4.FMT` record, a built-in row) and size.
class TilePictures {
public:
    explicit TilePictures(TileSpriteDrawer draw) : draw_(std::move(draw)) {}

    // Draws picture (p0, p1, p2, cells) into `box` (screen rectangle). `key` identifies the picture for the cache
    // (e.g. the record's address); the same key must always come with the same p0 and cells.
    void draw(Canvas& canvas, const void* key, std::int32_t p0, std::int32_t p1, std::int32_t p2,
              std::span<const std::uint16_t> cells, render::Rect box);
    void clear() noexcept { cache_.clear(); }
    [[nodiscard]] std::size_t cached() const noexcept { return cache_.size(); }

private:
    TileSpriteDrawer draw_;
    std::map<std::pair<const void*, std::int64_t>, render::Framebuffer8> cache_;
};

}  // namespace oa4::ui
