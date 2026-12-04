#include "oa4/world/sprite_resolver.hpp"

#include <sstream>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::world {
namespace {

using oa4::formats::FormatError;

template <class... Parts>
[[noreturn]] void fail(const Parts&... parts) {
    std::ostringstream os;
    (os << ... << parts);
    throw FormatError(os.str());
}

constexpr std::uint16_t kScatterIdFirst = 0x30;  // ids 0x30..0x32: scatter kind 0x1E, no table entry
constexpr std::uint16_t kScatterIdLast = 0x32;
constexpr int kScatterKindGround = 0x1E;
constexpr int kScatterKindBase = 0xB2;  // mode-1 ids: kind = id - 0xB2

int footprint_width(std::uint8_t b) noexcept {
    const int w = b & 15;
    return w == 15 ? 16 : w;
}
int footprint_height(std::uint8_t b) noexcept {
    const int h = b >> 4;
    return h == 15 ? 16 : h;
}

}  // namespace

SpriteResolver::SpriteResolver(GameTables tables, std::vector<std::uint8_t> tv)
    : tables_(std::move(tables)), tv_(std::move(tv)) {
    if (!tv_.empty() && tv_.size() != kTotalSpriteIds) {
        fail("TV.DAT must be ", kTotalSpriteIds, " bytes, found ", tv_.size());
    }
    std::size_t sum = 0;
    for (std::size_t k = 0; k < kBuildingIdCount; ++k) {
        piece_start_[k] = sum;
        const std::size_t w = static_cast<std::size_t>(footprint_width(tables_.footprints[k]));
        const std::size_t h = static_cast<std::size_t>(footprint_height(tables_.footprints[k]));
        sum += w * h;
        if (tables_.modes[k] > static_cast<std::uint16_t>(VariantMode::building)) {
            fail("variant mode of id ", kBuildingFirstId + k, " is ", tables_.modes[k], ", expected 0..2");
        }
        if (tables_.modes[k] == static_cast<std::uint16_t>(VariantMode::building)) {
            if (w == 0 || h == 0) {
                fail("building id ", kBuildingFirstId + k, " has footprint byte ",
                     static_cast<int>(tables_.footprints[k]), " (width ", w, ", height ", h, ")");
            }
            if (sum > tables_.pieces.size()) {
                fail("building id ", kBuildingFirstId + k, " needs piece words up to ", sum, " but the table has ",
                     tables_.pieces.size());
            }
        }
    }
}

int SpriteResolver::scatter_hash(int x, int y) noexcept {
    // C semantics: int division truncates toward zero (the operands are not negative for map cells).
    return ((y & 3) + 1) * x / 3 + (18 * y + (y & x)) / 7;
}

std::uint16_t SpriteResolver::scatter(int kind, int x, int y, std::uint16_t mr) noexcept {
    const int h = scatter_hash(x, y);
    switch (kind) {
        case 1:
            return static_cast<std::uint16_t>(0x18C + h % 4);
        case 6: {
            const int v = mr >> 14;
            return static_cast<std::uint16_t>(v != 3 ? 0x198 + v : 0x19B + h % 3);
        }
        case 10:
            return static_cast<std::uint16_t>(0x1B0 + h % 5);
        case 11:
            return static_cast<std::uint16_t>(0x1A6 + 8 * ((h % 4) / 2) + h % 2);
        case kScatterKindGround:
            return static_cast<std::uint16_t>(0x30 + h % 3);
        default:
            return 0;  // not a kind of the spec; variant() keeps the id
    }
}

std::uint16_t SpriteResolver::building_piece(std::size_t k, int x, int y, int level) const {
    const int w = footprint_width(tables_.footprints[k]);
    const int h = footprint_height(tables_.footprints[k]);
    const int yy = y - 2 * level;
    int p = x + yy - yy / 2;  // C division: truncation toward zero
    int q = yy - p;
    p = (p + 1000 * w) % w;
    q = (q + 1000 * h) % h;
    const std::size_t at = piece_start_[k] + static_cast<std::size_t>(w * q + p);
    if (p < 0 || q < 0 || at >= tables_.pieces.size()) {
        fail("building id ", kBuildingFirstId + k, " at (", x, ", ", y, ") level ", level, ": piece index ", at, " (p ",
             p, ", q ", q, ") outside the table of ", tables_.pieces.size(), " words");
    }
    return tables_.pieces[at];
}

std::uint16_t SpriteResolver::variant(std::uint16_t id, int x, int y, int level, std::uint16_t mr) const {
    if (id >= kScatterIdFirst && id <= kScatterIdLast) {
        return scatter(kScatterKindGround, x, y, mr);
    }
    if (id < kBuildingFirstId || id >= kBuildingFirstId + kBuildingIdCount) {
        return id;
    }
    const std::size_t k = id - kBuildingFirstId;
    switch (static_cast<VariantMode>(tables_.modes[k])) {
        case VariantMode::scatter: {
            const std::uint16_t v = scatter(id - kScatterKindBase, x, y, mr);
            if (v == 0) {
                OA4_LOG_WARN("world", "scatter id {:#x} has kind {}, which the spec does not define; kept", id,
                             id - kScatterKindBase);
                return id;
            }
            return v;
        }
        case VariantMode::building:
            return building_piece(k, x, y, level);
        case VariantMode::keep:
        default:
            return id;
    }
}

ResolvedSprite SpriteResolver::mirror(std::uint16_t id) const {
    if (tv_.empty() || id >= kTotalSpriteIds || tv_[id] == kNoMirror) {
        return {id, false};
    }
    return {static_cast<std::uint16_t>((id / 64) * 64 + tv_[id]), true};
}

ResolvedSprite SpriteResolver::resolve(std::uint16_t id, int x, int y, int level, std::uint16_t mr) const {
    return mirror(variant(id, x, y, level, mr));
}

}  // namespace oa4::world
