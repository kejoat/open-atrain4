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
inline constexpr std::size_t kCellTypes = 512;  // DB.DAT rows (the original's catalogue)
// Unlimited catalogue (tweak.unlimited_catalogue, M9.16): DB rows incl. row 0 at most. A map has 16,384 cells, so it
// can never need more than 16,385 rows; the cap only bounds the high type byte (mx < 64).
inline constexpr std::size_t kMaxCellTypes = 32768;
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

    // Remake-only unlimited catalogue (M9.16, docs/spec/formats/saves.md 13). Off (vanilla): DB has exactly 512 rows,
    // mx is all 0 and dcx is empty, so nothing below changes the original's behaviour. On: the cell-type setter appends
    // DB rows when no row below the end is free; a cell's type is MB + MR bit 12 (bits 0..8) + mx << 9 (MR bit 13 stays
    // clear) and the usage counts of rows >= 512 live in dcx. The 2142:135e "catalogue nearly full" tests are off.
    bool unlimited_catalogue = false;
    std::vector<std::uint8_t> mx = std::vector<std::uint8_t>(kMapCells, 0);  // cell type >> 9, y*128+x
    std::vector<std::uint16_t> dcx;                                          // DC of DB rows 512..

    // Remake-only piece layer (tweak.free_building_placement, issue #195, core/piece_layer.hpp, saves.md 15): one
    // core::pieces::Entry per cell (y*128+x) for the cells of class-0 buildings placed off the original's grid. Empty =
    // no entry anywhere (every map in the original's format), so vanilla never allocates or reads it. set_cell_sprite
    // drops a cell's entry when the sprite at the entry's level changes, so a removed or replaced building never
    // leaves one behind; load_raw clears the layer (the sidecar's "piece_layer" is read after it).
    std::vector<std::uint16_t> pieces;
    // The cell's entry (0 = none, also outside the map).
    [[nodiscard]] std::uint16_t piece_entry(int x, int y) const noexcept;
    // The cell's entry if it belongs to `level`, else 0.
    [[nodiscard]] std::uint16_t piece_entry(int x, int y, int level) const noexcept;
    // Sets (0: clears) a cell's entry; allocates the layer on the first entry, frees it with the last. False outside
    // the map.
    bool set_piece_entry(int x, int y, std::uint16_t entry);
    // True when at least one cell has an entry (the save then needs the sidecar's "piece_layer"; the switch is locked).
    [[nodiscard]] bool has_piece_entries() const noexcept { return !pieces.empty(); }
    // The layer as bytes (the editor's undo image): empty without entries, else 16,384 u16 LE.
    [[nodiscard]] std::vector<std::uint8_t> piece_bytes() const;
    // Reads piece_bytes() back; false (layer cleared, logged) for a blob of another size.
    bool load_piece_bytes(std::span<const std::uint8_t> blob);

    // Fills the layers from the raw file bytes (sizes as saves.md 1; MR and DC little-endian). Returns false and
    // logs which file is wrong if a size does not match.
    bool load_raw(std::span<const std::uint8_t> mb_file, std::span<const std::uint8_t> mr_file,
                  std::span<const std::uint8_t> mh_file, std::span<const std::uint8_t> ma_file,
                  std::span<const std::uint8_t> db_file, std::span<const std::uint8_t> dr_file,
                  std::span<const std::uint8_t> dc_file);
    // Recomputes DC (and dcx) from MB/MR/mx (every cell counted once per cell type and once per track entry).
    void recount();

    // --- the catalogue beyond the original's 512 rows (all of these are trivial in vanilla) ---
    [[nodiscard]] std::size_t cell_types() const noexcept { return db.size() / kDbLevels; }  // DB rows incl. row 0
    [[nodiscard]] std::uint16_t type_count(std::size_t type) const;                          // DC of a DB row
    // True when the map needs the remake-only extension: more DB rows than DB.DAT holds (rows >= 512).
    [[nodiscard]] bool extended() const noexcept { return cell_types() > kCellTypes || !dcx.empty(); }
    // Points the cell at DB row `type` (MB, MR bits 12-13, mx); counts are the caller's.
    void store_cell_type(int x, int y, std::size_t type);
    // Moves the used rows >= 512 into free rows below 512 (lowest first) and drops the rows >= 512 that are then free.
    // Returns true when the catalogue fits DB.DAT afterwards (extended() is false). Cells keep their stacks.
    bool compact_catalogue();
    // Back to the original's 512 rows: mx = 0, dcx empty, DB cut to 512 rows (load_raw does this).
    void reset_extension();
    // The extension as bytes (the editor's undo image): empty when !extended(), else "OA4X", u32 rows, mx[16384],
    // DB rows 512.. (16 bytes each) and dcx (u16 LE each). load_extension() reads it back (false + log on a bad blob;
    // an empty blob resets the extension).
    [[nodiscard]] std::vector<std::uint8_t> extension_bytes() const;
    bool load_extension(std::span<const std::uint8_t> blob);
    // Drops free rows >= 512 at the end of DB (the setters keep the last row in use).
    void trim_rows();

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
    // Number of used cell types >= 1 (DC count != 0), the input of the catalogue test 2142:135e (3.8.4).
    [[nodiscard]] unsigned used_cell_types() const;
    // 2142:135e (w x h cells about to change): used cell types + w x h > 511. Never true with the unlimited catalogue.
    [[nodiscard]] bool catalogue_nearly_full(int w, int h) const;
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
