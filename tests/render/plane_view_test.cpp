// Airport planes on the map view (docs/spec/transport.md 4.13): the pieces the plane model writes are drawn by the
// map view like any other sprite: in the air at the plane's level, parked as a track piece on the ground, rows from
// 127 on folded so the plane appears where its unfolded cell and level would be on the screen, and not at all in the
// 180 degree view. Synthetic sprites (every pixel of sprite i is i % 200 + 20) on the synthetic city fixture.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <vector>

#include "../sim/city_test_util.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/sim/city/planes.hpp"
#include "oa4/world/map_data.hpp"

using namespace oa4;
using render::MapDrawCall;
using sim::test::CityFixture;
namespace ct = oa4::sim::city;
namespace tr = oa4::sim::transport;

namespace {

constexpr std::uint8_t kPlanePixel = ct::kPlaneSprite % 200 + 20;

render::MapGraphics make_graphics() {
    render::MapGraphics g;
    g.sprites.resize(formats::kSpriteCount);
    for (std::size_t i = 0; i < g.sprites.size(); ++i) {
        formats::Sprite& s = g.sprites[i];
        s.y_offset = static_cast<std::uint16_t>(i % 4);
        s.image.width = 32;
        s.image.height = 2;
        s.image.pixels.assign(64, static_cast<std::uint8_t>(i % 200 + 20));
        s.image.pixels[0] = 0;
        s.image.pixels[32] = 0;
    }
    g.masks.assign(render::kSlopeMaskCount * render::kSlopeMaskBytes, 0);
    g.tv.assign(world::kTotalSpriteIds, world::kNoMirror);
    g.wide.assign(world::kTotalSpriteIds, 1);
    g.masks16.assign(render::kSlopeMaskCount * render::kHalfMaskBytes, 0);
    return g;
}

world::GameTables make_tables() {
    world::GameTables t;
    world::ViewTables& v = t.view;
    v.slope_shape.fill(4);
    v.shape_y.fill(0);
    v.shape_height.fill(8);
    v.wall_left = {24, 20, 16, 12, 8};
    v.wall_right = {24, 20, 16, 12, 8};
    v.wall_bottom = {32, 28, 24, 20, 16};
    for (std::size_t i = 0; i < v.slope_colours.size(); ++i) {
        v.slope_colours[i] = static_cast<std::uint16_t>(0x80 + i);
    }
    v.terrain_ids = {0x0D, 0x0E, 0x2E, 0x2F, 0x10, 0x11, 0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0x34, 0x35};
    for (std::size_t i = 0; i < v.rotate_remap.size(); ++i) {
        v.rotate_remap[i] = static_cast<std::uint8_t>(i);
    }
    v.track_kind[ct::kPlaneSprite] = 1;  // a plain piece (track pieces of kind 0 are not drawn)
    return t;
}

std::vector<std::uint8_t> u16_le(const std::vector<std::uint16_t>& v) {
    std::vector<std::uint8_t> out;
    out.reserve(v.size() * 2);
    for (const std::uint16_t w : v) {
        out.push_back(static_cast<std::uint8_t>(w & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(w >> 8U));
    }
    return out;
}

struct Drawn {
    render::Framebuffer8 fb{{640, 480}, 0xEE};
    std::vector<MapDrawCall> trace;
};

struct PlaneView : CityFixture {
    render::MapGraphics graphics = make_graphics();

    PlaneView() {
        c.state.stats.airport = 1;
        ct::planes_place(c, state, 64, 40);
    }
    void cycle() {
        for (int k = 0; k < ct::kPlaneTicks; ++k) {
            ct::planes_tick(c, state);
        }
    }
    [[nodiscard]] Drawn draw(const render::MapViewport& view) const {
        world::MapFiles f;
        f.mb = net.map.mb;
        f.mr = u16_le(net.map.mr);
        f.mh = net.map.mh;
        f.ma = net.map.ma;
        f.db = net.map.db;
        f.dr = net.map.dr;
        f.dc = u16_le(net.map.dc);
        f.av.assign(7168, 0);
        Drawn d;
        render::MapRenderer renderer(graphics, make_tables());
        renderer.set_trace(&d.trace);
        renderer.draw(d.fb, world::MapData::from_files(std::move(f), "synthetic"), view);
        return d;
    }
    // The view that shows cell (x, y) at `level` near screen row 300 of the main window.
    static render::MapViewport view_of(int x, int y, int level) {
        return {.cell_x = std::clamp(x - 6, 0, 111), .cell_y = std::clamp(y - (284 + 16 * level) / 8, 0, 127)};
    }
};

// The draw call of sprite 0xC6 at cell (x, y) (any cell when x < 0): the other plane may be on the screen too.
std::optional<MapDrawCall> plane_call(const Drawn& d, int x = -1, int y = -1) {
    const auto it = std::ranges::find_if(d.trace, [&](const MapDrawCall& c) {
        return c.kind == MapDrawCall::Kind::sprite && c.id == ct::kPlaneSprite &&
               (x < 0 || (c.cell_x == x && c.cell_y == y));
    });
    return it == d.trace.end() ? std::nullopt : std::optional<MapDrawCall>(*it);
}

// Screen place of a cell's level by the view's formula (any row, also off the map): x and the level's base y.
render::Point level_place(const render::MapViewport& view, int x, int y, int level) {
    const render::Point p = render::cell_screen_position(view, x, y);
    return {p.x, p.y - 16 * level};
}

// A pixel of sprite 0xC6 near the top-left corner of its draw call.
bool plane_pixel(const Drawn& d, const MapDrawCall& c) {
    for (int dy = -4; dy < 6; ++dy) {
        for (int dx = 0; dx < 32; ++dx) {
            const render::Point p{c.at.x + dx, c.at.y + dy};
            if (p.x >= 0 && p.y >= 0 && p.x < 640 && p.y < 480 && d.fb.at(p) == kPlanePixel) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

TEST_CASE("plane view: in the air, folded from the rows below the map, parked on the ground", "[render][planes]") {
    PlaneView f;
    bool folded = false;
    bool air = false;
    for (int n = 0; n < 2000 && !(folded && air); ++n) {
        f.cycle();
        const sim::PlaneRecord& r = f.state.planes.records[0];
        if ((r.phase != 5 && r.phase != 6) || r.pos == r.prev || r.pos.x < 8 || r.pos.x > 120) {
            continue;
        }
        int y = r.pos.y;
        int level = r.pos.level;
        if (y >= 127) {
            const int d = (y - 126) / 2;
            y -= 2 * d;
            level -= d;
            // Row 127 is never drawn by a full redraw (maps.md); the original shows it only through cell redraws.
            if (folded || level < 1 || y != 126) {
                continue;
            }
        } else if (air || level <= 3) {
            continue;
        }
        const render::MapViewport view = PlaneView::view_of(r.pos.x, y, level);
        const Drawn d = f.draw(view);
        const auto call = plane_call(d, r.pos.x, y);
        REQUIRE(call.has_value());
        CHECK(call->level == level);
        // A folded plane shows where its unfolded cell and level would be.
        CHECK(level_place(view, r.pos.x, y, level) == level_place(view, r.pos.x, r.pos.y, r.pos.level));
        CHECK(call->at.x == level_place(view, r.pos.x, y, level).x);
        CHECK(plane_pixel(d, *call));
        (r.pos.y >= 127 ? folded : air) = true;
    }
    CHECK((folded && air));

    // Parked: a track piece at the ground level of its cell.
    for (int n = 0; n < 2000 && f.state.planes.records[0].phase != 1; ++n) {
        f.cycle();
    }
    const sim::PlaneRecord& r = f.state.planes.records[0];
    REQUIRE(r.phase == 1);
    const render::MapViewport view = PlaneView::view_of(r.home_x, r.home_y, r.ground);
    const Drawn d = f.draw(view);
    const auto call = plane_call(d, r.home_x, r.home_y);
    REQUIRE(call.has_value());
    CHECK(call->level == r.ground);
    CHECK(call->at.x == level_place(view, r.home_x, r.home_y, r.ground).x);
    CHECK(plane_pixel(d, *call));

    // The 180 degree view leaves planes out (maps.md "180 degree view"); a sprite above the parked plane stays.
    REQUIRE(f.net.map.set_cell_sprite(r.home_x, r.home_y, r.ground + 1, 0x21));
    render::MapViewport rotated = PlaneView::view_of(127 - r.home_x, 127 - r.home_y, r.ground);
    rotated.rotated = true;
    const Drawn turned = f.draw(rotated);
    CHECK_FALSE(plane_call(turned).has_value());
    CHECK(std::ranges::any_of(turned.trace, [](const MapDrawCall& c) { return c.id == 0x21; }));
}
