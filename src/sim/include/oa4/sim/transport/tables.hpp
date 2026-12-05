#pragma once
// Constant tables of the transport rules that live in the original EXE's data segment (DGROUP) - model prices, fares,
// capacities, direction steps, track kinds, route and sprite tables, demand profiles (docs/spec/transport.md). They
// are never stored in this repository: the remake copies the DGROUP byte ranges of kDsRanges from the player's own
// _.EXE at run time (oa4::world::read_exe_tables, field `transport`), tests write synthetic values.
//
// The accessors take the spec's DS formulas literally (base + 8 t + d and so on), so overlapping tables of the
// original stay overlapping here.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace oa4::sim::transport {

inline constexpr unsigned kModelCount = 55;  // model ids 0..54 (53/54 = Super Project trains)

struct DsRange {
    std::uint16_t begin = 0;
    std::uint16_t end = 0;  // exclusive
};

// DGROUP ranges read by the transport code. Keep in sync with oa4::world (exe_tables.cpp, kTransportWindows).
//   0x0070..0x0310: speed delay 0x007A, slot flag 0x00B2, price 0x00EA, fare 0x0158, capacity 0x01C6, DX 0x02A2,
//                   DY 0x02C6, name template far pointer 0x0306
//   0x0F02..0x0FA6: tool price words (start values; the game raises them with news 0x40, the live copy is the city
//                   state's building_prices; transport.md 3.8.4, 3.8.5)
//   0x1C32..0x1E32: land class per DB sprite 0x1C32 (occupancy, transport.md 3.8.2b), track kind per sprite 0x1D32
//   0x3800..0x3BD0: block weights 0x385C, profiles 0x395E/0x3976, route tables 0x35F8..0x3B40 (used part from
//                   0x39D8), car sprite tables 0x3AC4..0x3B84
//   0x3DC4..0x3E00: price-word count per tool (i16), the group offsets of tool_price
//   0x47C0..0x4C10: station geometry and templates 0x47C2..0x4869 (3.8.4a), removal masks 0x486A, station stages
//                   0x4872/0x4880, distance factors 0x4B04, slope signs 0x494E/0x495E (used part 0x4B1E..0x4B2E),
//                   drag pieces 0x4B2E..0x4B4E, direction sets 0x4B4E (39 x 3 bytes, read up to index 63 by the
//                   rail tool's quirk, 3.8.2a)
inline constexpr std::array<DsRange, 6> kDsRanges{{
    {.begin = 0x0070, .end = 0x0310},
    {.begin = 0x0F02, .end = 0x0FA6},
    {.begin = 0x1C32, .end = 0x1E32},
    {.begin = 0x3800, .end = 0x3BD0},
    {.begin = 0x3DC4, .end = 0x3E00},
    {.begin = 0x47C0, .end = 0x4C10},
}};

inline constexpr std::uint32_t kDsToolPrices = 0x0F02;
inline constexpr std::uint32_t kDsToolPriceCounts = 0x3DC4;
inline constexpr unsigned kToolPriceWords = 82;  // 0x0F02..0x0FA6

// Track kinds (transport.md 3.1).
inline constexpr int kKindNone = 0;
inline constexpr int kKindRail = 1;
inline constexpr int kKindMonorail = 2;
inline constexpr int kKindRailSlope = 4;
inline constexpr int kKindRailHalf = 5;
inline constexpr int kKindRoad = 6;
inline constexpr int kKindRoad2 = 7;
inline constexpr int kKindRoadSlope = 8;
inline constexpr int kKindRail2 = 9;
inline constexpr int kKindStation = 10;
inline constexpr int kKindStation2 = 11;
inline constexpr int kKindCrossingOpen = 12;
inline constexpr int kKindCrossingClosed = 13;
inline constexpr int kKindPortal = -1;

class Tables {
public:
    Tables();  // every range of kDsRanges present and zero-filled

    // Copies bytes that start at DGROUP offset `ds` into the windows; bytes outside every window are ignored.
    void load(std::uint16_t ds, std::span<const std::uint8_t> bytes);
    // True when load() calls covered every byte of kDsRanges.
    [[nodiscard]] bool fully_loaded() const noexcept;

    // Raw DGROUP access. Offsets outside the windows log an error and read 0 (a programming error in the remake).
    [[nodiscard]] std::uint8_t u8(std::uint32_t ds) const;
    [[nodiscard]] std::int8_t i8(std::uint32_t ds) const { return static_cast<std::int8_t>(u8(ds)); }
    [[nodiscard]] std::uint16_t u16(std::uint32_t ds) const;
    [[nodiscard]] std::int16_t i16(std::uint32_t ds) const { return static_cast<std::int16_t>(u16(ds)); }
    void set_u8(std::uint32_t ds, std::uint8_t v);
    void set_u16(std::uint32_t ds, std::uint16_t v);

    // --- model tables (2.3), model 0..54 ---
    [[nodiscard]] std::uint16_t price(unsigned model) const { return u16(0x00EA + 2 * model); }
    [[nodiscard]] std::uint16_t fare(unsigned model) const { return u16(0x0158 + 2 * model); }
    [[nodiscard]] std::uint8_t capacity(unsigned model) const { return u8(0x01C6 + model); }
    [[nodiscard]] std::uint8_t speed_delay(unsigned model) const { return u8(0x007A + model); }
    [[nodiscard]] std::uint8_t slot_flag(unsigned slot) const { return u8(0x00B2 + slot); }  // flag bit 2 source

    // --- map geometry (3.2) ---
    [[nodiscard]] int dx(int odd_row, int d) const {
        return i16(static_cast<std::uint32_t>(0x02A2 + 2 * (odd_row * 9 + d)));
    }
    [[nodiscard]] int dy(int d) const { return i16(static_cast<std::uint32_t>(0x02C6 + 2 * d)); }
    [[nodiscard]] int track_kind(std::uint8_t t) const { return i8(0x1D32U + t); }
    // Land class of a DB sprite (DS:0x1C32, 3.8.2b): 0x80 ground surface, 0x81 water, 0x82 soil, 0xFD towers, ...
    [[nodiscard]] std::uint8_t land_class(std::uint8_t sprite) const { return u8(0x1C32U + sprite); }

    // Text template of new train names (German build "ZUG   00"); filled from the far pointer at DS:0x0306.
    std::string train_name_template = "ZUG   00";
    // Templates of new station and bus-stop names (far pointers DS:0x02FE / DS:0x0302, transport.md 3.8.4a; German
    // build "BAHNHOF  00" / "BUSSTAT. 00"): the number is added to characters 9 and 10.
    std::string station_name_template = "BAHNHOF  00";
    std::string stop_name_template = "BUSSTAT. 00";
    // Index of tool k's price word with variant v (2142:0d58): sum of the counts DS:0x3DC4[0..k-1] + v.
    [[nodiscard]] int tool_price_index(int tool, int variant) const;
    // tool_price(k, v) (2142:0c64 -> 0d58): the i16 price word at that index of `prices` (the live DS:0x0F02 words,
    // city::CityState::building_prices), or of the start values in this table when `prices` is empty. An index
    // outside the 82 words logs an error and gives 0. (Tool 0x12 has an extra factor, 3.8.5; not handled here.)
    [[nodiscard]] std::int32_t tool_price(int tool, int variant, std::span<const std::int16_t> prices = {}) const;

private:
    std::array<std::vector<std::uint8_t>, kDsRanges.size()> windows_;
    std::array<std::vector<bool>, kDsRanges.size()> loaded_;
};

}  // namespace oa4::sim::transport
