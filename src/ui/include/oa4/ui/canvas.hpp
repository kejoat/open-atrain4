#pragma once
// Drawing primitives on the 8-bit framebuffer with the original's semantics (docs/spec/ui.md section 2.3): line,
// outline and filled box with a clip rectangle, opaque and keyed picture blits, and the glyph drawers.
#include <cstdint>
#include <string_view>

#include "oa4/formats/font.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/ui/layer_plane.hpp"

namespace oa4::ui {

// Inclusive pixel rectangle (the original's clip registers hold both corners).
struct ClipRect {
    std::int32_t x1 = 0;
    std::int32_t y1 = 0;
    std::int32_t x2 = 0;
    std::int32_t y2 = 0;
    friend bool operator==(const ClipRect&, const ClipRect&) = default;
};

// Mode of the rectangle primitive: 0 = line (Bresenham), 1 = outline, 2 = filled box.
enum class DrawMode : std::uint8_t { line = 0, outline = 1, box = 2 };

class Canvas {
public:
    explicit Canvas(render::Framebuffer8& framebuffer) : fb_(&framebuffer) { reset_clip(); }

    [[nodiscard]] render::Framebuffer8& framebuffer() noexcept { return *fb_; }
    [[nodiscard]] const render::Framebuffer8& framebuffer() const noexcept { return *fb_; }

    // Clip for the primitives and pictures. Always intersected with the framebuffer. reset_clip() = whole screen.
    void set_clip(ClipRect clip) noexcept;
    void reset_clip() noexcept;
    [[nodiscard]] ClipRect clip() const noexcept { return clip_; }

    // Horizontal clip for glyphs (inclusive): a glyph is drawn only when all 8 columns fit.
    void set_text_clip(std::int32_t x1, std::int32_t x2) noexcept;
    void reset_text_clip() noexcept;
    [[nodiscard]] std::int32_t text_clip_x1() const noexcept { return text_x1_; }
    [[nodiscard]] std::int32_t text_clip_x2() const noexcept { return text_x2_; }

    // HD art (layer_plane.hpp): the plane whose tags follow every write (nullptr = none, the default). Writes tag
    // their pixels with tag(): kNoTag, or a picture's placement while picture(), picture_keyed() or a caller that set
    // tag_picture() draws.
    void set_layers(LayerPlane* plane) noexcept { layers_ = plane; }
    [[nodiscard]] LayerPlane* layers() const noexcept { return layers_; }
    [[nodiscard]] std::uint16_t tag() const noexcept { return tag_; }
    void set_tag(std::uint16_t tag) noexcept { tag_ = tag; }
    // Sets the tag of `placement` for the following writes and returns the previous tag (no-op without a plane).
    std::uint16_t tag_picture(const PicturePlacement& placement);

    void pixel(std::int32_t x, std::int32_t y, std::uint8_t index) noexcept;
    void rect(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::uint8_t index,
              DrawMode mode) noexcept;
    void line(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::uint8_t index) noexcept;
    void outline(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::uint8_t index) noexcept;
    void box(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::uint8_t index) noexcept;

    // Opaque picture (the original's picture_draw); clipped.
    void picture(const formats::IndexedImage& image, std::int32_t x, std::int32_t y) noexcept;
    // Picture without the pixels equal to `transparent` (the original skips index 0).
    void picture_keyed(const formats::IndexedImage& image, std::int32_t x, std::int32_t y,
                       std::uint8_t transparent = 0) noexcept;

    // One glyph, transparent: only set glyph pixels are written, `rows` glyph rows from the top. Skipped when it
    // does not fit the text clip or the code has no glyph. Returns true when something was drawn.
    bool glyph_transparent(const formats::BitmapFont& font, std::uint8_t code, std::int32_t x, std::int32_t y,
                           std::uint8_t index, std::uint32_t rows) noexcept;
    // One glyph as an opaque cell, `foreground` (default black 0) on `background`: the original's inverse drawer used
    // by the status clock and the number fields (ui.md 8.2).
    void glyph_inverse(const formats::BitmapFont& font, std::uint8_t code, std::int32_t x, std::int32_t y,
                       std::uint8_t background, std::uint32_t rows, std::uint8_t foreground = 0) noexcept;

private:
    render::Framebuffer8* fb_;
    LayerPlane* layers_ = nullptr;
    std::uint16_t tag_ = kNoTag;
    ClipRect clip_{};
    std::int32_t text_x1_ = 0;
    std::int32_t text_x2_ = 0;
};

// Glyph strings (docs/spec/ui.md 2.3). All transparent, one colour.
// 16-pixel font, advance 8; the string ends at a code below 0x20 (and at 'p' when `stop_at_p`).
void draw_text16(Canvas& canvas, const formats::BitmapFont& font, std::string_view text, std::int32_t x, std::int32_t y,
                 std::uint8_t index, bool stop_at_p = false) noexcept;
// 8-pixel fonts: ASC08S advance 6 (space 3), ASC08L advance 9 (space 4), `fixed_pen` = every character at x.
void draw_text8(Canvas& canvas, const formats::BitmapFont& font, std::string_view text, std::int32_t x, std::int32_t y,
                std::uint8_t index, bool fixed_pen = false) noexcept;

// Modern (#359): `text` rotated 90 degrees counter-clockwise (reads bottom to top), as the Artdink copyright strip of
// the medium satellite stage: glyph row r lands on column x + r, the first character's pen starts at row `y_bottom`
// and moves up. Same pens as draw_text8; transparent, one colour.
void draw_text8_vertical(Canvas& canvas, const formats::BitmapFont& font, std::string_view text, std::int32_t x,
                         std::int32_t y_bottom, std::uint8_t index) noexcept;
// Length in pixels of `text` drawn with draw_text8 (pen advances, no gap after the last glyph).
[[nodiscard]] std::int32_t text8_length(const formats::BitmapFont& font, std::string_view text) noexcept;

}  // namespace oa4::ui
