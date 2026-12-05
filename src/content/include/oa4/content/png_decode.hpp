#pragma once
// PNG reader for mod art (M8.5, owner decision D6 (a)): replacement pictures, sprites, palettes and fonts are indexed
// PNG files. Only what that needs is decoded: colour type 3 (palette, 1/2/4/8 bit) and colour type 0 (greyscale,
// 1/2/4/8 bit, read as indices), not interlaced. Larger or true-colour art (D6, after 1.0) would add an RGBA path here.

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"

namespace oa4::content {

inline constexpr std::uint32_t kMaxPngSide = 4096;  // mod art is at most screen sized; guards allocations

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct DecodedPng {
    formats::IndexedImage image{};        // one index (or grey value) per pixel
    std::uint8_t color_type = 0;          // 0 = greyscale, 3 = palette
    std::uint8_t bit_depth = 0;           // 1, 2, 4 or 8
    std::vector<formats::Rgb> palette{};  // PLTE entries (colour type 3), at most 256
    std::vector<std::uint8_t> alpha{};    // tRNS entries (colour type 3): alpha per palette index, may be shorter
};
// NOLINTEND(readability-redundant-member-init)

// Throws formats::FormatError naming `what`, the chunk and the values: not a PNG, CRC mismatch, an unsupported colour
// type, bit depth or interlace method, a side above kMaxPngSide, damaged image data.
[[nodiscard]] DecodedPng decode_png(std::span<const std::uint8_t> bytes, const std::string& what);

}  // namespace oa4::content
