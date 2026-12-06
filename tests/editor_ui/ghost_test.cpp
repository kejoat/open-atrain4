// The map editor's ghost preview (#65): the game's BAUVORSCHAU pixels (render/ghost.hpp) over the editor's map picture.
// A test painter colours every cell's diamond by its cell type and track entry, so a station changes pixels; the
// ghost mixes them in, lift() restores the picture exactly, a refused command has no ghost.
#include "oa4/editor_ui/ghost.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/editor_ui/view.hpp"
#include "oa4/render/picking.hpp"

using namespace oa4;
namespace tr = sim::transport;

namespace {

void paint_cells(render::Framebuffer8& fb, const world::MapData& map, const render::MapViewport& view) {
    static const std::vector<std::uint8_t> mh(static_cast<std::size_t>(world::kMapCells), 0);
    for (int y = 0; y < world::kMapSize; ++y) {
        for (int x = 0; x < world::kMapSize; ++x) {
            const render::Diamond d = render::cell_diamond(view, mh, {x, y}, 3);
            const auto& [top, left, right, bottom] = d.corner;
            if (right.x < view.redraw.x || left.x >= view.redraw.x + view.redraw.w || bottom.y < view.redraw.y ||
                top.y >= view.redraw.y + view.redraw.h) {
                continue;
            }
            const int v = map.cell_type(x, y) * 29 + map.track_entry(x, y) * 13;
            const auto colour = static_cast<std::uint8_t>(0x40 + v % 0x70);
            for (std::int32_t py = top.y; py <= bottom.y; ++py) {
                for (std::int32_t px = left.x; px <= right.x; ++px) {
                    if (view.redraw.contains({px, py}) && render::diamond_contains(d, {px, py})) {
                        fb.put({px, py}, colour);
                    }
                }
            }
        }
    }
}

editor::MapCell step(const tr::Tables& t, editor::MapCell c, int d, int n = 1) {
    for (int k = 0; k < n; ++k) {
        const tr::Cell p = tr::neighbour(t, c.x, c.y, d);
        c = {p.x, p.y};
    }
    return c;
}

}  // namespace

TEST_CASE("editor ghost: the station at the pointer, mixed into the picture and lifted exactly", "[editor_ui][ghost]") {
    editor::Tables tables;
    tables.transport = sim::test::make_build_tables();
    auto doc = editor::Document::create_blank(tables, 1, "GHOST");
    const tr::Tables& t = doc->network().tables;
    const editor::MapCell cursor{20, 30};
    const editor::MapCell row = step(t, cursor, 7);
    REQUIRE(doc->execute(editor::SimCommand{
                             editor::track_drag_command(t, tr::TrackTool::rail, false, row, step(t, row, 5, 4), 3)})
                .ok());
    render::MapViewport view;
    view.cell_x = 10;
    view.cell_y = 10;
    const render::Rect clip = view.redraw;
    render::Framebuffer8 fb({640, 480}, 0);
    paint_cells(fb, editor_ui::map_data(*doc), view);
    const render::Framebuffer8 plain = fb;

    for (const bool with_palette : {false, true}) {
        formats::Palette palette;
        for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
            palette.colors[i] = {static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(255 - i),
                                 static_cast<std::uint8_t>((i * 7) % 256)};
        }
        editor_ui::EditorGhost ghost(with_palette ? &palette : nullptr);
        const editor::Command build = editor::SimCommand{editor::station_command(false, 1, false, cursor, 3)};
        ghost.plan("a", *doc, build, false, view, clip, paint_cells);
        REQUIRE(ghost.visible());
        ghost.paint(fb);
        CHECK(ghost.painted());
        int changed = 0;
        for (std::int32_t y = 0; y < fb.height(); ++y) {
            for (std::int32_t x = 0; x < fb.width(); ++x) {
                changed += fb.at({x, y}) != plain.at({x, y}) ? 1 : 0;
            }
        }
        CHECK(changed > 100);  // the building and station track rows
        // The pixel of the building row's first cell is mixed (place style), the map elsewhere untouched.
        const render::Diamond d =
            render::cell_diamond(view, std::vector<std::uint8_t>(world::kMapCells, 0), {cursor.x, cursor.y}, 3);
        const render::Point centre{(d.corner[1].x + d.corner[2].x) / 2, (d.corner[0].y + d.corner[3].y) / 2};
        CHECK((fb.at(centre) != plain.at(centre) ||
               fb.at({centre.x + 1, centre.y}) != plain.at({centre.x + 1, centre.y})));
        CHECK(fb.at({clip.x + 1, clip.y + 1}) == plain.at({clip.x + 1, clip.y + 1}));
        ghost.lift(fb);
        CHECK(std::ranges::equal(fb.pixels(), plain.pixels()));
        CHECK_FALSE(ghost.painted());
        // Planned again with the same key: nothing new; a refused command (no rails there): no ghost.
        ghost.plan("a", *doc, build, false, view, clip, paint_cells);
        CHECK(ghost.visible());
        ghost.plan("b", *doc, editor::SimCommand{editor::station_command(false, 1, false, {60, 60}, 3)}, false, view,
                   clip, paint_cells);
        CHECK_FALSE(ghost.visible());
        ghost.paint(fb);
        CHECK(std::ranges::equal(fb.pixels(), plain.pixels()));
    }
}
