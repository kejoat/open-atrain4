#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "oa4/world/sprite_resolver.hpp"

namespace oa4::world {

// A map or save folder (docs/spec/formats/maps.md): the raw bytes of the layer files, with sizes validated.
inline constexpr int kMapSize = 128;  // cells per side
inline constexpr std::size_t kMapCells = 128 * 128;
inline constexpr int kDbLevels = 16;  // DB.DAT: 512 cell types x 16 levels
inline constexpr int kDrLevels = 12;  // DR.DAT: 1024 track entries x 12 levels
inline constexpr std::uint8_t kNoSprite = 0xFF;
inline constexpr std::uint8_t kUndergroundSoil = 0x36;  // not drawn in the normal view

struct MapFiles {
    std::vector<std::uint8_t> mb, mr, mh, ma, db, dr, dc, av;
};

// Where a sprite of a cell comes from.
enum class SpriteSource : std::uint8_t { cell_type, track };

struct CellSprite {
    int level = 0;
    std::uint8_t id = 0;  // as stored in DB.DAT / DR.DAT
    SpriteSource source = SpriteSource::cell_type;
    bool operator==(const CellSprite&) const = default;
};

struct ResolvedCellSprite {
    int level = 0;
    SpriteSource source = SpriteSource::cell_type;
    std::uint8_t stored_id = 0;  // id in the catalogue
    ResolvedSprite sprite;       // what is drawn
    bool operator==(const ResolvedCellSprite&) const = default;
};

struct MapInfo {       // AV.DAT header fields (original/README.md)
    std::string name;  // 16 bytes at 0x20, trailing spaces/NULs removed (the game draws 'g' as O-umlaut)
    std::uint16_t year = 0, month = 0, day = 0, hour = 0;
};

class MapData {
public:
    // Reads MB, MR, MH, MA, DB, DR, DC and AV (.DAT) from `folder`. Throws formats::FormatError naming the file, the
    // expected and the actual size for a missing or wrongly sized file.
    [[nodiscard]] static MapData load(const std::filesystem::path& folder);
    // Same checks on bytes already in memory; `origin` names the folder in messages.
    [[nodiscard]] static MapData from_files(MapFiles files, const std::string& origin);

    [[nodiscard]] const MapFiles& files() const noexcept { return files_; }

    // 180 degree view rotation: every accessor below mirrors (x, y) to (127 - x, 127 - y).
    void set_rotated(bool rotated) noexcept { rotated_ = rotated; }
    [[nodiscard]] bool rotated() const noexcept { return rotated_; }

    // All accessors throw formats::FormatError for x or y outside 0..127.
    [[nodiscard]] std::uint16_t mr_word(int x, int y) const;    // MR.DAT word of the cell
    [[nodiscard]] std::uint16_t cell_type(int x, int y) const;  // 0..1023 as composed by the game (MB + MR bits 12-13)
    [[nodiscard]] std::uint16_t track_entry(int x, int y) const;  // MR bits 0-9: index into DR.DAT
    [[nodiscard]] std::uint8_t height_raw(int x, int y) const;    // MH.DAT value (stored transposed)
    [[nodiscard]] int height_level(int x, int y) const { return (height_raw(x, y) >> 2) & 15; }
    [[nodiscard]] int height_quarter(int x, int y) const { return height_raw(x, y) & 3; }
    [[nodiscard]] int height_flags(int x, int y) const { return height_raw(x, y) >> 6; }  // meaning open
    [[nodiscard]] std::uint8_t ma_raw(int x, int y) const;                                // MA.DAT byte, meaning open

    // Catalogue lookups: sprite id at a level, kNoSprite = nothing. `type` 0..511 (see spec: 512 cell types in DB),
    // `entry` 0..1023. Throw for indices out of range.
    [[nodiscard]] std::uint8_t db_sprite(std::size_t type, int level) const;
    [[nodiscard]] std::uint8_t dr_sprite(std::size_t entry, int level) const;

    // Sprites of one cell, level 0 upwards; at one level the cell-type sprite comes before the track sprite. 0xFF is
    // skipped; with `hide_underground` also 0x36 (soil, not drawn in the normal view).
    [[nodiscard]] std::vector<CellSprite> sprites_at(int x, int y, bool hide_underground = true) const;
    // sprites_at() with the variant and mirror rules applied (the resolver gets (x, y) as passed here).
    [[nodiscard]] std::vector<ResolvedCellSprite> resolved_sprites_at(int x, int y, const SpriteResolver& resolver,
                                                                      bool hide_underground = true) const;

    [[nodiscard]] MapInfo info() const;
    // Number of cells per cell type (0..1023).
    [[nodiscard]] std::vector<std::size_t> type_histogram() const;

private:
    explicit MapData(MapFiles files) : files_(std::move(files)) {}
    [[nodiscard]] std::size_t index(int x, int y) const;  // y*128+x after rotation

    MapFiles files_;
    bool rotated_ = false;
};

}  // namespace oa4::world
