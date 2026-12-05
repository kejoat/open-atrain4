// Magnified map view (render/magnify.hpp): source size, canvas <-> source points, the nearest-neighbour blit and
// picking through the magnification (the same cell as in the unmagnified view at the corresponding point).
#include "oa4/render/magnify.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

#include "oa4/render/camera.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/world/map_data.hpp"

using namespace oa4;
using render::Point;
using render::Rect;

namespace {

constexpr Rect kView{32, 16, 897, 524};  // a widescreen map view with odd sizes

}  // namespace

TEST_CASE("magnifier: source size rounds up, points map both ways", "[render][magnify]") {
    const render::Magnifier one{kView, 1};
    CHECK(one.source_size() == render::Size{897, 524});
    const render::Magnifier two{kView, 2};
    CHECK(two.source_size() == render::Size{449, 262});
    CHECK(two.source_rect() == Rect{0, 0, 449, 262});
    const render::Magnifier three{kView, 3};
    CHECK(three.source_size() == render::Size{299, 175});
    CHECK(render::Magnifier{kView, 9}.scale() == render::kMaxMagnify);  // clamped
    CHECK(render::Magnifier{kView, 0}.scale() == 1);

    CHECK(two.to_source({32, 16}) == Point{0, 0});
    CHECK(two.to_source({33, 17}) == Point{0, 0});
    CHECK(two.to_source({34, 19}) == Point{1, 1});
    CHECK(two.to_source({31, 15}) == Point{-1, -1});  // left of / above the view stays outside
    CHECK(three.to_canvas(Point{10, 4}) == Point{62, 28});
    CHECK(three.to_canvas(Rect{1, 2, 3, 4}) == Rect{35, 22, 9, 12});
    for (const Point p : {Point{32, 16}, Point{500, 300}, Point{928, 539}}) {
        const Point s = three.to_source(p);
        const Point c = three.to_canvas(s);
        CHECK(c.x <= p.x);
        CHECK(p.x < c.x + 3);
        CHECK(c.y <= p.y);
        CHECK(p.y < c.y + 3);
    }
}

TEST_CASE("magnifier: nearest-neighbour blit fills exactly the view", "[render][magnify]") {
    render::Framebuffer8 src({3, 2});
    for (std::int32_t y = 0; y < 2; ++y) {
        for (std::int32_t x = 0; x < 3; ++x) {
            src.put({x, y}, static_cast<std::uint8_t>(10 * y + x + 1));
        }
    }
    render::Framebuffer8 dst({12, 8}, 0xEE);
    const render::Magnifier m{{1, 1, 5, 4}, 2};  // source 3 x 2: the last column is cut by the view
    REQUIRE(m.source_size() == render::Size{3, 2});
    render::blit_magnified(src, dst, m);
    CHECK(dst.at({0, 0}) == 0xEE);
    CHECK(dst.at({1, 1}) == 1);
    CHECK(dst.at({2, 2}) == 1);
    CHECK(dst.at({3, 1}) == 2);
    CHECK(dst.at({5, 4}) == 13);
    CHECK(dst.at({6, 1}) == 0xEE);  // right of the view
    CHECK(dst.at({1, 5}) == 0xEE);  // below the view
    // Clipped at the framebuffer edge.
    render::Framebuffer8 small({4, 3}, 0xEE);
    render::blit_magnified(src, small, {{2, 1, 6, 4}, 3});
    CHECK(small.at({2, 1}) == 1);
    CHECK(small.at({3, 2}) == 1);
    CHECK(small.at({1, 1}) == 0xEE);
}

TEST_CASE("magnifier: picking through the magnification finds the cell of the unmagnified view", "[render][magnify]") {
    std::vector<std::uint8_t> mh(world::kMapCells, 12);
    for (const Point c : {Point{20, 40}, Point{21, 41}, Point{25, 50}}) {  // a few raised cells: occlusion counts
        mh[static_cast<std::size_t>(c.y) * 128 + static_cast<std::size_t>(c.x)] = 20;
    }
    const render::Camera camera{.cell_x = 10, .cell_y = 20};
    for (const std::int32_t f : {2, 3}) {
        INFO("factor " << f);
        const render::Magnifier m{kView, f};
        const render::MapViewport magnified = render::make_viewport(camera, m.source_rect());
        const render::MapViewport plain =
            render::make_viewport(camera, {kView.x, kView.y, m.source_size().w, m.source_size().h});
        int hits = 0;
        for (std::int32_t sy = 0; sy < m.source_size().h; sy += 7) {
            for (std::int32_t sx = 0; sx < m.source_size().w; sx += 5) {
                // Every canvas pixel of the magnified source pixel picks the same cell.
                const Point canvas = m.to_canvas(Point{sx, sy});
                const auto expected = render::pick_cell(plain, mh, {kView.x + sx, kView.y + sy});
                for (const Point d : {Point{0, 0}, Point{f - 1, f - 1}}) {
                    const auto got = render::pick_cell(magnified, mh, m.to_source({canvas.x + d.x, canvas.y + d.y}));
                    REQUIRE(got == expected);
                }
                hits += expected ? 1 : 0;
            }
        }
        CHECK(hits > 100);
        // The tool cursor: a cell's diamond in the source, mapped to the canvas, is the plain one scaled about the
        // view's top-left corner.
        const render::Diamond src = render::cell_diamond(magnified, mh, {20, 40});
        const render::Diamond ref = render::cell_diamond(plain, mh, {20, 40});
        for (std::size_t i = 0; i < 4; ++i) {
            const Point on_canvas = m.to_canvas(src.corner[i]);
            CHECK(on_canvas ==
                  Point{kView.x + (ref.corner[i].x - kView.x) * f, kView.y + (ref.corner[i].y - kView.y) * f});
        }
    }
}
