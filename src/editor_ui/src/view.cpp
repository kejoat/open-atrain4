#include "oa4/editor_ui/view.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"
#include "oa4/editor/document.hpp"

namespace oa4::editor_ui {

world::MapData map_data(const editor::Document& doc) {
    // The 13 files as they would be written now: exactly the bytes a saved folder would give the game.
    const editor::FileImage& files = doc.files();
    const auto file = [&](save::SaveFile f) { return files[static_cast<std::size_t>(f)]; };
    world::MapFiles f{.mb = file(save::SaveFile::mb),
                      .mr = file(save::SaveFile::mr),
                      .mh = file(save::SaveFile::mh),
                      .ma = file(save::SaveFile::ma),
                      .db = file(save::SaveFile::db),
                      .dr = file(save::SaveFile::dr),
                      .dc = file(save::SaveFile::dc),
                      .av = file(save::SaveFile::av),
                      .at = file(save::SaveFile::at),
                      .mx = {},
                      .pieces = doc.map().pieces,  // #195: freely placed buildings
                      .at_extra = {}};
    if (const auto& net = doc.network(); net.extra_buses_used()) {  // #382: buses 21..30 drawn after AT's records
        for (unsigned slot = sim::transport::kFirstExtraBusSlot; slot < sim::transport::kAllSlots; ++slot) {
            const auto b = net.vehicles[slot].to_bytes();
            f.at_extra.insert(f.at_extra.end(), b.begin(), b.end());
        }
    }
    if (doc.map().extended()) {
        // Unlimited catalogue (M9.16): all DB rows and the high type byte of every cell.
        f.db = doc.map().db;
        f.mx = doc.map().mx;
    }
    return world::MapData::from_files(std::move(f), doc.name());
}

void MapView::set_area(render::Rect area) {
    if (area.w < 32 || area.h < 16) {
        area.w = std::max(area.w, 32);
        area.h = std::max(area.h, 16);
    }
    area_ = area;
    camera_ = render::clamp_camera(camera_, bounds());
}

void MapView::set_camera(render::Camera camera) {
    camera_ = render::clamp_camera(camera, bounds());
}

void MapView::scroll_pixels(render::Point delta) {
    camera_ = render::scroll_pixels(camera_, delta, bounds());
}

void MapView::scroll_cells(render::ScrollDir dir, std::int32_t step) {
    camera_ = render::scroll_cells(camera_, dir, step, bounds());
}

void MapView::centre_on(render::Point cell) {
    if (rotated_) {
        cell = {world::kMapSize - 1 - cell.x, world::kMapSize - 1 - cell.y};
        // The 180 degree camera is derived from camera_; centre the mirrored cell in it, then map back.
        const render::Camera drawn = render::centre_on(cell, {area_.w * zoom_, area_.h * zoom_}, bounds());
        const render::Camera back = render::rotated_camera(drawn, area_, zoom_, bounds());
        camera_ = back;
        return;
    }
    camera_ = render::centre_on(cell, {area_.w * zoom_, area_.h * zoom_}, bounds());
}

void MapView::set_zoom(std::int32_t zoom) {
    zoom_ = zoom == 2 ? 2 : 1;
    camera_ = render::clamp_camera(camera_, bounds());
}

void MapView::set_deepest_level(std::int32_t d) {
    deepest_ = std::clamp(d, 0, 15);
}

render::CameraBounds MapView::bounds() const {
    render::CameraBounds b = render::camera_limits(area_, zoom_);
    b.even_rows = false;
    b.max.x = std::max(b.max.x, b.min.x);
    b.max.y = std::max(b.max.y, b.min.y);
    return b;
}

render::MapViewport MapView::viewport() const {
    const render::Camera drawn = rotated_ ? render::rotated_camera(camera_, area_, zoom_, bounds()) : camera_;
    render::MapViewport v = render::make_viewport(drawn, area_, deepest_, zoom_, rotated_);
    // #398: the central dock node's edges are off the 8-pixel grid, so clip terrain per pixel (as the game's Modern
    // canvas does, #185) instead of leaving black notches and a strip beside the panels.
    v.pixel_clip = true;
    return v;
}

void draw_map_picture(render::MapRenderer& renderer, render::Framebuffer8& fb, const world::MapData& map,
                      const render::MapViewport& view, const render::MapViewState& state) {
    fb.fill_rect(view.redraw, 0);
    renderer.draw(fb, map, view, state);
}

std::vector<render::Point> brush_cells(render::Point centre, std::int32_t size) {
    size = std::clamp(size, 1, 9);
    std::vector<render::Point> out;
    const std::int32_t lo = -(size - 1) / 2;
    for (std::int32_t dy = lo; dy < lo + size; ++dy) {
        for (std::int32_t dx = lo; dx < lo + size; ++dx) {
            const render::Point c{centre.x + dx, centre.y + dy};
            if (c.x >= 0 && c.y >= 0 && c.x < world::kMapSize && c.y < world::kMapSize) {
                out.push_back(c);
            }
        }
    }
    return out;
}

std::vector<OverlayShape> build_overlays(const render::MapViewport& view, std::span<const std::uint8_t> mh,
                                         const OverlayOptions& options, const OverlayInput& input) {
    std::vector<OverlayShape> out;
    if (!options.enabled) {
        return out;
    }
    const auto add = [&](OverlayKind kind, render::Point cell) {
        out.push_back({.kind = kind, .diamond = render::cell_diamond(view, mh, cell, input.working_level)});
    };
    if (options.grid) {
        const render::CellRange r = render::redraw_cells(view);
        for (std::int32_t y = std::max(r.y0, 0); y < std::min(r.y1, world::kMapSize - 1); ++y) {
            for (std::int32_t x = std::max(r.x0, 0); x < std::min(r.x1, world::kMapSize - 1); ++x) {
                const render::Point vc{x, y};
                add(OverlayKind::grid,
                    view.rotated ? render::Point{world::kMapSize - 1 - x, world::kMapSize - 1 - y} : vc);
            }
        }
    }
    if (options.markers) {
        for (const render::Point m : input.markers) {
            add(OverlayKind::marker, m);
        }
    }
    if (input.selection) {
        add(OverlayKind::selection, *input.selection);
    }
    if (input.cursor) {
        if (options.brush && input.show_brush && input.brush > 1) {
            for (const render::Point c : brush_cells(*input.cursor, input.brush)) {
                add(OverlayKind::brush, c);
            }
        }
        if (options.cursor) {
            add(OverlayKind::cursor, *input.cursor);
        }
    }
    OA4_LOG_TRACE("editor.ui", "overlays: {} shapes", out.size());
    return out;
}

}  // namespace oa4::editor_ui
