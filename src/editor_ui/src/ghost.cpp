#include "oa4/editor_ui/ghost.hpp"

#include <exception>

#include "oa4/core/log.hpp"
#include "oa4/editor_ui/view.hpp"

namespace oa4::editor_ui {

namespace {

std::vector<std::uint8_t> u16_le(const std::vector<std::uint16_t>& words) {
    std::vector<std::uint8_t> out;
    out.reserve(words.size() * 2);
    for (const std::uint16_t w : words) {
        out.push_back(static_cast<std::uint8_t>(w & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(w >> 8U));
    }
    return out;
}

}  // namespace

world::MapData map_data(const editor::Document& doc, const sim::transport::MapLayers& m) {
    world::MapFiles f = map_data(doc).files();
    f.mb = m.mb;
    f.mr = u16_le(m.mr);
    f.mh = m.mh;
    f.ma = m.ma;
    f.dc = u16_le(m.dc);
    if (m.extended()) {
        f.db = m.db;
        f.mx = m.mx;
    } else {
        f.db.assign(m.db.begin(), m.db.begin() + static_cast<std::ptrdiff_t>(std::min(m.db.size(), f.db.size())));
    }
    f.dr = m.dr;
    f.pieces = m.pieces;  // #195: freely placed buildings
    return world::MapData::from_files(std::move(f), doc.name());
}

EditorGhost::EditorGhost(const formats::Palette* palette) {
    if (palette != nullptr) {
        mixer_.emplace(*palette);
    }
}

void EditorGhost::plan(const std::string& key, const editor::Document& doc, const editor::Command& c, bool remove,
                       const render::MapViewport& view, render::Rect clip, const render::MapPaint& paint) {
    if (key == key_) {
        return;
    }
    key_ = key;
    picture_.reset();
    clip_ = clip;
    style_ = remove ? render::GhostStyle::remove : render::GhostStyle::place;
    try {
        sim::transport::MapLayers after;
        const editor::CommandPreview p = doc.try_command(c, &after);
        if (!p.result.ok() || p.cells.empty()) {
            return;
        }
        render::GhostPicture pic;
        render::render_ghost_picture(pic, map_data(doc), map_data(doc, after), view, render::Magnifier{}, clip, paint);
        picture_ = std::move(pic);
    } catch (const std::exception& e) {
        OA4_LOG_WARN("editor.ui", "ghost preview of {} not drawn: {}", editor::to_string(c), e.what());
    }
}

void EditorGhost::clear() noexcept {
    key_.clear();
    picture_.reset();
}

void EditorGhost::paint(render::Framebuffer8& fb) {
    if (!visible() || painted()) {
        return;
    }
    render::draw_ghost(fb, *picture_, style_, mixer_ ? &*mixer_ : nullptr, render::PaintRegion(clip_), saved_);
}

void EditorGhost::lift(render::Framebuffer8& fb) {
    saved_.restore(fb);
}

}  // namespace oa4::editor_ui
