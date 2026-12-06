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

// hd_pixel_colour for many pixels with one palette pair, without its per-pixel divisions: per palette index whether
// the anchor got darker, and for those a table of (colour - reference) * Y(now) / Y(reference) for every difference
// -255..255, made on first use. The results are exactly hd_pixel_colour's. Both palettes must outlive it.
class TrueColourLookup {
public:
    TrueColourLookup(const formats::Palette& now, const formats::Palette& reference) : now_(&now), ref_(&reference) {}

    // hd_pixel_colour(c, reference[index], now[index]).
    [[nodiscard]] formats::Rgb colour(std::uint8_t index, formats::Rgb c) {
        if (state_[index] == 0) {
            return make(index, c);
        }
        const formats::Rgb n = now_->colors[index];
        const formats::Rgb r = ref_->colors[index];
        const auto ch = [](int v) { return static_cast<std::uint8_t>(std::clamp(v, 0, 255)); };
        if (state_[index] == 1) {
            return {.r = ch(n.r + c.r - r.r), .g = ch(n.g + c.g - r.g), .b = ch(n.b + c.b - r.b)};
        }
        const std::int16_t* t = scaled_.data() + static_cast<std::size_t>(index) * kSpan + 255;
        return {.r = ch(n.r + t[c.r - r.r]), .g = ch(n.g + t[c.g - r.g]), .b = ch(n.b + t[c.b - r.b])};
    }
    [[nodiscard]] const formats::Palette& now() const noexcept { return *now_; }
    [[nodiscard]] const formats::Palette& reference() const noexcept { return *ref_; }

private:
    static constexpr std::size_t kSpan = 511;
    formats::Rgb make(std::uint8_t index, formats::Rgb c);

    const formats::Palette* now_;
    const formats::Palette* ref_;
    std::array<std::uint8_t, 256> state_{};  // 0 = not looked at, 1 = same or brighter, 2 = darker (table)
    std::vector<std::int16_t> scaled_;
};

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

    // The scale x scale block of logical pixel `p` (ignored outside area()).
    void put(Point p, std::uint8_t index) noexcept;
    // Logical rectangle `rect` (clipped to area()) set to `index`, true colours removed.
    void fill(Rect rect, std::uint8_t index) noexcept;
    // Moves the picture by `by` HD pixels (new pixel p = old pixel p - by); uncovered pixels keep stale values.
    void shift(Point by) noexcept;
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
// Moves an image by `by` pixels (new pixel p = old pixel p - by); uncovered pixels keep stale values (a converted
// HD map follows HdCanvas::shift with it, render/hd_map.hpp).
void shift(Rgba32Image& image, Point by) noexcept;
// Like to_rgba32 without regions, but only the HD rectangles `parts` of `dst` (all of it when dst has another size).
void to_rgba32_part(const HdCanvas& canvas, const formats::Palette& palette, const formats::Palette& reference,
                    std::span<const Rect> parts, Rgba32Image& dst);

}  // namespace oa4::render
