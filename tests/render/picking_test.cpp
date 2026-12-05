// Screen -> cell picking (render/picking.hpp) on synthetic heights: flat and raised cells, occlusion, the working
// level, the cut level, half size and the 180 degree view.
#include "oa4/render/picking.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

#include "oa4/render/camera.hpp"
#include "oa4/world/map_data.hpp"

using namespace oa4;
using render::Point;

namespace {

constexpr render::Rect kView{32, 16, 448, 432};  // Classic main view

std::vector<std::uint8_t> flat(std::uint8_t h = 12) {
    return std::vector<std::uint8_t>(world::kMapCells, h);
}

void set(std::vector<std::uint8_t>& mh, int x, int y, std::uint8_t h) {
    mh[static_cast<std::size_t>(y) * 128 + static_cast<std::size_t>(x)] = h;
}

// Raises the four corner points of cell (x, y) to h: the cell becomes flat at that height, its neighbours slope.
void raise_cell(std::vector<std::uint8_t>& mh, int x, int y, std::uint8_t h) {
    const int xs = x + (y & 1);
    set(mh, xs, y - 1, h);
    set(mh, x, y, h);
    set(mh, x + 1, y, h);
    set(mh, xs, y + 1, h);
}

Point centre(const render::Diamond& d) {
    return {d.corner[0].x, (d.corner[1].y + d.corner[2].y) / 2};
}

render::MapViewport classic(bool rotated = false, int zoom = 1, int deepest = 15) {
    return render::make_viewport({.cell_x = 8, .cell_y = 0}, kView, deepest, zoom, rotated);
}

}  // namespace

TEST_CASE("flat ground: the diamond of a cell follows the isometric projection", "[render][picking]") {
    const auto mh = flat();
    const auto view = classic();
    // Cell (10, 46): X = 2 * 32 + 32 - 16 = 80, Y = 45 * 8 + 16 = 376; level 3 = 48 pixels up.
    const render::Diamond d = render::cell_diamond(view, mh, {10, 46});
    CHECK(d.corner[0] == Point{96, 328});
    CHECK(d.corner[1] == Point{80, 336});
    CHECK(d.corner[2] == Point{112, 336});
    CHECK(d.corner[3] == Point{96, 344});
    const auto hit = render::pick_cell(view, mh, {96, 336});
    REQUIRE(hit);
    CHECK(hit->cell == Point{10, 46});
    CHECK(hit->corners == std::array<int, 4>{12, 12, 12, 12});
    // The odd row next to it is shifted 16 pixels right and 8 down.
    CHECK(render::pick_cell(view, mh, {112, 344})->cell == Point{10, 47});
    CHECK(render::pick_cell(view, mh, {80, 344})->cell == Point{9, 47});
}

TEST_CASE("flat ground: every pixel belongs to exactly one diamond", "[render][picking]") {
    const auto mh = flat();
    const auto view = classic();
    for (int y = 200; y < 264; ++y) {
        for (int x = 100; x < 164; ++x) {
            int owners = 0;
            for (int cy = 0; cy < 80; ++cy) {
                for (int cx = 8; cx < 30; ++cx) {
                    owners += render::diamond_contains(render::cell_diamond(view, mh, {cx, cy}), {x, y}) ? 1 : 0;
                }
            }
            INFO("pixel " << x << ", " << y);
            REQUIRE(owners == 1);
            const auto hit = render::pick_cell(view, mh, {x, y});
            REQUIRE(hit);
            CHECK(render::diamond_contains(render::cell_diamond(view, mh, hit->cell), {x, y}));
        }
    }
}

TEST_CASE("raised cell: picked where it is drawn, not where it was", "[render][picking]") {
    auto mh = flat();
    raise_cell(mh, 10, 46, 28);  // level 7: 64 pixels higher
    const auto view = classic();
    const render::Diamond d = render::cell_diamond(view, mh, {10, 46});
    CHECK(d.corner[0] == Point{96, 264});
    const auto hit = render::pick_cell(view, mh, centre(d));
    REQUIRE(hit);
    CHECK(hit->cell == Point{10, 46});
    CHECK(hit->corners == std::array<int, 4>{28, 28, 28, 28});
    const auto old_place = render::pick_cell(view, mh, {96, 336});
    REQUIRE(old_place);
    CHECK(old_place->cell != Point{10, 46});
}

