#pragma once
// Constant tables of the city, land, subsidiary, stock-market and news rules that live in the original EXE's data
// segment (DGROUP), docs/spec/city-and-market.md. Like the transport tables they are never stored in this repository:
// the remake copies the DGROUP byte ranges of kCityDsRanges from the player's own _.EXE at run time
// (oa4::world::read_exe_tables, field `city_windows`); tests write synthetic values.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace oa4::sim::city {

struct DsRange {
    std::uint16_t begin = 0;
    std::uint16_t end = 0;  // exclusive
};

// DGROUP ranges read by the city code. Keep in sync with oa4::world (exe_tables.cpp, kCityWindows).
inline constexpr std::array<DsRange, 13> kCityDsRanges{{
    {.begin = 0x01FE, .end = 0x0290},  // tower records, 9 bytes each (byte 0 = F[k], 1.5)
    {.begin = 0x0F02, .end = 0x0FA6},  // 82 building price words (start values; news 0x40 raises them)
    {.begin = 0x0FDE, .end = 0x1000},  // storeys word per id 0x96..0xA6 (DS:0x0EB2 + 2 id; transport.md 3.8.5)
    {.begin = 0x1630, .end = 0x1646},  // turnover weight w per category 0..20 (3.3)
    {.begin = 0x1AC2, .end = 0x1B0A},  // shares outstanding per company (4.1)
    {.begin = 0x1C32, .end = 0x1E32},  // sprite kind 0x1C32 and track kind 0x1D32 (1.9)
    {.begin = 0x355C, .end = 0x372C},  // multi-cell building pieces 0x355C and footprints 0x3714 (3.2, maps.md)
    {.begin = 0x385C, .end = 0x395C},  // city-block weight per sprite (1.9)
    {.begin = 0x3990, .end = 0x39D8},  // growth types T 0x3990 (8) and probabilities P 0x3998 (8 x 8) (1.4)
    // Cursor sizes of tools 10..17 0x3B8E / 0x3B9E (ui.md 16.3), water project templates 0x3C5A / 0x3CDA,
    // materials per price word 0x3D22.
    {.begin = 0x3B8E, .end = 0x3DC4},
    {.begin = 0x3E02, .end = 0x3E2C},  // per category: value byte 0x3E02 + 2c, margin percent 0x3E03 + 2c (3.4)
    {.begin = 0x3E2C,
     .end = 0x3E78},  // shore sprites 0x3E2C, ski directions / sprites 0x3E48 / 0x3E58, tower dirs 0x3E68
    {.begin = 0x5420, .end = 0x57C8},  // news: pool, A, CEinit, CJ, CI, CE (6.1; start values)
}};

// DGROUP offsets used by the city code.
inline constexpr std::uint32_t kDsTowers = 0x01FE;
inline constexpr std::uint32_t kDsBuildingPrices = 0x0F02;
inline constexpr std::size_t kBuildingPriceWords = 82;
inline constexpr std::uint32_t kDsTurnoverWeight = 0x1630;
inline constexpr std::uint32_t kDsOutstanding = 0x1AC2;
inline constexpr std::uint32_t kDsSpriteKind = 0x1C32;
inline constexpr std::uint32_t kDsTrackKind = 0x1D32;
inline constexpr std::uint32_t kDsPieces = 0x355C;
inline constexpr std::uint32_t kDsFootprints = 0x3714;
inline constexpr std::uint32_t kDsBlockWeights = 0x385C;
inline constexpr std::uint32_t kDsToolSizeCounts = 0x3B8E;  // variants of tools 10..17 in the cursor size table
inline constexpr std::uint32_t kDsToolSizes = 0x3B9E;       // two words per tool 10..17 and variant (ui.md 16.3)
inline constexpr std::uint32_t kDsGrowthTypes = 0x3990;
inline constexpr std::uint32_t kDsGrowthProb = 0x3998;
inline constexpr std::uint32_t kDsCategoryValue = 0x3E02;
inline constexpr std::uint32_t kDsNewsBegin = 0x5420;
inline constexpr std::uint32_t kDsNewsEnd = 0x57C8;
inline constexpr std::uint32_t kDsNewsList = 0x57C8;  // candidate list of the random news pick (4d31:0278)

class CityTables {
public:
    CityTables();  // every range of kCityDsRanges present and zero-filled

    // Copies bytes that start at DGROUP offset `ds` into the windows; bytes outside every window are ignored.
    void load(std::uint16_t ds, std::span<const std::uint8_t> bytes);
    [[nodiscard]] bool fully_loaded() const noexcept;

    // Raw DGROUP access. Offsets outside the windows log an error and read 0 (a programming error in the remake).
    [[nodiscard]] std::uint8_t u8(std::uint32_t ds) const;
    [[nodiscard]] std::int8_t i8(std::uint32_t ds) const { return static_cast<std::int8_t>(u8(ds)); }
    [[nodiscard]] std::uint16_t u16(std::uint32_t ds) const;
    void set_u8(std::uint32_t ds, std::uint8_t v);
    void set_u16(std::uint32_t ds, std::uint16_t v);
    // A copy of [begin, end) (for the tables the game changes while running: news state, building prices).
    [[nodiscard]] std::vector<std::uint8_t> bytes(std::uint32_t begin, std::uint32_t end) const;

    // --- named accessors ---
    [[nodiscard]] std::uint8_t tower_flag(unsigned k) const { return u8(kDsTowers + 9 * k); }
    [[nodiscard]] std::uint8_t turnover_weight(unsigned c) const { return u8(kDsTurnoverWeight + c); }
    [[nodiscard]] std::uint16_t outstanding(unsigned company) const { return u16(kDsOutstanding + 2 * company); }
    [[nodiscard]] int sprite_kind(std::uint8_t s) const { return i8(kDsSpriteKind + s); }
    [[nodiscard]] int track_kind(std::uint8_t t) const { return i8(kDsTrackKind + t); }
    [[nodiscard]] std::uint8_t block_weight(std::uint8_t s) const { return u8(kDsBlockWeights + s); }
    [[nodiscard]] std::uint8_t growth_type(unsigned j) const { return u8(kDsGrowthTypes + j); }
    [[nodiscard]] int growth_prob(unsigned n, unsigned j) const { return i8(kDsGrowthProb + 8 * n + j); }
    [[nodiscard]] std::uint8_t category_value(unsigned c) const { return u8(kDsCategoryValue + 2 * c); }
    [[nodiscard]] std::uint8_t margin_percent(unsigned c) const { return u8(kDsCategoryValue + 2 * c + 1); }
    // Piece sprite of multi-cell building k = id - 0xA8 at map cell (x, y) and level (152e:2b36, maps.md
    // "Variants"); 0 when the footprint has a zero side.
    [[nodiscard]] std::uint16_t building_piece(unsigned k, int x, int y, int level) const;

private:
    std::array<std::vector<std::uint8_t>, kCityDsRanges.size()> windows_;
    std::array<std::vector<bool>, kCityDsRanges.size()> loaded_;
};

}  // namespace oa4::sim::city
