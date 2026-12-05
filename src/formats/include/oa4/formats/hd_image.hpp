#pragma once
// Replacement art at a whole multiple of the original's pixel size (D6 (b), design docs/design/hd-art.md): indexed
// pixels like the original, or true-colour pixels that keep an anchor index into the reference palette so the
// renderer can follow the game's palette effects (night, seasons, fades, the Börse region).
#include <cstdint>
#include <span>
#include <vector>

#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"

namespace oa4::formats {

inline constexpr std::int32_t kMinArtScale = 2;
inline constexpr std::int32_t kMaxArtScale = 4;

// Marks a true-colour pixel in HdImage::colours (the low 24 bits are 0xRRGGBB).
inline constexpr std::uint32_t kTrueColourFlag = 0x0100'0000U;

[[nodiscard]] constexpr std::uint32_t pack_true_colour(Rgb c) noexcept {
    return kTrueColourFlag | (std::uint32_t{c.r} << 16U) | (std::uint32_t{c.g} << 8U) | c.b;
}
[[nodiscard]] constexpr Rgb unpack_true_colour(std::uint32_t v) noexcept {
    return {.r = static_cast<std::uint8_t>(v >> 16U),
            .g = static_cast<std::uint8_t>(v >> 8U),
            .b = static_cast<std::uint8_t>(v)};
}

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct HdImage {
    std::int32_t scale = 1;    // HD pixels per original pixel along each axis
    std::uint32_t width = 0;   // in HD pixels (= original width * scale)
    std::uint32_t height = 0;  // in HD pixels
    // Palette index per pixel; for a true-colour pixel the anchor (nearest reference-palette entry). Sprites: 0 =
    // transparent (a true-colour sprite pixel never anchors to 0).
    std::vector<std::uint8_t> indices{};
    // Empty for indexed art; else per pixel 0 (use the index) or pack_true_colour(c).
    std::vector<std::uint32_t> colours{};

    [[nodiscard]] bool empty() const noexcept { return width == 0 || height == 0; }
    [[nodiscard]] bool true_colour() const noexcept { return !colours.empty(); }
};
// NOLINTEND(readability-redundant-member-init)

// Index of the palette entry nearest to `c` (weighted RGB distance; ties: the lower index). `skip_zero`: entry 0 is
// never chosen (sprites, where index 0 means transparent).
[[nodiscard]] std::uint8_t nearest_palette_index(const Palette& palette, Rgb c, bool skip_zero) noexcept;

// Indexed art: the pixels as they are. Throws FormatError when the pixel count does not match the size.
[[nodiscard]] HdImage make_hd_image(const IndexedImage& image, std::int32_t scale);

// True-colour art from 8-bit RGBA (width * height * 4 bytes; alpha must already be 0 or 255, checked by the caller).
// Alpha 0 becomes index 0 (transparent); every other pixel gets its colour and the anchor into `reference`
// (never 0 when `sprite`). Throws FormatError when the byte count does not match the size.
[[nodiscard]] HdImage make_hd_image(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> rgba,
                                    const Palette& reference, std::int32_t scale, bool sprite);

}  // namespace oa4::formats
