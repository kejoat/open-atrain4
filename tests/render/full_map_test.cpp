// The whole-map picture (issue #125): size, band-by-band drawing equals one draw, the view's picture is a part of it,
// progress and cancel. Synthetic map, no game data.
#include "oa4/render/full_map.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <vector>

#include "oa4/render/scaling.hpp"
#include "synthetic_map.hpp"

using namespace oa4;

namespace {

struct World {
    render::MapGraphics graphics = test::synthetic_graphics();
    world::GameTables tables = test::synthetic_tables();
    world::MapData map = world::MapData::from_files(test::synthetic_files(), "synthetic");
    formats::Palette palette = formats::greyscale_palette();
};

}  // namespace

TEST_CASE("full map: the picture covers all cells with margins", "[render][fullmap]") {
    const render::Size s = render::full_map_size();
    CHECK(s.w == 32 + 4080 + 32);
    CHECK(s.h == 192 + 1024 + 64);
    const render::MapViewport v = render::full_map_viewport();
    // Cell (0, 0) stands at the left margin, the last drawn cell (126, 126) inside the picture.
    CHECK(render::cell_screen_position(v, 0, 0).x == render::kFullMapMarginLeft);
    const render::Point last = render::cell_screen_position(v, 126, 126);
    CHECK(last.x + 32 <= s.w - render::kFullMapMarginRight);
    CHECK(last.y + 16 <= s.h - render::kFullMapMarginBottom);
    CHECK(render::cell_screen_position(v, 0, 0).y >= render::kFullMapMarginTop - 8);
}

TEST_CASE("full map: art scale choice keeps the picture below the pixel cap", "[render][fullmap]") {
    CHECK(render::full_map_scale({}) == 1);
    const std::vector<std::int32_t> a{2, 3, 4};
    CHECK(render::full_map_scale(a) == 3);  // 4x would be 16.5 k wide, 84 M pixels
    const std::vector<std::int32_t> b{2};
    CHECK(render::full_map_scale(b) == 2);
}

TEST_CASE("full map: drawn in bands it equals one draw of everything", "[render][fullmap]") {
    World w;
    render::MapRenderer renderer(w.graphics, w.tables);
    const std::optional<render::Rgba32Image> banded = render::render_full_map(renderer, w.map, w.palette);
    REQUIRE(banded.has_value());
    CHECK(banded->size == render::full_map_size());

    render::Framebuffer8 whole(render::full_map_size());
    render::MapRenderer single(w.graphics, w.tables);
    single.draw(whole, w.map, render::full_map_viewport());
    render::Rgba32Image expected;
    render::to_rgba32(whole, w.palette, expected);
    CHECK(banded->bytes == expected.bytes);
    // The synthetic map really draws something.
    bool any = false;
    for (std::size_t i = 0; i < banded->bytes.size() && !any; i += 4) {
        any = banded->bytes[i] != 0;
    }
    CHECK(any);
}

TEST_CASE("full map: the game's view is a part of the picture", "[render][fullmap]") {
    World w;
    render::MapRenderer renderer(w.graphics, w.tables);
    const std::optional<render::Rgba32Image> full = render::render_full_map(renderer, w.map, w.palette);
    REQUIRE(full.has_value());

    // The Berlin start view: camera (8, 0), origin (32, 16), clip 32..479 x 16..447.
    render::Framebuffer8 view_fb(render::kClassicSize);
    render::MapRenderer plain(w.graphics, w.tables);
    plain.draw(view_fb, w.map, {.cell_x = 8, .cell_y = 0});
    render::Rgba32Image view;
    render::to_rgba32(view_fb, w.palette, view);

    // Cell (8, 0) stands at X 16 / Y 8 in the view and at kFullMapMarginLeft + 8 * 32 / kFullMapMarginTop in the
    // picture.
    const render::MapViewport v = render::full_map_viewport();
    const render::Point full_cell = render::cell_screen_position(v, 8, 0);
    const render::Point view_cell = render::cell_screen_position({.cell_x = 8, .cell_y = 0}, 8, 0);
    const std::int32_t dx = full_cell.x - view_cell.x;
    const std::int32_t dy = full_cell.y - view_cell.y;
    int differing = 0;
    for (std::int32_t y = 16; y < 448; ++y) {
        for (std::int32_t x = 32; x < 480; ++x) {
            const std::size_t a = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 4;
            const std::size_t b = (static_cast<std::size_t>(y + dy) * static_cast<std::size_t>(full->size.w) +
                                   static_cast<std::size_t>(x + dx)) *
                                  4;
            differing += view.bytes[a] != full->bytes[b] ? 1 : 0;
        }
    }
    CHECK(differing == 0);
}

TEST_CASE("full map: progress rises to the end and false cancels", "[render][fullmap]") {
    World w;
    render::MapRenderer renderer(w.graphics, w.tables);
    std::vector<int> seen;
    render::FullMapOptions options;
    options.progress = [&seen](int p) {
        seen.push_back(p);
        return true;
    };
    REQUIRE(render::render_full_map(renderer, w.map, w.palette, options).has_value());
    REQUIRE(seen.size() > 3);
    CHECK(std::is_sorted(seen.begin(), seen.end()));
    CHECK(seen.back() >= 90);
    CHECK(seen.back() <= 100);

    int calls = 0;
    options.progress = [&calls](int) { return ++calls < 3; };
    CHECK_FALSE(render::render_full_map(renderer, w.map, w.palette, options).has_value());
    CHECK(calls == 3);
}