TEST_CASE("a high cell in front hides the cells behind it", "[render][picking]") {
    auto mh = flat();
    raise_cell(mh, 10, 60, 60);  // level 15: 192 pixels higher
    const auto view = classic();
    const Point p = centre(render::cell_diamond(view, mh, {10, 60}));
    // Some flat cell further back covers the same pixel ...
    bool behind = false;
    for (int y = 0; y < 60; ++y) {
        for (int x = 8; x < 30; ++x) {
            behind = behind || render::diamond_contains(render::cell_diamond(view, mh, {x, y}), p);
        }
    }
    CHECK(behind);
    // ... but the raised one is drawn later and wins.
    CHECK(render::pick_cell(view, mh, p)->cell == Point{10, 60});
}

TEST_CASE("working level: picking on a flat plane at that level", "[render][picking]") {
    const auto mh = flat();
    const auto view = classic();
    const render::Diamond d0 = render::cell_diamond(view, mh, {10, 46}, 0);  // 3 levels below the ground
    CHECK(d0.corner[0] == Point{96, 376});
    const Point p = centre(d0);
    const auto hit = render::pick_cell(view, mh, p, 0);
    REQUIRE(hit);
    CHECK(hit->cell == Point{10, 46});
    CHECK(hit->corners == std::array<int, 4>{0, 0, 0, 0});
    CHECK(render::pick_cell(view, mh, p)->cell != Point{10, 46});  // the ground surface is elsewhere
    // A raised cell does not matter on the working plane.
    auto hilly = flat();
    raise_cell(hilly, 10, 46, 40);
    CHECK(render::pick_cell(view, hilly, p, 0)->cell == Point{10, 46});
}

TEST_CASE("cut view: corners above 4 D are capped like the renderer does", "[render][picking]") {
    auto mh = flat();
    raise_cell(mh, 10, 46, 28);
    const auto view = classic(false, 1, 3);
    CHECK(render::pick_cell(view, mh, {96, 336})->cell == Point{10, 46});
}

TEST_CASE("half size: positions scaled about the view origin", "[render][picking]") {
    const auto mh = flat();
    const auto view = classic(false, 2);
    const render::Diamond d = render::cell_diamond(view, mh, {10, 46});
    CHECK(d.corner[0] == Point{64, 172});
    CHECK(d.corner[3] == Point{64, 180});
    CHECK(render::pick_cell(view, mh, {64, 176})->cell == Point{10, 46});
}

TEST_CASE("180 degree view: the picked cell is mirrored back", "[render][picking]") {
    auto mh = flat();
    const auto view = classic(true);
    // View cell (10, 46) shows map cell (117, 81).
    CHECK(render::pick_cell(view, mh, {96, 336})->cell == Point{117, 81});
    // Raised terrain: the picked cell's own diamond contains the point (accessor 1f6e:1c2e heights).
    for (int i = 0; i < 40; ++i) {
        raise_cell(mh, 100 + i % 20, 60 + i, static_cast<std::uint8_t>(12 + (i * 7) % 40));
    }
    for (int y = 120; y < 440; y += 7) {
        for (int x = 40; x < 470; x += 11) {
            const auto hit = render::pick_cell(view, mh, {x, y});
            if (hit) {
                INFO("pixel " << x << ", " << y);
                CHECK(render::diamond_contains(render::cell_diamond(view, mh, hit->cell), {x, y}));
            }
        }
    }
}

TEST_CASE("picking outside the view or with a short layer finds nothing", "[render][picking]") {
    const auto mh = flat();
    const auto view = classic();
    CHECK_FALSE(render::pick_cell(view, mh, {10, 10}));
    CHECK_FALSE(render::pick_cell(view, std::span<const std::uint8_t>(mh.data(), 100), {96, 336}));
}
