#pragma once
// State of the city, subsidiary, stock-market and news rules (docs/spec/city-and-market.md) beside the economy's
// GameState. Every field names the original variable; "(not saved)" marks memory the original keeps across a load
// (it belongs in the remake's sidecar), "AV 0x...." the AV.DAT offset (formats/saves.md 4.2) a save writer maps it to.
//
// The map layers, station records and city-block nibbles are shared with transport (transport::Network); the city
// rules change them in place.

#include <array>
#include <cstdint>
#include <vector>

#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/rng.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::sim::city {

inline constexpr unsigned kCategories = 21;
inline constexpr unsigned kSubsidiaries = 512;
inline constexpr unsigned kNewsIds = 149;
inline constexpr unsigned kPoolRecords = 63;
inline constexpr unsigned kGrowthSites = 100;  // 60 stations + 40 bus stops

// Subsidiary table (3.1): 512 entries sorted by category.
struct Subsidiaries {
    std::array<std::uint16_t, kCategories> count{};      // DS:0x15FE + 2c (AV 0x0E14)
    std::array<std::uint8_t, kSubsidiaries> x{};         // 6a1a:5D98 (AV 0x0994 high bytes)
    std::array<std::uint8_t, kSubsidiaries> y{};         // 6a1a:5F9C (AV 0x0994 low bytes)
    std::array<std::uint16_t, kSubsidiaries> counter{};  // 6a1a:9364, this year (AV 0x0194)
    std::array<std::uint16_t, kSubsidiaries> last{};     // 6a1a:9764, last year (AV 0x0594)

    [[nodiscard]] unsigned total() const noexcept;
    // First index of category c (1177:27b0).
    [[nodiscard]] unsigned first(unsigned c) const noexcept;
    // subsidiary_alloc (1177:27f4): new entry at the end of category c at cell (x, y); -1 when 512 are in use.
    int alloc(unsigned c, std::uint8_t x_cell, std::uint8_t y_cell);
    // subsidiary_free (1177:28da): removes entry k of category c; for towers (18..20) MA bit 3 of its cell is cleared.
    bool remove(unsigned c, unsigned k, transport::MapLayers& map);
};

// The Filialen market list (3.5, `5388:1002`): businesses on offer per category, rebuilt by every opening of the
// window and by a new game; buying takes an offer from it. Heap memory of the window (not saved). The original clears
// only the first 8 offers of each category; the rest keeps older contents and is never shown.
inline constexpr unsigned kMarketSlots = 64;   // per category; 63 are filled at most
inline constexpr unsigned kMarketOffers = 63;  // the builder's limit per category
struct MarketOffer {
    std::int16_t counter = 0;  // far DS:0xAE5C: T x fiscal month / 12, becomes the subsidiary's counter (6a1a:9364)
    std::int16_t last = 0;     // far DS:0xAE60: T x rr(45, 145), low word; becomes last year's counter (6a1a:9764)
    std::uint8_t x = 0;        // far DS:0xAE64
    std::uint8_t y = 0;        // far DS:0xAE68
    std::uint8_t rating = 0;   // far DS:0xAE6C: rr(0, 20) (UI byte, moved to the owned table on a buy)
    friend bool operator==(const MarketOffer&, const MarketOffer&) = default;
};
struct SubsidiaryMarket {
    std::array<std::uint16_t, kCategories> count{};                           // far DS:0xAE58
    std::array<std::array<MarketOffer, kMarketSlots>, kCategories> offers{};  // [c][k]
    std::array<std::uint8_t, kSubsidiaries> owned_rating{};                   // far DS:0xAE70: rr(0, 20)
    friend bool operator==(const SubsidiaryMarket&, const SubsidiaryMarket&) = default;
};

