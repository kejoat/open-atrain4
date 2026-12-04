#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/indexed_image.hpp"

namespace oa4::formats {

// Map sprites (docs/spec/formats/sprites.md): `TILE.DAT` is the directory, `T01.X32`..`T08.X32` hold the pixels.
inline constexpr std::size_t kSpriteCount = 512;
inline constexpr std::size_t kSpritesPerSheet = 64;
inline constexpr std::uint32_t kSpriteWidth = 32;

struct SpriteEntry {
    std::uint32_t offset = 0;    // byte offset of the first row inside the sheet
    std::uint16_t y_offset = 0;  // rows added to the screen y when drawing
    std::uint16_t height = 0;    // rows; 0 = empty sprite
};

class TileDirectory {
public:
    static constexpr std::size_t kFileSize = 4096;
    explicit TileDirectory(std::vector<SpriteEntry> entries) : entries_(std::move(entries)) {}
    // Throws FormatError for an id >= kSpriteCount.
    [[nodiscard]] const SpriteEntry& entry(std::size_t id) const;
    [[nodiscard]] static std::size_t sheet_of(std::size_t id) noexcept { return id / kSpritesPerSheet; }
    [[nodiscard]] std::size_t non_empty_count() const noexcept;

private:
    std::vector<SpriteEntry> entries_;
};

// Exactly 4096 bytes: 512 x u32 offset, 512 x u16 y offset, 512 x u16 height. Throws FormatError otherwise.
[[nodiscard]] TileDirectory read_tile_dat(const ByteSource& source);

struct Sprite {
    IndexedImage image;  // width 32 (16 after shrink_half), height from the directory
    std::uint16_t y_offset = 0;
};

// One sheet file: raw pixels, 32 per row, no header.
class SpriteSheet {
public:
    // `sheet_index` 0..7 for T01..T08. Throws FormatError unless the size is a multiple of 32 and non-zero.
    SpriteSheet(std::size_t sheet_index, const ByteSource& source);
    [[nodiscard]] std::size_t sheet_index() const noexcept { return sheet_index_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] std::uint64_t size() const noexcept { return pixels_.size(); }
    // Sprite `id` (512 numbers; the sheet must be the one holding it: id div 64 == sheet_index). Throws FormatError
    // with id, offset, height and file size when the sprite does not lie inside the file. Height 0 gives an image
    // 32 x 0.
    [[nodiscard]] Sprite sprite(const TileDirectory& directory, std::size_t id) const;

private:
    std::size_t sheet_index_;
    std::string name_;
    std::vector<std::uint8_t> pixels_;
};

// Half-size sprite for the zoomed-out map (rules in sprites.md, applied literally):
//  - height = height div 2, y offset = (y_offset + 1) div 2, width 16;
//  - result row k is source row 2k + 1 (2k when bit 0 of `parity` is set);
//  - a source row whose number is a multiple of 4 takes the pixels at x = 0, 2, .., 30;
//  - any other row takes, per pair (x, x+1), the right pixel if its index is one of kHalfSizeKeepIndices, else the
//    left one.
[[nodiscard]] Sprite shrink_half(const Sprite& sprite, unsigned parity);
inline constexpr std::array<std::uint8_t, 10> kHalfSizeKeepIndices{0x2E, 0x2F, 0x3E, 0x3F, 0x4E,
                                                                   0x4F, 0x5E, 0x5F, 0xE6, 0xE7};

}  // namespace oa4::formats
