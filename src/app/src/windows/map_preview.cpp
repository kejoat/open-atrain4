// Remake extra P2: the before / after pictures of the ghost preview (oa4/app/windows/map_preview.hpp); the pixel work
// is shared with the map editor in oa4/render/ghost.hpp.
#include "oa4/app/windows/map_preview.hpp"

namespace oa4::app {

void render_preview(MapPreview& out, const world::MapData& before, const world::MapData& after,
                    const render::MapViewport& view, const render::Magnifier& m, render::Rect clip,
                    const MapPaint& paint) {
    render::render_ghost_picture(out, before, after, view, m, clip, paint);
}

}  // namespace oa4::app
