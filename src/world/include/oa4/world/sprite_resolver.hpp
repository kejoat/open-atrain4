#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "oa4/world/game_tables.hpp"

namespace oa4::world {

inline constexpr std::size_t kTotalSpriteIds = 512;  // sprite ids 0..511 (TILE.DAT / TV.DAT size)
inline constexpr std::uint8_t kNoMirror = 0xFF;      // TV.DAT value: sprite is not mirrored

// What the game really draws for a sprite id found in DB.DAT/DR.DAT.
struct ResolvedSprite {
    std::uint16_t id = 0;   // sprite number to draw (after variant replacement and mirror lookup)
    bool mirrored = false;  // draw left-right mirrored
    bool operator==(const ResolvedSprite&) const = default;
};

// Variant rules of maps.md: scatter (fields, forests), multi-cell buildings, and TV.DAT mirroring.
class SpriteResolver {
public:
    // `tv` = TV.DAT (empty = no mirroring, otherwise exactly kTotalSpriteIds bytes). Throws formats::FormatError for
    // inconsistent tables (mode > 2, a building with a zero footprint side, too few piece words).
    SpriteResolver(GameTables tables, std::vector<std::uint8_t> tv);

    // Variant replacement only: id -> id. (x, y) = cell as the caller addresses it, level = the level of the sprite in
    // DB/DR, mr = the cell's MR.DAT word (bits 14-15 pick the kind-6 look).
    [[nodiscard]] std::uint16_t variant(std::uint16_t id, int x, int y, int level, std::uint16_t mr) const;
    // Mirror lookup only (ids >= 512 are never mirrored).
    [[nodiscard]] ResolvedSprite mirror(std::uint16_t id) const;
    // variant() followed by mirror().
    [[nodiscard]] ResolvedSprite resolve(std::uint16_t id, int x, int y, int level, std::uint16_t mr) const;

    // Pure rule helpers, public for tests.
    [[nodiscard]] static int scatter_hash(int x, int y) noexcept;
    [[nodiscard]] static std::uint16_t scatter(int kind, int x, int y, std::uint16_t mr) noexcept;

private:
    [[nodiscard]] std::uint16_t building_piece(std::size_t k, int x, int y, int level) const;

    GameTables tables_;
    std::vector<std::uint8_t> tv_;
    std::array<std::size_t, kBuildingIdCount> piece_start_{};  // sum of w*h of the buildings before k
};

}  // namespace oa4::world
