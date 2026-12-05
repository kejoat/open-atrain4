#pragma once
// The map layers the transport simulation reads and changes (docs/spec/formats/maps.md, saves.md 8): MB, MR, MH, MA,
// the catalogues DB/DR and their usage counts DC, plus the city-block inputs of passenger demand (transport.md 5.1,
// city-and-market.md 1.9). The sim module has no file I/O: callers fill the vectors from a map or save folder.
// Coordinates are never rotated here (the 180 degree view is a UI matter).

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "oa4/sim/transport/tables.hpp"

namespace oa4::sim::transport {

inline constexpr int kMapSize = 128;
inline constexpr std::size_t kMapCells = 128U * 128U;
inline constexpr std::size_t kCellTypes = 512;
inline constexpr std::size_t kTrackEntries = 1024;
inline constexpr int kDbLevels = 16;
inline constexpr int kDrLevels = 12;
inline constexpr std::uint8_t kNoSprite = 0xFF;

struct MapLayers {
    std::vector<std::uint8_t> mb = std::vector<std::uint8_t>(kMapCells, 0);    // cell type low byte
    std::vector<std::uint16_t> mr = std::vector<std::uint16_t>(kMapCells, 0);  // track entry, type bits, landclass
    std::vector<std::uint8_t> mh = std::vector<std::uint8_t>(kMapCells, 12);   // corner height, y*128+x
    std::vector<std::uint8_t> ma = std::vector<std::uint8_t>(kMapCells, 0);    // building growth state
    std::vector<std::uint8_t> db = std::vector<std::uint8_t>(kCellTypes * kDbLevels, kNoSprite);
    std::vector<std::uint8_t> dr = std::vector<std::uint8_t>(kTrackEntries * kDrLevels, kNoSprite);
    std::vector<std::uint16_t> dc = std::vector<std::uint16_t>(kCellTypes + kTrackEntries, 0);

    // Fills the layers from the raw file bytes (sizes as saves.md 1; MR and DC little-endian). Returns false and
    // logs which file is wrong if a size does not match.
    bool load_raw(std::span<const std::uint8_t> mb_file, std::span<const std::uint8_t> mr_file,
                  std::span<const std::uint8_t> mh_file, std::span<const std::uint8_t> ma_file,
                  std::span<const std::uint8_t> db_file, std::span<const std::uint8_t> dr_file,
                  std::span<const std::uint8_t> dc_file);
    // Recomputes DC from MB/MR (every cell counted once per cell type and once per track entry).
    void recount();

    [[nodiscard]] static bool inside(int x, int y) noexcept { return x >= 0 && x < kMapSize && y >= 0 && y < kMapSize; }
    [[nodiscard]] static std::size_t index(int x, int y) noexcept {
        return static_cast<std::size_t>(y) * kMapSize + static_cast<std::size_t>(x);
    }

    [[nodiscard]] std::uint16_t cell_type(int x, int y) const;
    [[nodiscard]] std::uint16_t track_entry(int x, int y) const {
        return static_cast<std::uint16_t>(mr[index(x, y)] & 0x3FFU);
    }
    // DR sprite of the cell at `level`; kNoSprite above level 11, below 0 or outside the map.
    [[nodiscard]] std::uint8_t track_sprite(int x, int y, int level) const;
    // DB sprite of the cell type at `level`; kNoSprite outside the map or the level range.
    [[nodiscard]] std::uint8_t cell_sprite(int x, int y, int level) const;
    [[nodiscard]] std::uint8_t height_raw(int x, int y) const { return mh[index(x, y)]; }
    [[nodiscard]] int height_flags(int x, int y) const { return height_raw(x, y) >> 6U; }  // MH bits 6-7
    [[nodiscard]] int landclass(int x, int y) const { return (mr[index(x, y)] >> 10U) & 3U; }
    // Lowest corner level L0 (maps.md "Corner heights", coordinates clamped).
    [[nodiscard]] int ground_level(int x, int y) const;
    [[nodiscard]] int max_corner(int x, int y) const;  // highest corner in quarter levels

    // The track setter set_piece (1f6e:037e, transport.md 3.6a): changes the sprite at one level of a cell's track
    // entry through the catalogue - reuse an entry with the same 12 sprites, else take the lowest free one (count 0,
    // never entry 0) - and keeps DC; a released row whose count drops below 1 is filled with 0xFE. Returns false
    // (nothing changed) outside the map/levels or when the catalogue is full.
    bool set_track_sprite(int x, int y, int level, std::uint8_t sprite);
    // The cell-type setter (1f6e:00aa, city-and-market.md 1.12) on DB / MB / MR bits 12-13: the changed list is looked
    // up among entry 0 and the used entries (also when the sprite is unchanged), else the first free entry >= 1 is
    // taken; the old type is released (below 1: its first 12 sprites become 0xFF) before the new one is counted.
    bool set_cell_sprite(int x, int y, int level, std::uint8_t sprite);
    // Number of used cell types 1..511 (DC count != 0), the input of the catalogue test 2142:135e (3.8.4).
    [[nodiscard]] unsigned used_cell_types() const;
};

// City-block inputs of passenger demand: 6a1a:4818 (c1 << 4 | c0), 6a1a:4A18 (c3 << 4 | c2), 6a1a:4918 (c5 << 4 |
// c4) and the city size class DS:0x1674. Owned by the city model (oa4/sim/city/growth.hpp).
struct CityInputs {
    std::array<std::uint8_t, 256> a{};
    std::array<std::uint8_t, 256> b{};
    std::array<std::uint8_t, 256> c{};
    std::uint16_t size_class = 0;
};

// Block nibbles and size class of the load-time rebuild (city-and-market.md 1.9, sums from 0), implemented by the
// city module (city::block_sums); the full rebuild with the city statistics is city::rebuild_on_load.
[[nodiscard]] CityInputs rebuild_city_blocks(const MapLayers& map, const Tables& tables);

}  // namespace oa4::sim::transport