// City statistics (1.9) besides the size class (transport::CityInputs::size_class, DS:0x1674) and the track length
// (GameState::track_length, DS:0x16A8). AV 0x0E52 ff.
struct CityStats {
    std::uint16_t type = 4;                       // DS:0x1676: largest block sum c0..c4 (load only)
    std::uint16_t population = 0;                 // DS:0x1678 (= GameState::population_history[0])
    std::uint16_t tunnels = 0;                    // DS:0x169C: track_stats sum a (kinds 5, 7)
    std::uint16_t bridges = 0;                    // DS:0x169E: track_stats sum b
    std::uint16_t airport = 0;                    // DS:0x16A0: 1 while the airport stands (tool 22; random news 0x04)
    std::uint16_t ports = 0;                      // DS:0x16A2: ports built (tool 23, at most 5)
    std::uint16_t stations = 0;                   // DS:0x16A4 (load only)
    std::uint16_t train_slots = 0;                // DS:0x16A6: used train slots 0..29 (load only)
    std::uint16_t bus_stops = 0;                  // DS:0x16AA (load only)
    std::uint16_t bus_slots = 0;                  // DS:0x16AC: used bus slots 30..49 and 52..61 (#377) (load only)
    std::uint16_t bus_slots_flag = 0;             // DS:0x16AE: of those, byte 0 bit 0 set (load only)
    std::array<std::uint16_t, 4> distribution{};  // DS:0x16B0..0x16B6 percentages (load only)
};

// Stock market besides the prices and holdings in GameState (4.1).
struct Market {
    std::uint16_t trend = 0;                            // DS:0x16C2 (AV 0x0EA4)
    std::int16_t ref_index = 100;                       // DS:0x16C4, reference economy index (AV 0x0EA6)
    std::array<std::uint16_t, kCompanyCount> volume{};  // DS:0x1B0A: tradable volume this week (not saved)
    std::uint16_t outside_holder = 0;                   // 5c31:D728: outside A-IV holder (AV 0x0016)
    std::uint16_t majority_a = 0;  // 6a1a:61BE bits 1..15 = companies 1..15 (bit 0 = GameState::year_overflow)
    std::uint16_t majority_b = 0;  // 6a1a:61BC bits 0..15 = companies 16..31 (AV 0x0018)
};

// News state (6.1): one DGROUP image of 0x5420..0x57C7 so the original's table layout (and overlaps) stay intact.
struct News {
    std::vector<std::uint8_t> mem = std::vector<std::uint8_t>(kDsNewsEnd - kDsNewsBegin, 0);
    std::array<std::int8_t, 3> group{};     // 6a1a:4B48 / 4B47 / 4B46 = groups 1 / 2 / 3 (not saved)
    std::array<std::uint8_t, 0x1D> flag{};  // DS:0x253D..0x2559 (253F and 2547 live in GameState; not saved)
    std::uint16_t june_year = 0;            // DS:0x2542 word: year of the June news 0x28 (not saved)

    [[nodiscard]] std::uint8_t& at(std::uint32_t ds) { return mem.at(ds - kDsNewsBegin); }
    [[nodiscard]] std::uint8_t at(std::uint32_t ds) const { return mem.at(ds - kDsNewsBegin); }
    // Per event n = 1..149: attributes A, effect duration, CJ (saved), countdowns CI and CE (saved, CE/CI.DAT).
    [[nodiscard]] std::uint8_t a(unsigned n) const { return at(0x54D9 + n); }
    [[nodiscard]] std::uint8_t ce_init(unsigned n) const { return at(0x556F + n); }
    [[nodiscard]] std::uint8_t& cj(unsigned n) { return at(0x5605 + n); }
    [[nodiscard]] std::uint8_t& ci(unsigned n) { return at(0x569B + n); }
    [[nodiscard]] std::uint8_t& ce(unsigned n) { return at(0x5731 + n); }
    // Random-news pool record k = 0..62: byte 0 condition mask, 1 event id, 2 group << 6 | cooldown.
    [[nodiscard]] std::uint8_t& pool(unsigned k, unsigned b) { return at(0x5420 + 3 * k + b); }
};

// Totals for logs, tests and the CLI (not part of the original state).
struct Counters {
    std::uint64_t sites = 0;     // growth sites visited with a budget outside 1..99
    std::uint64_t passages = 0;  // loop A passage built (track 0x30)
    std::uint64_t passages_filled = 0;
    std::uint64_t growth_steps = 0;  // sprite transitions 0xB3/0/0xBD/0xBC
    std::uint64_t declines = 0;
    std::uint64_t towers_started = 0;
    std::uint64_t towers_removed = 0;
    std::uint64_t storeys = 0;
    std::uint64_t business = 0;
    std::uint64_t stage_ups = 0;  // 0xB8 cells raised (odd hours)
    std::uint64_t material_failures = 0;
    std::uint64_t factory_units = 0;
    std::uint64_t news = 0;
};

