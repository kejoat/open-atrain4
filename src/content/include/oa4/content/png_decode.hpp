#pragma once
// PNG reader for mod art (M8.5, owner decision D6): replacement pictures, sprites, palettes and fonts are indexed
// PNG files; HD art (D6 (b), docs/design/hd-art.md) may also be true colour. Only what that needs is decoded: colour
// type 3 (palette, 1/2/4/8 bit), colour type 0 (greyscale, 1/2/4/8 bit, read as indices) and colour types 2 / 6 (RGB /
// RGBA, 8 bit, read as RGBA), not interlaced.

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"

namespace oa4::content {

inline constexpr std::uint32_t kMaxPngSide = 4096;  // mod art is at most screen sized; guards allocations
inline constexpr std::uint64_t kMaxPngPixels = std::uint64_t{kMaxPngSide} * kMaxPngSide;

// What the caller expects, checked against IHDR before any image data is inflated or allocated: a caller that knows
// the size (a replacement for an original picture) passes it, every other caller a pixel budget. A crafted header
// can then no longer make the decoder allocate width * height * 4 bytes for a file of a few bytes.
struct PngExpect {
    std::uint32_t width = 0;                   // 0 = any width
    std::uint32_t height = 0;                  // 0 = any height
    std::uint64_t max_pixels = kMaxPngPixels;  // width * height at most
};

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct DecodedPng {
    // One index (or grey value) per pixel; for colour types 2 and 6 only width and height are set (pixels empty).
    formats::IndexedImage image{};
    std::uint8_t color_type = 0;          // 0 = greyscale, 2 = RGB, 3 = palette, 6 = RGBA
    std::uint8_t bit_depth = 0;           // 1, 2, 4 or 8 (always 8 for RGB and RGBA)
    std::vector<formats::Rgb> palette{};  // PLTE entries (colour type 3), at most 256
    std::vector<std::uint8_t> alpha{};    // tRNS entries (colour type 3): alpha per palette index, may be shorter
    std::vector<std::uint8_t> rgba{};     // colour types 2 and 6: width * height * 4 bytes (RGB: alpha 255)
    bool colour_key = false;              // colour type 0 or 2 with a tRNS chunk (a transparent colour)

    [[nodiscard]] bool true_colour() const noexcept { return color_type == 2 || color_type == 6; }
};
// NOLINTEND(readability-redundant-member-init)

// Throws formats::FormatError naming `what`, the chunk and the values: not a PNG, CRC mismatch, a second IHDR, an
// unsupported colour type, bit depth or interlace method, a side above kMaxPngSide, a size other than `expect` or
// above its pixel budget, damaged image data. The output buffer grows with the data actually inflated.
[[nodiscard]] DecodedPng decode_png(std::span<const std::uint8_t> bytes, const std::string& what,
                                    const PngExpect& expect = {});

}  // namespace oa4::content
