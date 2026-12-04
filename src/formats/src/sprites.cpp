#include "oa4/formats/sprites.hpp"

#include <algorithm>

#include "bytes.hpp"
#include "detail.hpp"
#include "oa4/core/log.hpp"

namespace oa4::formats {

const SpriteEntry& TileDirectory::entry(std::size_t id) const {
    if (id >= entries_.size()) {
        detail::fail("sprite id ", id, " is out of range (0..", entries_.size() - 1, ")");
    }
    return entries_[id];
}

std::size_t TileDirectory::non_empty_count() const noexcept {
    return static_cast<std::size_t>(
        std::ranges::count_if(entries_, [](const SpriteEntry& e) { return e.height != 0; }));
}

TileDirectory read_tile_dat(const ByteSource& source) {
    OA4_LOG_SCOPE("read_tile_dat", "file={} size={}", source.name(), source.size());
    if (source.size() != TileDirectory::kFileSize) {
        detail::fail(source.name(), ": TILE.DAT must be ", TileDirectory::kFileSize, " bytes, size is ", source.size());
    }
    const auto bytes = source.read_vector(0, TileDirectory::kFileSize);
    const std::span<const std::uint8_t> b(bytes);
    std::vector<SpriteEntry> entries(kSpriteCount);
    for (std::size_t i = 0; i < kSpriteCount; ++i) {
        entries[i].offset = static_cast<std::uint32_t>(detail::le16(b, i * 4)) |
                            (static_cast<std::uint32_t>(detail::le16(b, i * 4 + 2)) << 16U);
        entries[i].y_offset = detail::le16(b, 0x800 + i * 2);
        entries[i].height = detail::le16(b, 0xC00 + i * 2);
    }
    return TileDirectory(std::move(entries));
}

SpriteSheet::SpriteSheet(std::size_t sheet_index, const ByteSource& source)
    : sheet_index_(sheet_index), name_(source.name()) {
    OA4_LOG_SCOPE("SpriteSheet", "file={} sheet={} size={}", source.name(), sheet_index, source.size());
    if (sheet_index >= kSpriteCount / kSpritesPerSheet) {
        detail::fail(name_, ": sheet index ", sheet_index, " is out of range (0..7)");
    }
    if (source.size() == 0 || source.size() % kSpriteWidth != 0) {
        detail::fail(name_, ": a sprite sheet must be a non-zero multiple of ", kSpriteWidth, " bytes, size is ",
                     source.size());
    }
    pixels_ = source.read_vector(0, static_cast<std::size_t>(source.size()));
}

Sprite SpriteSheet::sprite(const TileDirectory& directory, std::size_t id) const {
    const SpriteEntry& e = directory.entry(id);
    if (TileDirectory::sheet_of(id) != sheet_index_) {
        detail::fail(name_, ": sprite ", id, " belongs to sheet ", TileDirectory::sheet_of(id), ", this is sheet ",
                     sheet_index_);
    }
    const std::uint64_t end =
        static_cast<std::uint64_t>(e.offset) + static_cast<std::uint64_t>(e.height) * kSpriteWidth;
    if (end > pixels_.size()) {
        detail::fail(name_, ": sprite ", id, " at offset ", detail::hex(e.offset), " with height ", e.height,
                     " ends at ", detail::hex(end), ", beyond the file size ", pixels_.size());
    }
    Sprite out;
    out.y_offset = e.y_offset;
    out.image.width = kSpriteWidth;
    out.image.height = e.height;
    const auto first = pixels_.begin() + static_cast<std::ptrdiff_t>(e.offset);
    out.image.pixels.assign(first,
                            first + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(e.height) * kSpriteWidth));
    return out;
}

Sprite shrink_half(const Sprite& sprite, unsigned parity) {
    const IndexedImage& src = sprite.image;
    if (src.width != kSpriteWidth || src.pixels.size() != static_cast<std::size_t>(src.width) * src.height) {
        detail::fail("shrink_half needs a ", kSpriteWidth, "-pixel-wide sprite, got ", src.width, "x", src.height,
                     " with ", src.pixels.size(), " pixels");
    }
    const auto keep = [](std::uint8_t index) {
        return std::ranges::find(kHalfSizeKeepIndices, index) != kHalfSizeKeepIndices.end();
    };
    Sprite out;
    out.y_offset = static_cast<std::uint16_t>((sprite.y_offset + 1U) / 2U);
    out.image.width = kSpriteWidth / 2;
    out.image.height = src.height / 2;
    out.image.pixels.resize(static_cast<std::size_t>(out.image.width) * out.image.height);
    for (std::uint32_t k = 0; k < out.image.height; ++k) {
        const std::uint32_t row = 2 * k + ((parity & 1U) != 0 ? 0U : 1U);
        const std::uint8_t* s = src.pixels.data() + static_cast<std::size_t>(row) * kSpriteWidth;
        std::uint8_t* d = out.image.pixels.data() + static_cast<std::size_t>(k) * out.image.width;
        for (std::uint32_t x = 0; x < out.image.width; ++x) {
            if (row % 4 == 0) {
                d[x] = s[2 * x];
            } else {
                d[x] = keep(s[2 * x + 1]) ? s[2 * x + 1] : s[2 * x];
            }
        }
    }
    return out;
}

}  // namespace oa4::formats