// Remake extra "reserve buildings" (transport.md 3.8.5i, issue #230): a building ghost on land the player owns. Nothing
// is on the map; the record holds the request that would build it and the map cells it covers. Not in the original's
// files (OPENA4.JSON "reservations").
struct Reservation {
    std::int32_t tool = 10;
    std::int32_t variant = 0;
    std::int32_t group = 0;
    std::int32_t storeys = 0;
    std::int32_t x = 0;  // the click's screen cell and view level (what building_tool needs to build it)
    std::int32_t ys = 0;
    std::int32_t view_level = 3;
    std::int32_t level = 3;                // the level the building would stand on
    std::vector<transport::Cell> cells{};  // map cells of the footprint (tower: with its extra cells)
    bool operator==(const Reservation&) const = default;
};

struct CityState {
    std::int16_t growth_index = 0;    // DS:0x398E (not saved)
    std::int16_t block_index = 0;     // DS:0x395C (not saved)
    std::uint16_t scan_index = 0;     // 6a1a:A278, hourly tower scan (AV 0x0060)
    std::uint16_t stage_index = 0;    // 6a1a:5F98, odd-hour stage scan (AV 0x00B0)
    std::uint16_t factory_phase = 0;  // DS:0x1078 (AV 0x0126)
    std::uint16_t scenario = 1;       // DS:0x0FA4 (AV 0x0000)
    CityStats stats{};
    Subsidiaries subs{};
    SubsidiaryMarket offers{};  // the Filialen market list (not saved)
    Market market{};
    News news{};
    std::array<std::int16_t, kBuildingPriceWords> building_prices{};  // DS:0x0F02 (news 0x40; not saved)
    std::int16_t tool_area_w = 1;  // 6a1a:4B3C: area rows of the last building-tool validation (not saved)
    std::int16_t tool_area_h = 1;  // 6a1a:5D96: area cells per row
    Counters counters{};
    // Remake extra build_over replaced a building in this game (not in the original's files; the session marks the
    // save remake-only in OPENA4.JSON).
    bool build_over_used = false;
    // Remake extra sp_build_over bought out buildings on a Super Project line (super-projects.md 12; same marking).
    bool sp_build_over_used = false;
    // The Modern demolish tool bought out a town building (transport.md 3.8.5h, issue #81; same marking).
    bool demolish_used = false;
    // The Modern demolish tool removed a town house, a field or a building nobody owns under the rule switch
    // tweak.demolish_town (transport.md 3.8.5h item 2a, issue #191; same marking, "demolish_town").
    bool demolish_town_used = false;
    // Reserved building sites (see Reservation); empty in the original and in every game that never used the extra.
    std::vector<Reservation> reservations{};
    // The extra was used in this game (also after the last reservation went): marks the save remake-only.
    bool reservations_used = false;
};

// Inputs of the stock base prices (4.2). Vanilla reads the 36 words at DS:0x1F26: the far pointer to the BASE.DAT
// buffer (offset, segment) and then the current palette DS:0x1F2A (colours 0..22). The palette is the bank of the
// current hour and season (formats/palettes.md) unless day/night colours are off (bank 3).
struct BasePriceSource {
    std::uint16_t pointer_offset = 0;
    std::uint16_t pointer_segment = 0x7629;  // heap segment of the BASE.DAT buffer seen in every snapshot
    // First 68 bytes of each bank of PLT1/PLT2/PLT3.COL: [file][bank][byte]. Filled from the player's data.
    std::array<std::array<std::array<std::uint8_t, 68>, 8>, 3> palette{};
    bool day_night = false;                               // DS:0x0EEC (DIP.DAT offset 0x0E; the shipped file has 0)
    std::array<std::uint16_t, kCompanyCount> base_dat{};  // BASE.DAT, used by the option fix.market.stock_base_prices
};

// Everything the M7 rules read and write besides GameState.
struct City {
    explicit City(transport::Network& network) : net(&network) {}

    transport::Network* net;
    CityTables tables{};
    CityState state{};
    BasePriceSource bases{};
    int view_level = 3;  // deepest visible level of the active map window, DS:0x0ED4 + 5c31:0326 (UI)
    Rng* rng = nullptr;  // the simulation's generator (Simulation::rng()); random jobs log an error without it
    Events events{};     // news, broker messages and warnings for the UI

    // Copies the start values of the tables the game changes (news memory, building prices) from `tables`.
    void init_from_tables();
    [[nodiscard]] Events take_events();
};

}  // namespace oa4::sim::city
