#pragma once
// Which layer drew each pixel of the 8-bit canvas, for HD art in the game window (D6 (b), docs/design/hd-art.md
// section 5). The 8-bit canvas stays the authority; the plane only says where an HD picture may be shown instead of a
// canvas pixel: a tag per pixel, 0 for anything drawn by the UI primitives (boxes, lines, text), kMapTag for the map
// view, or the id of a picture placement (a picture drawn at a place, maybe lengthened like the map screen's frame
// pictures). Canvas writes the tags while a plane is attached (Canvas::set_layers), the background stack saves and
// restores them with the pixels, and the map view claims its rectangle after drawing (fill).
//
// Writers that bypass Canvas (software cursor, hover highlight) do not change tags; the HD presentation therefore
// also compares each tagged pixel with what the tag's layer drew there (app/hd_layers.hpp) and shows the canvas
// pixel wherever they differ.
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "oa4/formats/indexed_image.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::ui {

inline constexpr std::uint16_t kNoTag = 0;
inline constexpr std::uint16_t kMapTag = 1;

// A picture drawn at `at`, lengthened by `extra` pixels: the gap is inserted before column `split.x` / row `split.y`
// and filled with column `source.x` / row `source.y` (ui::Extension; extra = (0, 0) = a plain blit).
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct PicturePlacement {
    const formats::IndexedImage* image = nullptr;
    render::Point at{};
    render::Size extra{};
    render::Point split{};
    render::Point source{};
    friend bool operator==(const PicturePlacement&, const PicturePlacement&) = default;
};
// NOLINTEND(readability-redundant-member-init)

class LayerPlane {
public:
    // Placement ids are 2..kMaxPlacements + 1; when they run out the plane forgets all placements and tags.
    static constexpr std::size_t kMaxPlacements = 4096;

    // Every tag 0, no placements; the whole plane is dirty.
    void reset(render::Size size);
    [[nodiscard]] render::Size size() const noexcept { return size_; }
    [[nodiscard]] std::span<const std::uint16_t> tags() const noexcept { return tags_; }
    [[nodiscard]] std::uint16_t tag_at(render::Point p) const noexcept;

    // The tag of a placement (the same placement gets the same tag again).
    [[nodiscard]] std::uint16_t tag_for(const PicturePlacement& placement);
    // The placement of a picture tag; nullptr for kNoTag, kMapTag and unknown tags.
    [[nodiscard]] const PicturePlacement* placement(std::uint16_t tag) const noexcept;
    [[nodiscard]] std::size_t placement_count() const noexcept { return placements_.size(); }
    // Picture pixel shown at canvas pixel `p` by the placement of `tag` (nullopt outside the picture).
    [[nodiscard]] std::optional<render::Point> source_pixel(std::uint16_t tag, render::Point p) const noexcept;

    // Sets the tag of one pixel / a rectangle (clipped) and adds it to the dirty rectangle.
    void set(render::Point p, std::uint16_t tag) noexcept;
    void fill(render::Rect rect, std::uint16_t tag) noexcept;
    // Row y from x0 (clipped), for the blit loops; the caller marks the area dirty itself.
    [[nodiscard]] std::span<std::uint16_t> row_from(std::int32_t x0, std::int32_t y) noexcept;
    void mark_dirty(render::Rect rect) noexcept;
    // The bounding box of every change since the last call (empty when nothing changed).
    [[nodiscard]] render::Rect take_dirty() noexcept;
    [[nodiscard]] render::Rect dirty() const noexcept { return dirty_; }
    // Bumped whenever tags may name other placements than before (reset, placements forgotten).
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }

private:
    render::Size size_{};
    std::uint64_t generation_ = 0;
    std::vector<std::uint16_t> tags_;
    std::vector<PicturePlacement> placements_;  // tag = index + 2
    render::Rect dirty_{};
};

}  // namespace oa4::ui
