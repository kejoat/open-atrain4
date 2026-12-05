#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"

namespace oa4::formats {

// Dependency-free PNG writer. The zlib stream uses stored (uncompressed) deflate blocks: files are large but the
// code is tiny and the output is bit-exact reproducible.
[[nodiscard]] std::uint32_t crc32(std::span<const std::uint8_t> data, std::uint32_t crc = 0) noexcept;
[[nodiscard]] std::uint32_t adler32(std::span<const std::uint8_t> data) noexcept;

// Colour type 3 (palette) with PLTE; throws FormatError if pixels.size() != width * height or the size is 0.
[[nodiscard]] std::vector<std::uint8_t> encode_png_indexed(const IndexedImage& image, const Palette& palette);
// Colour type 0 (greyscale) with bit depth 1: pixel != 0 -> 1 (white). For font sheets of mods (M8.5).
[[nodiscard]] std::vector<std::uint8_t> encode_png_gray1(const IndexedImage& image);
// Colour type 6 (RGBA, 8 bit); `rgba` holds width * height * 4 bytes.
[[nodiscard]] std::vector<std::uint8_t> encode_png_rgba(std::uint32_t width, std::uint32_t height,
                                                        std::span<const std::uint8_t> rgba);
// Expands an indexed picture to RGBA (alpha 255).
[[nodiscard]] std::vector<std::uint8_t> to_rgba(const IndexedImage& image, const Palette& palette);

void write_png_indexed(const std::filesystem::path& path, const IndexedImage& image, const Palette& palette);
void write_png_rgba(const std::filesystem::path& path, std::uint32_t width, std::uint32_t height,
                    std::span<const std::uint8_t> rgba);

// Writes a whole file; throws FormatError when it cannot be created or written.
void write_file(const std::filesystem::path& path, std::span<const std::uint8_t> bytes);

}  // namespace oa4::formats
