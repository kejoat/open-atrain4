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

inline constexpr std::size_t kVehicleSlots = 52;  // AT.DAT: 52 records of 64 bytes
inline constexpr std::size_t kVehicleRecordSize = 64;
inline constexpr std::size_t kVehicleCarsMax = 5;  // car positions per record

struct MapFiles {
    std::vector<std::uint8_t> mb, mr, mh, ma, db, dr, dc, av;
    std::vector<std::uint8_t> at;  // AT.DAT (vehicles); optional: empty = no vehicles
    // Remake-only unlimited catalogue (saves.md 13): with `mx` (16,384 bytes, cell type >> 9 per cell) DB may hold
    // more than 512 rows (whole rows of 16). Empty = the original's catalogue.
    std::vector<std::uint8_t> mx;
    // Remake-only piece layer of freely placed buildings (issue #195, saves.md 15, core/piece_layer.hpp): one entry
    // per cell (y*128+x, map coordinates), empty = none (every map in the original's format).
    std::vector<std::uint16_t> pieces;
    // Remake-only vehicle records after AT's 52 (the buses 21..30 of tweak.more_buses, issue #377): whole 64-byte
    // records, drawn as slots 52, 53, ...; empty = none.
    std::vector<std::uint8_t> at_extra;
};

// Corner heights of a cell in quarter levels (MH & 0x3F of the four corner cells, maps.md "Heights").
struct CornerHeights {
    std::array<int, 4> c{};  // top, left, right, bottom
    [[nodiscard]] int min() const noexcept;
    [[nodiscard]] int max() const noexcept;
    [[nodiscard]] int lowest_level() const noexcept { return min() / 4; }
    bool operator==(const CornerHeights&) const = default;
};
inline constexpr std::size_t kCornerTop = 0;
inline constexpr std::size_t kCornerLeft = 1;
inline constexpr std::size_t kCornerRight = 2;
inline constexpr std::size_t kCornerBottom = 3;

// One car of an active vehicle record (maps.md "Vehicles"): where it stands and which sprite it shows.
struct VehicleCar {
    int x = 0;
    int y = 0;
    int level = 0;
    std::uint16_t sprite = 0;  // 0x140..0x19F
    std::uint8_t model = 0;    // record byte 1 (selects the colour code)
    int slot = 0;              // record number 0..51 (52.. = MapFiles::at_extra, #377)
    bool operator==(const VehicleCar&) const = default;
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
    // Reads MB, MR, MH, MA, DB, DR, DC and AV (.DAT) from `folder`, and AT.DAT if present. Throws formats::FormatError
    // naming the file, the expected and the actual size for a missing or wrongly sized file.
    [[nodiscard]] static MapData load(const std::filesystem::path& folder);
    // Same checks on bytes already in memory; `origin` names the folder in messages.
    [[nodiscard]] static MapData from_files(MapFiles files, const std::string& origin);

    [[nodiscard]] const MapFiles& files() const noexcept { return files_; }

    // 180 degree view rotation: every accessor below mirrors (x, y) to (127 - x, 127 - y).
    void set_rotated(bool rotated) noexcept { rotated_ = rotated; }
    [[nodiscard]] bool rotated() const noexcept { return rotated_; }

    // All accessors throw formats::FormatError for x or y outside 0..127.
    [[nodiscard]] std::uint16_t mr_word(int x, int y) const;  // MR.DAT word of the cell
    // 0..1023 as composed by the game (MB + MR bits 12-13), plus mx << 9 with the unlimited catalogue.
    [[nodiscard]] std::uint16_t cell_type(int x, int y) const;
    [[nodiscard]] std::size_t cell_types() const noexcept { return files_.db.size() / kDbLevels; }  // DB rows
    [[nodiscard]] std::uint16_t track_entry(int x, int y) const;  // MR bits 0-9: index into DR.DAT
    [[nodiscard]] std::uint8_t height_raw(int x, int y) const;    // MH.DAT value
    [[nodiscard]] int height_level(int x, int y) const { return (height_raw(x, y) >> 2) & 15; }
    [[nodiscard]] int height_quarter(int x, int y) const { return height_raw(x, y) & 3; }
    // Bits 6-7: water/animation phase of the special sprites (maps.md), other uses open.
    [[nodiscard]] int height_flags(int x, int y) const { return height_raw(x, y) >> 6; }
    [[nodiscard]] std::uint8_t ma_raw(int x, int y) const;  // MA.DAT byte: tower storeys and roof (saves.md 9)
    // The four corner heights; neighbour coordinates are clamped to 0..127 (x and y themselves must be inside).
    [[nodiscard]] CornerHeights corners(int x, int y) const;
    // Cars of the active AT.DAT records (bit 0 of byte 0 set), in record order; empty without AT.DAT. Cars whose
    // sprite byte lies outside 0x140..0x19F are left out.
    [[nodiscard]] std::vector<VehicleCar> vehicle_cars() const;

    // Catalogue lookups: sprite id at a level, kNoSprite = nothing. `type` < cell_types() (512 cell types in DB.DAT),
    // `entry` 0..1023. Throw for indices out of range.
    [[nodiscard]] std::uint8_t db_sprite(std::size_t type, int level) const;
    [[nodiscard]] std::uint8_t dr_sprite(std::size_t entry, int level) const;

    // Sprites of one cell, level 0 upwards; at one level the cell-type sprite comes before the track sprite. 0xFF is
    // skipped; with `hide_underground` also 0x36 (soil, not drawn in the normal view).
    [[nodiscard]] std::vector<CellSprite> sprites_at(int x, int y, bool hide_underground = true) const;
    // The cell whose position rule gives the piece of a multi-cell building's sprite at (x, y, level): (x, y) itself
    // unless the piece layer has an entry for that cell and level (a freely placed building, #195), then the cell
    // moved back by the entry's shift. Coordinates as the accessors take them (mirrored in the rotated view).
    [[nodiscard]] std::pair<int, int> piece_rule_cell(int x, int y, int level) const;
    // sprites_at() with the variant and mirror rules applied (the resolver gets (x, y) as passed here, a cell-type
    // sprite the piece_rule_cell).
    [[nodiscard]] std::vector<ResolvedCellSprite> resolved_sprites_at(int x, int y, const SpriteResolver& resolver,
                                                                      bool hide_underground = true) const;

    [[nodiscard]] MapInfo info() const;
    // Number of cells per cell type (0..1023, or 0..cell_types() - 1 when that is larger).
    [[nodiscard]] std::vector<std::size_t> type_histogram() const;

private:
    explicit MapData(MapFiles files) : files_(std::move(files)) {}
    [[nodiscard]] std::size_t index(int x, int y) const;  // y*128+x after rotation

    MapFiles files_;
    bool rotated_ = false;
};

}  // namespace oa4::world
