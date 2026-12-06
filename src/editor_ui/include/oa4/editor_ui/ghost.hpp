#pragma once
// The map editor's ghost preview (#65; the game's BAUVORSCHAU, docs/design/ghost-preview.md): what a click of the
// current tool would build, drawn semi-transparent into the map picture at the pointer before the click; what it would
// remove highlighted amber. It runs the command as a dry run on the document (Document::try_command with the map
// layers it leaves), draws the changed cells' columns before and after with the shell's map painter and mixes the
// pixels that differ through the palette (render/ghost.hpp, the same code as the game's). A refused command has no
// picture; the shell marks its footprint red and names the reason at the pointer.
//
//   ghost.lift(canvas);                 // before the map picture is redrawn
//   ghost.plan(key, doc, command, remove, viewport, clip, paint);
//   ghost.paint(canvas);                // after it
#include <optional>
#include <string>

#include "oa4/editor/document.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/render/ghost.hpp"

namespace oa4::editor_ui {

// The document's files with other map layers (a dry run's result).
[[nodiscard]] world::MapData map_data(const editor::Document& doc, const sim::transport::MapLayers& layers);

class EditorGhost {
public:
    // `palette` null: the dither fallback (tests without a palette).
    explicit EditorGhost(const formats::Palette* palette);

    // Plans the ghost of `c` on `doc` unless `key` (the caller's description of document, command and view) is the
    // planned one. Accepted: the place style, or the remove style for `remove`; refused: no picture.
    void plan(const std::string& key, const editor::Document& doc, const editor::Command& c, bool remove,
              const render::MapViewport& view, render::Rect clip, const render::MapPaint& paint);
    // No ghost (lift it first when it is painted).
    void clear() noexcept;
    // Paints the planned ghost into `fb`, keeping the pixels it covers; lift() puts them back.
    void paint(render::Framebuffer8& fb);
    void lift(render::Framebuffer8& fb);
    [[nodiscard]] bool visible() const noexcept { return picture_.has_value() && picture_->has_picture(); }
    [[nodiscard]] bool painted() const noexcept { return !saved_.empty(); }

private:
    std::optional<render::PaletteMixer> mixer_;
    std::string key_{};
    std::optional<render::GhostPicture> picture_{};
    render::GhostStyle style_ = render::GhostStyle::place;
    render::Rect clip_{};
    render::SavedPixels saved_{};
};

}  // namespace oa4::editor_ui
