#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace oa4::world {

// Tables the original keeps in its EXE (docs/spec/formats/maps.md). They are never stored in this repository:
// exe_tables.hpp fills them from the user's own _.EXE at run time, tests use synthetic values.
inline constexpr std::size_t kBuildingFirstId = 0xA8;  // ids 0xA8..0xBF are the variant ids with a table entry
inline constexpr std::size_t kBuildingIdCount = 24;

enum class VariantMode : std::uint16_t {
    keep = 0,      // draw the id unchanged
    scatter = 1,   // pseudo-random look per position
    building = 2,  // piece of a multi-cell building
};

// Office towers, ids 0x96..0xA7 (maps.md "Office towers").
inline constexpr std::size_t kTowerFirstId = 0x96;
inline constexpr std::size_t kTowerCount = 18;
inline constexpr std::size_t kTowerStoreys = 8;

struct TowerEntry {
    std::uint8_t variant = 0;                          // byte 0 (7 for k = 5 lowers the roof)
    std::array<std::uint8_t, kTowerStoreys> storey{};  // storey i uses sprite 0x100 + storey[i]
};

// Tables of the map view (maps.md "Per-cell procedure", "Terrain", "Special ids", "Office towers").
struct ViewTables {
    std::array<std::int8_t, 256> track_kind{};  // DS:0x1D32: signed kind per track sprite id
    // DS:0x3374 + k for every signed byte k (the original indexes it with the signed kind; entry k at [k + 128]).
    std::array<std::uint8_t, 256> kind_continues{};
    std::array<std::uint16_t, 14> terrain_ids{};   // DS:0x3382: ids that keep their terrain on flat cells
    std::array<std::uint16_t, 32> water_rows{};    // DS:0x3094 + 2 * (4 id + f) for ids 0x70..0x77: [4 (id - 0x70) + f]
    std::array<TowerEntry, kTowerCount> towers{};  // DS:0x01FE, 9 bytes each
    std::array<std::uint16_t, kTowerCount> roof_growing{};  // DS:0x3328
    std::array<std::uint16_t, kTowerCount> roof_done{};     // DS:0x334C
    std::array<std::uint16_t, 25> slope_shape{};            // DS:0x4524 (S): mask number 0..8 by [d_side * 5 + d_top]
    std::array<std::int16_t, 9> shape_y{};                  // DS:0x44DC: y offset per mask number
    std::array<std::int16_t, 9> shape_height{};             // DS:0x441E: surface rows per mask number
    std::array<std::int16_t, 5> wall_left{};                // DS:0x444C
    std::array<std::int16_t, 5> wall_right{};               // DS:0x4456
    std::array<std::int16_t, 5> wall_bottom{};              // DS:0x4460
    std::array<std::uint16_t, 68> slope_colours{};          // DS:0x4556: 4 shade rows x 17
    std::array<std::int16_t, 81> slope_colour_index{};      // DS:0x462E + 2 i for i = -40..40: entry i at [i + 40]
    // Vehicle recolouring (maps.md "Vehicle recolouring"): colour code per model, then 12 classes x 4 replacements.
    std::array<std::uint8_t, 54> car_colour{};     // DS:0x42 + model
    std::array<std::uint8_t, 48> recolour_low{};   // DS:0x4680 + 4 class + (v - 0x10)
    std::array<std::uint8_t, 48> recolour_high{};  // DS:0x46B0 + 4 class + (v - 0xEC)
    std::uint16_t season_shift = 0;                // DS:0x0EE2 as stored in the EXE: the mesh option (0 or 4)
    // Half-size view (maps.md "Half-size view"): y offset per mask number of the MT.X16 terrain halves.
    std::array<std::int16_t, 9> half_shape_y{};  // DS:0x4500
    // 180 degree view (maps.md "180 degree view"): the four remap tables DS:0x3454..0x3547 as one block. Entry [id] for
    // ids < 0xE0, [id - 0x48] for 0x128..0x133, [id - 0xE4] for 0x1D0..0x1D3, [id - 0xFC] for 0x1EC..0x1EF (the
    // last three add 0x100).
    std::array<std::uint8_t, 0xF4> rotate_remap{};
};

