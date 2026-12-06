#pragma once
// Remake extra P2, ghost preview (docs/design/ghost-preview.md): the map view as it is and as a command would leave
// it, both drawn by the real map renderer (the "after" picture from the map of the copy that cmd::preview ran the
// command on). The pixels that differ are the object that would be built, removed or added; the tools draw them
// semi-transparent over the map (tools/ghost.hpp). Display only: nothing of the game changes.
#include <functional>
#include <vector>

#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/ghost.hpp"
#include "oa4/render/magnify.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::app {

struct MapPreview : render::GhostPicture {
    sim::cmd::Result result;  // the command's result on the copy
};

using render::changed_cells;
using MapPaint = render::MapPaint;

// render::render_ghost_picture into `out` (the before / after pictures of the changed cells' columns).
void render_preview(MapPreview& out, const world::MapData& before, const world::MapData& after,
                    const render::MapViewport& view, const render::Magnifier& m, render::Rect clip,
                    const MapPaint& paint);

}  // namespace oa4::app
