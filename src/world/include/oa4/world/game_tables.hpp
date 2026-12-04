#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace oa4::world {

// Tables of the sprite variant rules (docs/spec/formats/maps.md, "Variants") that the original keeps in its EXE.
// They are never stored in this repository: exe_tables.hpp fills them from the user's own _.EXE at run time, tests
// use synthetic values.
inline constexpr std::size_t kBuildingFirstId = 0xA8;  // ids 0xA8..0xBF are the variant ids with a table entry
inline constexpr std::size_t kBuildingIdCount = 24;

enum class VariantMode : std::uint16_t {
    keep = 0,      // draw the id unchanged
    scatter = 1,   // pseudo-random look per position
    building = 2,  // piece of a multi-cell building
};

struct GameTables {
    // Mode of id kBuildingFirstId + k (the original's word table is indexed by id; only these 24 entries matter).
    std::array<std::uint16_t, kBuildingIdCount> modes{};
    // Footprint byte of building k: low nibble = width, high nibble = height, 15 means 16 (a 0 nibble stays 0).
    std::array<std::uint8_t, kBuildingIdCount> footprints{};
    // Sprite ids of all pieces, building after building, each row by row (width x height words).
    std::vector<std::uint16_t> pieces{};
};

}  // namespace oa4::world
