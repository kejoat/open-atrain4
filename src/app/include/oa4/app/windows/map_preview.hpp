#pragma once
// Remake extra P2, ghost preview (docs/design/ghost-preview.md): the map view as it is and as a command would leave
// it, both drawn by the real map renderer (the "after" picture from the map of the copy that cmd::preview ran the
// command on). The pixels that differ are the object that would be built, removed or added; the tools draw them
// semi-transparent over the map (tools/ghost.hpp). Display only: nothing of the game changes.
#include <functional>
#include <vector>

#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/magnify.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::app {

struct MapPreview {
    sim::cmd::Result result;  // the command's result on the copy
    // Canvas pixels the two pictures cover (inside the map view and the caller's clip); empty = no picture (the copy
    // has no map, or nothing on screen changes).
    render::Rect area{};
    render::Framebuffer8 before;  // area.w x area.h; pixel (0, 0) = the area's top-left canvas pixel
    render::Framebuffer8 after;
    [[nodiscard]] bool has_picture() const noexcept { return !area.empty(); }
};

// Draws `map` with `view` into `fb` (the app's map painter; tests pass their own).
using MapPaint =
    std::function<void(render::Framebuffer8& fb, const world::MapData& map, const render::MapViewport& view)>;

// Map cells whose picture can differ between the two maps: a byte of MB, MR, MH or MA differs, or the cell's DB row
// (cell type) or DR row (track entry) changed. Cells are map coordinates, row order.
[[nodiscard]] std::vector<render::Point> changed_cells(const world::MapData& before, const world::MapData& after);

// Fills out.area / before / after: the columns of the changed cells (their diamonds +- 32 pixels, the whole view
// height, so tall sprites and towers fit) drawn from both maps, converted to canvas pixels through `m` and clipped to
// `clip` (canvas pixels). `view` is the viewport as drawn (the magnified source picture when m.scale() > 1). Leaves
// the area empty when no cell changed or nothing of them is inside the clip.
void render_preview(MapPreview& out, const world::MapData& before, const world::MapData& after,
                    const render::MapViewport& view, const render::Magnifier& m, render::Rect clip,
                    const MapPaint& paint);

}  // namespace oa4::app
