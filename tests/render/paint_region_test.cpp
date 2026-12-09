// PaintRegion (#396): the clip minus exact rectangles, per pixel and as row runs; a rectangle covering a row in part
// never takes the whole row.
#include "oa4/render/paint_region.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <utility>
#include <vector>

namespace {

using oa4::render::PaintRegion;
using oa4::render::Point;
using oa4::render::Rect;
using Runs = std::vector<std::pair<std::int32_t, std::int32_t>>;

}  // namespace

TEST_CASE("paint region: a hole takes only its own pixels of a row, never the whole row", "[render][region]") {
    const std::array holes{Rect{40, 20, 10, 5}, Rect{70, 22, 20, 10}};
    const PaintRegion r({10, 10, 100, 50}, holes);
    CHECK(r.spans(9) == Runs{});
    CHECK(r.spans(10) == Runs{{10, 110}});
    CHECK(r.spans(20) == Runs{{10, 40}, {50, 110}});
    CHECK(r.spans(23) == Runs{{10, 40}, {50, 70}, {90, 110}});
    CHECK(r.spans(30) == Runs{{10, 70}, {90, 110}});
    CHECK(r.spans(60) == Runs{});
    // contains() agrees with the runs on every pixel.
    for (std::int32_t y = 0; y < 70; ++y) {
        const Runs runs = r.spans(y);
        for (std::int32_t x = 0; x < 120; ++x) {
            bool in_run = false;
            for (const auto& [x0, x1] : runs) {
                in_run = in_run || (x >= x0 && x < x1);
            }
            CAPTURE(x, y);
            CHECK(r.contains({x, y}) == in_run);
        }
    }
}

TEST_CASE("paint region: overlapping, touching, outside and empty holes", "[render][region]") {
    PaintRegion r({0, 0, 100, 10});
    r.cut(Rect{20, 0, 30, 10});
    r.cut(Rect{40, 0, 20, 10});   // overlaps the first
    r.cut(Rect{60, 0, 5, 10});    // touches it
    r.cut(Rect{200, 0, 50, 10});  // outside the clip
    r.cut(Rect{});                // empty
    r.cut(Rect{-10, 5, 15, 2});   // reaches over the left edge
    CHECK(r.holes().size() == 4);
    CHECK(r.spans(0) == Runs{{0, 20}, {65, 100}});
    CHECK(r.spans(5) == Runs{{5, 20}, {65, 100}});
    CHECK_FALSE(r.contains({64, 3}));
    CHECK(r.contains({65, 3}));
    // A hole over the whole clip leaves nothing; an empty clip has no pixels.
    const std::array all{Rect{-5, -5, 30, 30}};
    CHECK(PaintRegion(Rect{0, 0, 10, 10}, all).spans(3) == Runs{});
    CHECK_FALSE(PaintRegion(Rect{}).contains({0, 0}));
}
