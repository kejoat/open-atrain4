#pragma once
// HD target for replacement art at 2x..4x (D6 (b), design docs/design/hd-art.md): a picture at `scale` times a
// rectangle of the canvas, kept next to the 8-bit framebuffer (which stays the authority for picking and the Classic
// mode). Pixels are palette indices like the framebuffer's, plus an optional true colour per pixel whose index is its
// anchor; the conversion to RGBA applies the palette shown now to both.
//
//   HdCanvas hd;
//   hd.reset(view, 2);                       // the map view at 2x
//   renderer.set_hd(&hd, &hd_sprites);       // the renderer writes both pictures
//   renderer.draw(fb, map, viewport);
//   to_rgba32(hd, palette_now, reference, {}, rgba);
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "oa4/formats/hd_image.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"

namespace oa4::render {

// Largest of `available` (art scales, e.g. {2, 4}) that divides `density` (output pixels per canvas pixel, whole
// number); 1 (the original art) when none does or density < 2.
[[nodiscard]] std::int32_t choose_art_scale(std::int32_t density, std::span<const std::int32_t> available) noexcept;

// The colour of a true-colour pixel `colour` anchored to an entry that is `reference` in the reference palette and
// `now` in the palette shown now (design section 4): now + (colour - reference) * min(1, Y(now) / Y(reference)).
// Returns `colour` when now == reference.
[[nodiscard]] formats::Rgb hd_pixel_colour(formats::Rgb colour, formats::Rgb reference, formats::Rgb now) noexcept;

class HdCanvas {
public:
    struct BlitOptions {
        bool mirrored = false;                                 // flip horizontally (TV.DAT)
        bool transparent_zero = true;                          // index 0 is not drawn (sprites)
        std::int32_t max_rows = -1;                            // logical rows to draw from the top; negative = all
        const std::array<std::uint8_t, 256>* remap = nullptr;  // index remap (vehicle liveries); also anchors
        // The palette true-colour art is anchored to: a remapped true-colour pixel keeps its detail relative to the
        // new anchor (colour - reference[old] + reference[new]); without it the pixel becomes the new index.
        const formats::Palette* reference = nullptr;
    };

    // Covers logical rectangle `area` at `scale` (1..formats::kMaxArtScale), filled with index `fill`. Throws
    // std::invalid_argument for a bad scale or a size above kMaxFramebufferSide per side.
    void reset(Rect area, std::int32_t scale, std::uint8_t fill = 0);

    [[nodiscard]] Rect area() const noexcept { return area_; }
    [[nodiscard]] std::int32_t scale() const noexcept { return scale_; }
    [[nodiscard]] Size size() const noexcept { return size_; }  // in HD pixels
    [[nodiscard]] std::span<const std::uint8_t> indices() const noexcept { return indices_; }
    // Empty until the first true-colour pixel; then per pixel 0 or formats::pack_true_colour.
    [[nodiscard]] std::span<const std::uint32_t> colours() const noexcept { return colours_; }

    // The scale x scale block of logical pixel `p` (ignored outside area()). Inline: the map renderer calls it for
    // every pixel it writes while HD is on.
    void put(Point p, std::uint8_t index) noexcept {
        const std::int32_t lx = p.x - area_.x;
        const std::int32_t ly = p.y - area_.y;
        if (lx < 0 || ly < 0 || lx >= area_.w || ly >= area_.h) {
            return;
        }
        const auto w = static_cast<std::size_t>(size_.w);
        const std::size_t first = offset(lx * scale_, ly * scale_);
        std::uint8_t* d = indices_.data() + first;
        if (scale_ == 2) {
            d[0] = index;
            d[1] = index;
            d[w] = index;
            d[w + 1] = index;
        } else {
            for (std::int32_t y = 0; y < scale_; ++y, d += w) {
                std::fill_n(d, scale_, index);
            }
        }
        if (!colours_.empty()) {
            std::uint32_t* c = colours_.data() + first;
            for (std::int32_t y = 0; y < scale_; ++y, c += w) {
                std::fill_n(c, scale_, 0U);
            }
        }
    }
    // Logical rectangle `rect` (clipped to area()) set to `index`, true colours removed.
    void fill(Rect rect, std::uint8_t index) noexcept;
    // The pixels of `fb` inside `rect` (logical, clipped to fb and area()) as blocks.
    void upscale(const Framebuffer8& fb, Rect rect) noexcept;
    // Draws `image` with its top-left corner at logical `at`, clipped to logical `clip` and area(). An image of
    // another scale is skipped (logged): the caller picks art of this canvas's scale.
    void blit(const formats::HdImage& image, Point at, Rect clip, const BlitOptions& options) noexcept;

    // Pixel at HD position (0..size()); throws std::out_of_range outside.
    [[nodiscard]] std::uint8_t index_at(Point hd) const;
    [[nodiscard]] std::uint32_t colour_at(Point hd) const;

private:
    [[nodiscard]] std::size_t offset(std::int32_t hx, std::int32_t hy) const noexcept {
        return static_cast<std::size_t>(hy) * static_cast<std::size_t>(size_.w) + static_cast<std::size_t>(hx);
    }

    Rect area_{};
    std::int32_t scale_ = 1;
    Size size_{};
    std::vector<std::uint8_t> indices_;
    std::vector<std::uint32_t> colours_;
};

// HD canvas -> RGBA of canvas.size(): every index through `palette` (inside a region: the region's palette, regions in
// logical coordinates as for the 8-bit conversion), true-colour pixels with hd_pixel_colour against `reference`
// (the palette the art was anchored to).
void to_rgba32(const HdCanvas& canvas, const formats::Palette& palette, const formats::Palette& reference,
               std::span<const PaletteRegion> regions, Rgba32Image& dst);

}  // namespace oa4::render