// Satellite map (maps.md "Satellite map"); index 0 of the per-stage arrays is stage 1.
struct SatelliteTables {
    std::array<std::uint8_t, 256> colour{};     // DS:0x499E: sprite id -> palette index, 0 = none
    std::array<std::uint8_t, 3> panel_width{};  // DS:0x489C + s: 48, 96, 160
    std::array<std::uint8_t, 3> thumb_step{};   // DS:0x4898 + s (k): 12, 4, 2
    std::array<std::uint8_t, 3> thumb_left{};   // DS:0x4890 + s (A): 1, 7, 31
    std::array<std::uint8_t, 3> thumb_right{};  // DS:0x4894 + s (B): 3, 7, 31
};

// A copy of DGROUP bytes [ds, ds + bytes.size()) (used for the transport tables, transport.md; the sim module
// interprets them, see oa4/sim/transport/tables.hpp kDsRanges).
struct DgroupWindow {
    std::uint16_t ds = 0;
    std::vector<std::uint8_t> bytes{};
};

struct TransportTables {
    std::vector<DgroupWindow> windows{};
    std::string train_name_template{};    // text at the far pointer DS:0x0306 (empty if it does not look like text)
    std::string station_name_template{};  // DS:0x02FE (transport.md 3.8.4a)
    std::string stop_name_template{};     // DS:0x0302
};

struct GameTables {
    // formats::ExeLayout::id of the build the tables come from ("de-cd", "us-cd", "en-floppy"): selects the edition's
    // money scale and rules (sim::currency_of_layout, issue #274).
    std::string layout_id{"de-cd"};
    // Mode of id kBuildingFirstId + k (the original's word table is indexed by id; only these 24 entries matter).
    std::array<std::uint16_t, kBuildingIdCount> modes{};
    // Footprint byte of building k: low nibble = width, high nibble = height, 15 means 16 (a 0 nibble stays 0).
    std::array<std::uint8_t, kBuildingIdCount> footprints{};
    // Sprite ids of all pieces, building after building, each row by row (width x height words).
    std::vector<std::uint16_t> pieces{};
    ViewTables view{};
    SatelliteTables satellite{};
    TransportTables transport{};
    // DGROUP windows of the city, land, subsidiary, stock-market and news rules (city-and-market.md; the sim module
    // interprets them, see oa4/sim/city/tables.hpp kCityDsRanges).
    std::vector<DgroupWindow> city_windows{};
    // DGROUP windows of the office tool's storey-row pictures (ui.md 2.10, 16.3): the cell bytes of the built-in
    // pictures (DS:0x0215, 9 bytes per entry), the row boxes (DS:0x3E78, 5 x x/y/w/h words) and their shifts
    // (DS:0x3EA0, 15 x p1/p2 words).
    std::vector<DgroupWindow> picture_windows{};
    // DGROUP windows with the message texts the code passes to show_message itself (texts.md "Strings inside
    // _.EXE"): the Christmas and New Year greetings (DS:0x3222, DS:0x3259), the secretary's greeting after the
    // first new game (DS:0x52D3) and the stock-market, loan and bank
    // messages (DS:0x5808..0x5C98, e.g. the takeover warning DS:0x5884). Read with dgroup_text().
    std::vector<DgroupWindow> text_windows{};
};

// Byte / little-endian word at DGROUP offset `ds` in `windows`; nullopt when no window holds it.
[[nodiscard]] std::optional<std::uint8_t> dgroup_u8(std::span<const DgroupWindow> windows, std::uint32_t ds) noexcept;
[[nodiscard]] std::optional<std::int16_t> dgroup_i16(std::span<const DgroupWindow> windows, std::uint32_t ds) noexcept;
// NUL-terminated text at DGROUP offset `ds` (at most 256 bytes, within one window; a window starting at `ds` is
// preferred); nullopt when no window holds it or it has no terminator there.
[[nodiscard]] std::optional<std::string> dgroup_text(std::span<const DgroupWindow> windows, std::uint32_t ds);

}  // namespace oa4::world
