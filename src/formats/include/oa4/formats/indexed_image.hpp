#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "oa4/formats/byte_source.hpp"

namespace oa4::formats {

// 8-bit palette-indexed picture, row-major, no padding.
struct IndexedImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels;  // width * height
};

// A `.256` file: 32-byte header + raw pixels.
struct Image256 {
    static constexpr std::size_t kHeaderSize = 32;
    std::string name;                                    // header bytes 0x00..0x0B ("NAME    .256"), as stored
    std::uint16_t flags = 0;                             // at 0x18; seen: 1, 0x10 (meaning not known)
    std::array<std::uint8_t, kHeaderSize> raw_header{};  // whole header, including bytes we do not interpret
    IndexedImage image;
    std::uint64_t trailing_bytes = 0;  // bytes after the pixel data (logged as a warning)
};

// Throws FormatError (file name, expected and actual size) if the file is shorter than its header claims.
[[nodiscard]] Image256 read_256(const ByteSource& source);

}  // namespace oa4::formats
