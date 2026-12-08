#pragma once
// The building tools (tools 10..18, 22, 23: buildings, subsidiaries, towers, ski slopes, water projects, airport, port)
// and the land tool (tool 19), docs/spec/transport.md 3.8.5. One validation of the cursor cell plus the click, shared
// by the game and the map editor (`free`: no affordability test, no booking, no materials; the same checks).

#include <cstdint>
#include <optional>
#include <vector>

#include "oa4/sim/city/state.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/construction.hpp"

namespace oa4::sim::city {

inline constexpr int kLandTool = 19;
inline constexpr int kAirportTool = 22;
inline constexpr int kPortTool = 23;

// Handling class of a building (3.8.5a).
enum class BuildingClass : std::int8_t {
    none = -1,
    footprint = 0,    // multi-cell, every cell the id
    single = 1,       // one cell
    tower = 2,        // one cell with MA (and the extra cells of 0xA2..0xA6)
    ski = 3,          // four cells on a slope
    water_small = 4,  // 2 x 2 on water (id 0xAD)
    water_large = 5,  // 4 x 4 on water (id 2)
    port = 6,         // 3 x 3 on water (id 1)
    pieces = 7,       // multi-cell from the piece table
};

struct BuildingRequest {
    int tool = 10;    // 10..18, 22, 23
    int variant = 0;  // DS:0x103C + 2 tool: 0 .. count - 1 (tools 22, 23: 0)
    int group = 0;    // tool 18: tower group DS:0x0FDC (0..2)
    int storeys = 0;  // tool 18: storeys word DS:0x0FE2 + 2 (5 group + variant), 1..limit; 0 = the table value
    bool remove = false;
    int x = 0;  // cursor screen cell; the map cell at level L is (x, ys + 2L)
    int ys = 0;
    int view_level = 3;
};

// Effects beside the map and the subsidiaries, reported for the callers: the port ship records and the airport planes
// are already applied (city/ships.hpp, city/planes.hpp).
struct BuildingEffect {
    enum class Kind : std::uint8_t { ship_add, ships_remove, planes_place, planes_remove };
    Kind kind = Kind::ship_add;
    int x = 0;
    int y = 0;
    int dir = -1;  // ship direction (3.8.5e); -1 = none
    bool operator==(const BuildingEffect&) const = default;
};

struct BuildingResult {
    int code = 0;                  // status e of 3.8.5b/d: 0 ok, -1..-20, -80
    transport::Message message{};  // shown: the message of the code, (0x14, 0x25) materials, (0x23, 0xD1) catalogue
    bool refused_cash = false;     // cash_check_afford(build + land) refused (message 0x0C)
    int id = -1;                   // building id (3.8.5a)
    BuildingClass cls = BuildingClass::none;
    int level = -1;
    int x = 0;  // map cell
    int y = 0;
    int side = -1;           // water projects: shore side 0..3 (DS:0x3B8C)
    std::int32_t build = 0;  // 5c31:D73C
    std::int32_t land = 0;   // 5c31:DE6C
    int materials = 0;       // units needed (taken unless free)
    std::int32_t booked = 0;
    int subsidiary = -1;      // index of the new entry
    std::vector<int> news{};  // news ids raised by the click, in order (the caller fires them)
    std::vector<BuildingEffect> effects{};
    bool valid = false;    // the validation passed (the click tests the price)
    bool clicked = false;  // the click went past the affordability and catalogue tests
    [[nodiscard]] bool ok() const noexcept { return code == 0 && message.none() && !refused_cash; }
};

// Building id and class of tool / variant (3.8.5a); group selects the tower row of tool 18. {-1, none} for tools
// without a building or variants outside the tool's range (the variant counts DS:0x3DC4).
struct BuildingKind {
    int id = -1;
    BuildingClass cls = BuildingClass::none;
};
[[nodiscard]] BuildingKind building_kind(const City& city, int tool, int variant, int group);

// The cursor cell of the map tools (1e54:0818 with the sizes of 2142:01a8; ui.md 16.3, transport.md 3.8.5a): the
// screen cell under the mouse in diagonal coordinates u = x + ys - ys / 2, v = ys - u (the coordinates the map view
// picks multi-cell pieces by, maps.md), u rounded to a multiple of `u` and v to a multiple of `v` (C division, toward
// zero), then back to (x, ys). Every hover, click and outline of the tool uses this cell, so a building whose cells all
// hold its id (class 0, drawn piece by map position) always starts on its first piece.
struct CursorSnap {
    int u = 1;
    int v = 1;
    bool operator==(const CursorSnap&) const = default;
};
// The snap of a tool and variant: tools 10..17 the size table DS:0x3B8E / 0x3B9E (u = the second word, v = the
// first), except the classes whose cells hold their pieces or a single sprite (tool 10, 11 / 3, 14 / 2..4, 15 / 0..3)
// and tools 18, 22, 23 (and every other tool), which keep the mouse cell ({1, 1}).
[[nodiscard]] CursorSnap cursor_snap(const City& city, int tool, int variant);
// The snapped screen cell: .x = x, .y = ys.
[[nodiscard]] transport::Cell snap_cursor(int x, int ys, CursorSnap snap) noexcept;

// --- remake extra free building placement (tweak.free_building_placement, transport.md 3.8.5a; issue #195) ---

// The switch counts in this run: on and a Modern run (RuleOptions::modern_construction).
[[nodiscard]] bool free_placement(const City& city) noexcept;
// The cursor cell the building tools use for screen cell (x, ys): the original's snap (snap_cursor with cursor_snap),
// except with free_placement for a class-0 building: build mode keeps the mouse cell, remove mode moves to the anchor
// of the whole class-0 building under the cursor (footprint_cells at the remove mode's level), else the original's
// snap.
[[nodiscard]] transport::Cell tool_cursor(const City& city, int tool, int variant, bool remove, int x, int ys,
                                          int view_level);
// Storeys word of tower id 0x96..0xA6 (DS:0x0EB2 + 2 id): the fixed height of the landmarks 0x96 / 0x97 (tool 16)
// and the start value of tool 18; 0 outside that range or without the EXE tables.
[[nodiscard]] int tower_table_storeys(const City& city, int id);
// Height limit of tower id 0x96..0xA7 (first byte of its 9-byte record): the most storeys tool 18 builds; 0 without
// the EXE tables.
[[nodiscard]] int tower_height_limit(const City& city, int id);
// Remake rule #224 (tweak.green_without_material, transport.md 3.8.5d): true for the parks (tool 15, ids 0xB4..0xB7)
// and woods (id 0xB8) while the switch is on; their click then skips the material dry run and takes no units.
[[nodiscard]] bool material_free(const RuleOptions& rules, int tool, int id) noexcept;
// Remake rules #363 (tweak.more_ports / more_airports, transport.md 3.8.5j): true while the game holds more than the
// original allows: more than five ports or a ship record beyond the five in use / under way, more than one airport.
[[nodiscard]] bool ports_over_limit(const City& city, const GameState& state) noexcept;
[[nodiscard]] bool airports_over_limit(const City& city) noexcept;
// The price 2142:0a9c tests when tool `tool` is chosen: the mean of the tool's price words (DS:0x3DC4 counts, the live
// DS:0x0F02 words) x 1000; 1 for a tool without words (units of 10 DM).
[[nodiscard]] std::int32_t tool_selection_price(const City& city, int tool);
// 1177:2f1a(price) after it (#282): true when the warning (speaker kLowCashSpeaker, line kLowCashLine) is due, i.e.
// cash - price < economy.low_cash_warning. Never for the schedule tools 4 and 9 (2142:000a does not call it), tools
// past the original's 0x1A, or an edition without the routine (the English floppy).
[[nodiscard]] bool low_cash_warning_due(const City& city, const GameState& state, int tool);
// Subsidiary category of a building id (2282:1472), -1 = none.
[[nodiscard]] int building_category(int id) noexcept;
// The message of a status code (2282:339a); none for 0, -16, -17, -80.
[[nodiscard]] transport::Message building_message(int code) noexcept;

// Validation (3.8.5b, c) and, with `apply`, the click (3.8.5d). Refusals before the booking change nothing; the
// original's late refusals (-11, -14, -9 after the booking) keep the booking and materials (quirk).
BuildingResult building_tool(City& city, GameState& state, const BuildingRequest& req, bool free, bool apply);

// The tool / variant / group whose building id matches the sprite at map cell (x, y, level) (classes 0, 1, 2, 7; for
// class 7 the anchor cell's first piece). False if none (the remake's demolish command).
bool building_at(const City& city, int x, int y, int level, BuildingRequest& out);

// --- remake extra build_over (transport.md 3.8.5g; roadmap post-1.0 P1) ---

// Status codes of the extra (BuildingResult::code), all with message (0x14, 0x39).
inline constexpr int kReplaceOwn = -30;    // a replaced cell holds the player's own building (remove it first)
inline constexpr int kReplaceTrack = -32;  // a replaced cell has a track piece on the building's level

// A single-cell building with a market category (city-and-market.md 3.2) that the extra replaces.
[[nodiscard]] bool replaceable_sprite(int sprite) noexcept;
// P1b (issue #22): a multi-cell building whose cells all hold its id and that has a market category - Vergnügung
// 0xAA / 0xAB (category 1), Stadion 0xAC (2), the two leisure buildings 0xAE / 0xAF (9), Messehalle 0xB2 (14). The
// extra buys such a building whole when footprint_cells finds it.
[[nodiscard]] bool replaceable_multi_sprite(int sprite) noexcept;
// The cells of the whole class-0 building (every cell its id, transport.md 3.8.5a) that covers map cell (x, y) at
// `level`, anchor first, in the walk order of its footprint: the anchor lies on the building tools' cursor grid
// (cursor_snap of its tool and variant, so its first cell holds the first piece of the map view's position rule,
// maps.md) and every cell of its area holds the id. Empty when the cell holds no such id or no anchor makes the
// building whole (a broken or shifted one: the map does not say which cells belong to it then). A freely placed
// building (#195) is found through its piece entries instead: the anchor is the cell whose shift is the entry of (x, y)
// and every cell of the area holds the id with the same entry, so two neighbours of one id are never mixed up.
[[nodiscard]] std::vector<transport::Cell> footprint_cells(const City& city, int x, int y, int level);

struct ReplacedBuilding {
    int x = 0;  // map cell (a multi-cell building: its anchor)
    int y = 0;
    int level = 0;  // the building's level
    int sprite = 0;
    int category = -1;
    std::int32_t purchase = 0;    // (value + commission) x 100 of a market offer for the cell, summed over `cells`
    std::int32_t commission = 0;  // commission x 100 (booked to fees), summed like the purchase
    std::int32_t removal = 0;     // the remove click's price of the building (once, also for a multi-cell one)
    std::vector<transport::Cell> cells{};  // P1b: every cell of a multi-cell building; empty = the one cell (x, y)
    bool operator==(const ReplacedBuilding&) const = default;
};
// A town building the extra may buy at map cell (x, y) on `level` (a cell of a single-cell replaceable_sprite or of
// a whole replaceable_multi_sprite building), priced: purchase and commission summed over its cells, the remove
// click's price once. `refusal` = kReplaceOwn when the player owns it (a subsidiary of its category on one of its
// cells, or a marked tower), kReplaceTrack when one of its cells has a track piece on that level, else 0. nullopt when
// there is nothing the extra may buy there. The one helper behind building_replace and the demolish tool's town path.
[[nodiscard]] std::optional<ReplacedBuilding> town_building(const City& city, const GameState& state, int x, int y,
                                                            int level, int& refusal);

struct ReplaceResult {
    BuildingResult build{};  // the building click (vanilla fields); refusals of the extra use codes -30 / -32
    std::vector<ReplacedBuilding> replaced{};
    std::int32_t purchase = 0;  // sums over `replaced`
    std::int32_t removal = 0;
    std::int32_t total = 0;   // build + land + purchase + removal (shown and tested against the cash)
    std::int32_t booked = 0;  // everything booked
    [[nodiscard]] bool ok() const noexcept { return build.ok(); }
};

// A building tool click that may replace buildings the player does not own (build mode, land classes 0, 1, 2, 7):
// the level is the vanilla pick, or the level of a replaceable building under the cursor; every replaceable
// building in the area (town_building; a multi-cell one whole, also its cells outside the area) is bought at its
// market valuation, removed at its removal price and its cells become own land (sprite 1); then the vanilla
// validation, price and click run. Without replaceable cells it is building_tool(...,
// apply = true). Refuses the player's own buildings and cells with track. A refusal after the cells were cleared
// leaves them cleared: callers run it on a copy first (the command layer does). Sets CityState::build_over_used when
// at least one building was replaced.
ReplaceResult building_replace(City& city, GameState& state, const BuildingRequest& req);

// --- remake extra: reserve buildings (transport.md 3.8.5i, issue #230; Modern only) ---

// Status codes of the extra (BuildingResult::code), all with message (0x14, 0x39).
inline constexpr int kReservedSite = -33;     // the area meets another reservation (or the click's own twin)
inline constexpr int kReserveNotOwned = -34;  // a cell of the area is not the player's own land (sprite 1)
inline constexpr int kReserveClass = -35;     // ski slopes, water projects and ports cannot be reserved

// Whether map cell (x, y) belongs to a reserved site: material piles are not put there and no other building tool
// builds there (the town never grows on own land, 3.8.5i).
[[nodiscard]] bool reserved(const City& city, int x, int y);
// The reservation whose footprint holds the cursor's screen cell (x, ys) (the map cell at its level is (x, ys + 2 L)),
// its index in CityState::reservations or -1.
[[nodiscard]] int find_reservation(const City& city, int x, int ys);
// Removes the reservation under the cursor cell; false if there is none. Free, books nothing.
bool unreserve_at(City& city, int x, int ys);
// The reserve click: the validation of building_tool on copies (level pick, area, every refusal of a free click), then
// every cell must be own land and free of other reservations. With `apply` the reservation is added to
// CityState::reservations. Costs nothing: nothing is booked, no material is taken, the map stays as it is.
BuildingResult reserve_building(City& city, GameState& state, const BuildingRequest& req, bool apply);
// Display only: builds every reservation on `city` (a copy of the model with a copy of the network) as the free click
// would, so the map picture shows them; the reservations themselves are kept.
void sketch_reservations(City& city, GameState& state);

// --- remake extra P2, ghost preview (docs/design/ghost-preview.md; issue #78) ---

// The building a click would put up if its site were clear: the red ghost of a building tool the game refuses for its
// site (a town building, a landmark, a station), where even the free click has no picture. Every cell of the area at
// the ground pick's level whose sprite the build mode does not keep (anything but ground, fields, houses, water and
// cells below the ground) becomes own land, a tower there loses its storeys, a whole multi-cell building there
// (footprint_cells, issue #22) with all its cells, then the free click runs. Track, water,
// slopes and the levels above still refuse as in building_tool. Remove mode and the ski and water classes: the free
// click alone. Display only: callers run it on a copy, never on the game's state.
BuildingResult building_sketch(City& city, GameState& state, const BuildingRequest& req);

// --- remake tool ABREISSEN / DEMOLISH (transport.md 3.8.5h; issue #81) ---

// The remove click's status code for a building the player does not own (3.8.5d: no subsidiary at the cell, message
// (0x14, 0x2E)); the demolish tool refuses such a building with it.
inline constexpr int kRemoveNotOwned = -9;

// What the general demolish tool does at the cursor (screen cell x, ys at the view level; the building's level is the
// top occupied level there, the remove mode's pick).
enum class DemolishTarget : std::uint8_t {
    none,     // nothing it may remove: ground, track, a station, water, a town building the market never sells
    own,      // one of the player's buildings: the remove click of its own tool and variant
    town,     // a building with a market category the player does not own (town_building): bought out and removed
    neutral,  // tweak.demolish_town (#191): a town house, a field or a building nobody owns, its land bought
};

// The town's houses (0xBD small houses, 0xBC bigger building) and fields (0xB3) of town growth (city-and-market.md
// 1.3): cells no building tool builds or removes.
[[nodiscard]] bool town_land_sprite(int sprite) noexcept;
// tweak.demolish_town counts: the switch is on and the run is Modern (RuleOptions::modern_construction).
[[nodiscard]] bool demolish_town_on(const RuleOptions& rules) noexcept;

struct DemolishResult {
    DemolishTarget target = DemolishTarget::none;
    int level = -1;
    std::vector<transport::Cell> cells{};  // map cells of the building at `level` (the ghost's footprint)
    BuildingRequest request{};             // own: the remove click (tool, variant, group, anchor cell)
    BuildingResult remove{};               // own: its result (codes, message, price, booking)
    ReplacedBuilding bought{};             // town: the building bought and removed; neutral: sprite, anchor, cells,
                                           // removal (purchase 0)
    std::int32_t land = 0;                 // neutral: the land price of its cells (booked as land assets)
    int code = 0;                          // 0, a status code of 3.8.5b/d, kReplaceTrack
    transport::Message message{};          // the original's message of the refusal
    bool refused_cash = false;
    std::int32_t total = 0;   // own: the remove click's price, town: purchase + removal, neutral: land + removal (also
                              // on a cash refusal)
    std::int32_t booked = 0;  // what was booked (0 in free mode and on a refusal before the booking)
    [[nodiscard]] bool ok() const noexcept { return code == 0 && message.none() && !refused_cash; }
};

// The demolish tool's click (remake, Modern only). Own buildings - a subsidiary of the building's category at its
// anchor cell, a tool-15 object, the airport, a port - are found from any of their cells (the kinds whose sprite or
// pieces the cell shows, then the anchor whose remove validation passes and whose area covers the cell; a ski slope
// only from its own cell) and removed by building_tool in remove mode with the original's rules, price and booking; a
// tool-18 tower is priced at its built storeys. A town building the player does not own (town_building: a
// replaceable_sprite, or a whole replaceable_multi_sprite building from any of its cells) is bought and removed as
// building_replace prices it (purchase + removal, booked the same way, its cells become own land,
// CityState::demolish_used is set); a track piece on its level refuses with kReplaceTrack. With tweak.demolish_town
// in a Modern run (#191) the town's houses and fields (town_land_sprite) and a building of the tools' land classes
// (not tool 15, the airport, the port, the water projects or ski slopes) that nobody owns - no subsidiary of its
// category on any of its cells, no protected tower - go too (DemolishTarget::neutral): the land price of its cells
// (the land tool's rule, as the Super Project land buy-out of #42) plus the removal (a house: the remove click's price
// of the player's Häuser kind, a field none, a building its own remove click's price), booked as land assets and
// subsidiary expense; its cells become own land, a tower's MA is cleared, CityState::demolish_town_used is set.
// Anything else refuses: a building of the tools' kinds that is not the player's with the remove click's message
// (-9), the rest (ground, track, stations, water; houses and fields without the switch) with (0x14, 0x28). `free`: no
// cash test, no booking (the free run of the ghost).
DemolishResult building_demolish(City& city, GameState& state, int x, int ys, int view_level, bool free);
// What building_demolish would act on, without changing anything (the tool's outline, ghost footprint and price):
// target, level, cells, the own remove request with its validated price in `remove`, or the town building's price.
// The cash test and the click are left out (ok() may still be refused by them).
[[nodiscard]] DemolishResult demolish_target(const City& city, const GameState& state, int x, int ys, int view_level);

// --- remake extra sp_build_over (super-projects.md 12; issue #33) ---

// The buy-out of a Super Project line (direction flag, pick point P): every building on the line's cells (the start
// cell S and its successors along d up to the map edge: the cells the level rule and the build step test) that
// building_replace would replace - a replaceable_sprite on the cell's ground level that the player does not own, with
// no track piece on that level - priced like building_replace (purchase at the market valuation, removal at the remove
// click's price). Everything else on the line (the player's buildings, stations, track, multi-cell buildings, water,
// the other project) is left to the level rule and the build step, as in the original. Issue #42: also the empty line
// cells that are not own land yet (project_line_land), so the town cannot build there before the construction arrives.
struct LandCell {
    int x = 0;  // map cell
    int y = 0;
    int level = 0;  // the cell's ground level
    bool operator==(const LandCell&) const = default;
};
struct LineLand {
    std::vector<LandCell> cells{};
    std::int32_t price = 0;  // the land tool's price of `cells` (3.8.5f); 0 without cells
};
struct LineBuyOut {
    std::vector<ReplacedBuilding> replaced{};
    std::int32_t purchase = 0;  // sums over `replaced`, saturated at INT32_MAX (never wrap, issue #79)
    std::int32_t removal = 0;
    std::int32_t buildings = 0;  // purchase + removal (the panel's ABLÖSE row), saturated
    LineLand land{};             // the panel's GRUNDSTÜCKE row
    std::int32_t total = 0;      // buildings + land.price, saturated (every part >= 0, issue #79)
    [[nodiscard]] bool empty() const noexcept { return replaced.empty() && land.cells.empty(); }
};
// The one helper behind the dialog's panel, the hover estimate, pick and ACCEPT.
[[nodiscard]] LineBuyOut project_line_buy_out(const City& city, const GameState& state, int flag, int px, int py);
// The land part (issue #42): every line cell (as above) that a KAUF drag of the land tool would buy on the cell's
// ground level (cell_free(x, y, l, 1, 1, 0) != 0, sprite neither none nor own land 0x01), except houses 0xBC / 0xBD and
// cells with a track piece on that level (not empty; town growth never builds under track). Priced with the land tool's
// rule (transport.md 3.8.5f) as one drag over these cells: (sum of 2 x land_price(x, y, 1, 1), or 100 when that is <=
// 0) x 5 / 4, through the construction.price filter of tool 19 at the first cell's level; read on the current map.
[[nodiscard]] LineLand project_line_land(const City& city, const GameState& state, int flag, int px, int py);
// The land cells as after the purchase: own land (sprite 1) on their level (the land tool's write).
void claim_land(transport::MapLayers& map, const std::vector<LandCell>& cells);
// Books bought land like the land tool: cash -= price, land assets (DS:0x1180) += price.
void book_land(GameState& state, std::int32_t price);
// The whole buy-out on a map: clear_bought + claim_land (ACCEPT; the ghost picture of a pick).
void apply_buy_out(transport::MapLayers& map, const LineBuyOut& buy);
// The cells as after buying and removing the buildings (building_replace): own land (sprite 1) on the building's
// level, a tower's MA cleared. On the game's map, or on a copy (the level rule and the ghost of a pick).
void clear_bought(transport::MapLayers& map, const std::vector<ReplacedBuilding>& replaced);
// Books bought buildings like building_replace: each commission to fees, the rest of each purchase and the removals as
// subsidiary expense.
void book_bought(GameState& state, const std::vector<ReplacedBuilding>& replaced);

struct LandRequest {
    bool sell = false;
    int x0 = 0;  // start cursor (button press), screen cell
    int ys0 = 0;
    int x1 = 0;  // end cursor (click)
    int ys1 = 0;
    int view_level = 3;
};

struct LandResult {
    transport::Message message{};  // (0x23, 0x39): no ground at the start cell
    bool refused_cash = false;
    int level = -1;
    int cells = 0;            // counted cells
    std::int32_t price = 0;   // (sum or 100) x 5 / 4
    std::int32_t booked = 0;  // cash change (negative when buying)
    [[nodiscard]] bool ok() const noexcept { return message.none() && !refused_cash; }
};

// The land tool (3.8.5f): price and, with `apply`, the purchase / sale and the map changes.
LandResult land_tool(City& city, GameState& state, const LandRequest& req, bool free, bool apply);
// The land tool's price box before a press in KAUF mode (2282:04d6 -> 2282:17a6, ui.md 16.3): 4 x land_price(x, ys +
// 2 l, 1, 1) at the ground pick l of 1f6e:07e8 for screen cell (x, ys); nullopt where the pick fails (water and other
// cells the click cannot start on) or the cell test of the building tools' validation, cell_free(.., 1, 1, 0x101),
// refuses (a track or road piece): the box shows "-". Owned land and fields show their price too, roads "-" although a
// click buys them (verified in the original, #189). This is the Classic hover; Modern shows the click's own price.
[[nodiscard]] std::optional<std::int32_t> land_hover_price(const City& city, int x, int ys, int view_level);

// The four counts of the land window (BAULAND, 2282:1916 over 1177:3630): own land, open land, hills, farmland over all
// 128 x 128 cells (they add up to 16,384, except in scenario 5 where hills are 0). The category of a cell is kept when
// it fits none of the tests (the original's local is not reset per cell, *quirk*). The same counts as land_counts
// (trading.hpp).
struct LandOverview {
    int own = 0;
    int open = 0;
    int hills = 0;
    int farmland = 0;
};
[[nodiscard]] LandOverview land_overview(const City& city);

}  // namespace oa4::sim::city
