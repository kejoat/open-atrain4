#pragma once
// Construction (docs/spec/transport.md 3.8, 6.3): prices and land helpers as pure functions, and the map editing of
// the track tools (straight drag with combining, junction records, piece writer and supports, 3.8.2-3.8.2b) and of
// the station / bus-stop tool with its records and the stage map rebuild (3.8.4-3.8.4b). Slopes (3.8.3) have only
// their price here: their map changes are still open (transport.md 10). The Super Project line guard of the piece
// writer (3.8.2b step 1) is in super_project.hpp.

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "oa4/sim/currency.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim::transport {

enum class TrackTool : std::uint8_t { rail, road, tunnel_rail, tunnel_road, bridge_rail, bridge_road, monorail };

// Modern only (#199, transport.md 3.8.2): tweak.monorail_any_platform in a Modern run. The S-Bahn may then start on
// any track (platform 1..5) of a station, and a drag along a station row converts that row's station track.
[[nodiscard]] bool monorail_any_platform_on(const RuleOptions& rules) noexcept;

struct DragPrice {
    std::int32_t cost = 0;  // 6a1a:9B66
    std::int32_t land = 0;  // 6a1a:641C
    [[nodiscard]] std::int32_t shown() const noexcept { return cost + land; }
};

// Straight drag price (3.8.2): `steps` from start to end cell (0 if not reached), `land` = sum of cell_free over the
// cells, `level` of the drag, `diagonal` = even direction.
// `wide_steps` (fix.construction.drag_price_overflow): the step product is not cut to 16 bits.
[[nodiscard]] DragPrice drag_price(TrackTool tool, bool remove, int steps, std::int32_t land, int level, bool diagonal,
                                   bool wide_steps = false, const RuleParams& params = {});
// The original's tool number k (3.8.1) of a track tool: 0 rail, 5 road, 20 tunnel, 21 bridge, 24 monorail.
[[nodiscard]] int original_tool(TrackTool tool) noexcept;
// The construction.price filter (mod hook, mod-api.md 6.6): the price of tool k over `cells` cells at `level` as the
// mods set it; `price` unchanged (one bit test) when no mod subscribed. Every tool calls it once per price, before
// its affordability test.
[[nodiscard]] std::int32_t filtered_price(const Network& net, const GameState& state, int tool, int cells, int level,
                                          bool remove, std::int32_t price);
// Booking category of a track tool: 0 rail/rail tunnel/rail bridge/monorail, 1 road family.
[[nodiscard]] Category track_category(TrackTool tool) noexcept;
// After a drag: book_expense(category, shown x built / visited) (visited >= 1).
void book_drag(GameState& state, TrackTool tool, std::int32_t shown, int built, int visited);
// The booked amount: shown x built as a wrapping 32-bit product, divided by visited (signed, truncating; quirk).
[[nodiscard]] std::int32_t drag_booking(std::int32_t shown, int built, int visited) noexcept;

// Slope piece price (3.8.3) and the quirky affordability amount (cost / 4).
[[nodiscard]] std::int32_t slope_price(int level, bool remove, const RuleParams& params = {}) noexcept;
[[nodiscard]] inline std::int32_t slope_afford_amount(std::int32_t cost, const RuleParams& params = {}) noexcept {
    return cost / money_divisor(params);
}

// land_class_price(x, y) (2142:0a06): 1..15 from the city blocks and the landclass of the cell.
[[nodiscard]] int land_class_price(const Network& net, int x, int y);
// cell_free(x, y, L, w, h, flags) (2142:079e): 0 if any cell is unbuildable, else 1 + sum of land_class_price.
// `view_level` is the window's current level (DS:0x0ED4 + offset). flags: 1 refuse occupied, 2 class from the track
// piece, 4 refuse empty track entries.
[[nodiscard]] int cell_free(const Network& net, int x, int y, int level, int w, int h, unsigned flags, int view_level);
// land_price(x, y, a, b) (2142:0b6c): a + 1 rows (direction 3) of b + 1 cells (direction 5); sum of
// land_class_price over cells whose ground-level sprite is not 1, stopping once above 3; min(sum, 3) x 100.
[[nodiscard]] std::int32_t land_price(const Network& net, int x, int y, int a, int b);

// Station build price shown by 3c1f:0ab8: tool price x 1000 / 4 (/5 removing) + land / 4 when building.
[[nodiscard]] std::int32_t station_build_price(std::int32_t tool_price, std::int32_t land, bool remove,
                                               const RuleParams& params = {}) noexcept;
// EXPAND / REDUCE prices of station `st` (3c1f:0e26); 0 = button not available. With tweak.larger_country_station a
// small station that is already expanded (platform word not 0x0001) has no EXPAND price (3.8.4e).
[[nodiscard]] std::int32_t station_expand_price(const Network& net, std::size_t st, std::int32_t land);
[[nodiscard]] std::int32_t station_reduce_price(const Network& net, std::size_t st);
// Remake rule #220 (transport.md 3.8.4e): the platform word of a small station after its one expansion (rows 0..3:
// building, track, track, platform), and whether station `st` is a small one that tweak.larger_country_station lets
// the station window expand or reduce.
inline constexpr std::uint16_t kCountryExpanded = 0x0035;
[[nodiscard]] bool country_station_rule(const Network& net, std::size_t st) noexcept;
// Render-only (#312, 3.8.4e): the far platform of an expanded country station (word kCountryExpanded, rule on) shows
// the near platform's building, point-mirrored along the station and in the building sprite of the opposite
// orientation, and the entrance column (the original's footbridge) is drawn plain (#374). One cell the picture draws
// differently; the map layers of the simulation and the saves are not changed.
struct MirroredStationCell {
    int x = 0;
    int y = 0;
    int level = 0;
    std::uint8_t sprite = 0xFF;  // DB sprite to draw, 0xFF = none
    int piece = -1;              // track piece to draw (#374), -1 = none
};
[[nodiscard]] std::vector<MirroredStationCell> country_station_mirror(const Network& net);
// Land part of the EXPAND price: land_price(anchor, w, h) with (w, h) = (5, 1) when ((tool_variant mod 4) + 1) & 2 = 0,
// else (1, 5); tool_variant is the variant of the construction tool opened last (5c31:DE6A, quirk), not the station's.
[[nodiscard]] std::int32_t station_land(const Network& net, std::size_t st);
// EXPAND / REDUCE click of the station window (3c1f:1232): price (0 = refused), cash_check_afford(price / 4), the
// catalogue test (0x23, 0xD1), the stage (3c1f:1a36) with its map rebuild, then book_expense(0, price / 4). A refused
// stage books nothing. `free` (editor): no affordability test and no booking. `view_level` is the active window's
// level (cell_free of the rebuild checks).
ActionResult apply_station_stage(Network& net, GameState& state, std::size_t st, bool expand, int view_level,
                                 bool free = false);
// Station window rank: 1 + number of stations with a larger revenue statistic.
[[nodiscard]] int station_rank(const Network& net, std::size_t st);

// --- map editing (3.8.2-3.8.4b) ---

// show_message(a, b) of the construction tools (403b:00e6); a = 0: no message.
struct Message {
    std::uint8_t a = 0;
    std::uint8_t b = 0;
    [[nodiscard]] bool none() const noexcept { return a == 0; }
    bool operator==(const Message&) const = default;
};

// Occupancy of level `level` of map cell (x, y) (1f6e:070e): the land class of the DB sprite if not 0, else 0xFE
// below the cell's ground level (inside the terrain), else 0 (air).
[[nodiscard]] int occupancy(const Network& net, int x, int y, int level);
// Clearance of map cell (x, y) at level L (1f6e:0b48): L - the highest level l <= L whose occupancy of the same cell
// is not 0 (levels with y + 2l > 127 count as empty), L + 1 if there is none. C > 0 means level L is free air.
[[nodiscard]] int clearance(const Network& net, int x, int y, int level);

// Platform lookup (1f6e:1a4e): the first station record (all 60, unused ones included) with level L whose rows hold
// (x, y). kind 0 = building row, 1 = platform row (index r / 3), 2 = track row (track index 0..4); -1 = none.
struct PlatformCell {
    int station = -1;
    int kind = -1;
    int index = 0;
};
[[nodiscard]] PlatformCell platform_lookup(const Network& net, int x, int y, int level);

// Junction records (1f6e:0f3c / 0fa2 insert, 1006 / 1094 delete) in AP (net.ap, 7-byte records) or PB (23 bytes): the
// key (x, y, L) is searched up to the first record with byte 0 = 0; a new record is appended there with zeroed
// choices.
enum class RecordInsert : std::uint8_t { inserted, exists, full };
RecordInsert junction_insert(Network& net, bool road, int x, int y, int level);
// Deletes the record of (x, y, L) (shifts the following ones down, zeroes the last); false if there is none.
bool junction_delete(Network& net, bool road, int x, int y, int level);

// One click of a track tool with the straight variant (454e:0006): the inputs the original reads.
struct DragRequest {
    TrackTool tool = TrackTool::rail;
    bool remove = false;
    int x = 0;  // cursor screen cell (x, ys): the map cell at level L is (x, ys + 2L)
    int ys = 0;
    int view_level = 3;    // the window's level (DS:0x0ED4 + 2 x 5c31:0326); the start search uses min(it, 11)
    int tunnel_level = 0;  // the tunnel view's level (DS:0x0ED4 + 2 x 5c31:1AE4), tunnel tool only
    int dir = -1;          // drag direction 0..7 (road, road bridge, tunnel: 1, 3, 5, 7); -1 = end on the start
    int steps = 0;         // cells from the start to the end along dir, 0..127 (tunnel: ignored, the extent decides)
    // Remake extra auto-connect on removal (transport.md 3.8.3b; rail and road tool): neighbours that pointed into the
    // removed cells lose that open side. Off = the original.
    bool connect = false;
    // Remake, Modern only (#400, transport.md 3.8.2 "Build at a chosen height"): the level a rail, road or bridge
    // drag starts on when the press finds no track of the tool's kinds (the original's start search wins where it
    // does). -1 = auto, the original's start level; otherwise kFirstBuildHeight..kLastBuildHeight. Ignored in Classic,
    // in remove mode, by the tunnel and monorail tools and when the view does not show the level (height > the view
    // level).
    int height = -1;
};

// #400: the levels a rail or road drag can be given (one level above ground up to the highest track level; the EBENE
// window's heights +4 .. +32).
inline constexpr int kFirstBuildHeight = 4;
inline constexpr int kLastBuildHeight = 11;
// The level `req.height` makes the drag start on when nothing else decides (see DragRequest::height); -1 = none.
[[nodiscard]] int chosen_build_height(const RuleOptions& rules, const DragRequest& req) noexcept;

// Remake, Modern only (#202, transport.md 3.8.2 "Flexible tunnels"; rule switch tweak.flexible_tunnels together with
// RuleOptions::modern_construction): the tunnel tool also starts outside the hill (the drag line is followed to the
// first cell inside the terrain and the tunnel is formed from there), its extent walks are not limited to 32 tests,
// and above ground (no cut view) it works on the level a rail drag would start on. Classic never.
[[nodiscard]] bool flexible_tunnels_on(const RuleOptions& rules) noexcept;

struct DragResult {
    Message refusal{};                // start checks (0x14 / 0x17 messages); nothing changed
    bool refused_cash = false;        // cash_check_afford(cost + land) refused (message 0x0C); nothing changed
    std::vector<Message> messages{};  // shown during the walk: (0x17, 0x33 + class) for a full AP / PB table
    int level = -1;
    int start_x = 0;
    int start_y = 0;
    int dir = -1;
    int steps = 0;
    DragPrice price{};
    int built = 0;    // cells the piece writer changed
    int visited = 0;  // cells walked, skipped ones included
    int cleaned = 0;  // auto-connect on removal (3.8.3b): neighbour pieces re-picked; never booked
    std::int32_t booked = 0;
    [[nodiscard]] bool ok() const noexcept { return refusal.none() && !refused_cash; }
};

// The drag (3.8.2 with 3.8.2a/b): start level and checks, tunnel extent, price, then - with `apply` - the per-cell
// build or remove with junction records, the piece writer and supports, and the booking (category 0 rail family, 1
// road family). `free` (editor): no affordability test, no booking; validity is the same. Without `apply` only the
// checks and the price run and nothing changes.
DragResult track_drag(Network& net, GameState& state, const DragRequest& req, bool free, bool apply);

// The tunnel tool's drag preview (454e:184a, tool 20): the line runs between the two ends of the tunnel extent walks
// from the clicked cell in d (`ahead`) and in d + 4 (`back`), not between the drag's start and end. A walk that finds
// no end stops where it gave up (the cell that left 8..120, or after 32 steps) and the line is drawn there all the
// same; `valid` = both found and different, else the drag is refused (0x14, 0x28) when it ends. nullopt for other
// tools, for d = -1 (nothing drawn) and when the start checks refuse (the original refuses at the press). Flexible
// tunnels (#202): the walks start at the drag line's entry into the terrain; a line that never enters gives the drag
// itself (back = its start, ahead = its end), not valid.
struct TunnelPreview {
    int level = 0;
    Cell ahead{};  // map cells (x, y) on `level`
    Cell back{};
    bool valid = false;
};
[[nodiscard]] std::optional<TunnelPreview> tunnel_preview(const Network& net, const DragRequest& req);

// One click of the rail or road tool with a slope variant (454e:0b3c, 3.8.3).
struct SlopeRequest {
    bool road = false;  // tool 5 instead of tool 0
    int variant = 1;    // 1..4 (DS:0x107A / DS:0x107C): slope rising in direction 1, 3, 5, 7
    bool remove = false;
    int x = 0;  // cursor screen cell (x, ys)
    int ys = 0;
    int view_level = 3;
    // Remake extra P3, auto-connect (transport.md 3.8.3a): an end piece of the tool's own kind without a side toward
    // the slope is opened first, by the one-step drag and the remove click a player would use. Off = the original.
    bool connect = false;
    // Remake, Modern only (#401, transport.md 3.8.3c): the level L (kFirstBuildHeight..kLastBuildHeight) the ramp's low
    // end is built on when neither end finds any track of the tool's kinds (the original refuses 0x48 + class there).
    // Where an end finds track the original's search wins. -1 = auto; ignored in Classic, in remove mode and when the
    // view does not show the level.
    int height = -1;
};

struct SlopeResult {
    // (0x14, 0x48 + class) no connecting track, (0x14, 0x64) level, (0x14, 0x4A) already a slope, (0x14, 0x4B) a
    // piece above, (0x14, 0x7C) not buildable, (0x14, 0x60) water, (0x23, 0xD1) track catalogue nearly full; remove:
    // (0x14, 0x39) no track, (0x14, 0x4C + class) not a slope, (0x14, 0x63) a vehicle on it. Nothing changed then.
    Message refusal{};
    bool refused_cash = false;  // cash_check_afford(price / 4) refused (quirk 12)
    int level = -1;
    DragPrice price{};        // land is always 0
    int written = 0;          // cells the piece writer changed (the booking does not depend on it)
    std::int32_t booked = 0;  // with auto-connect: the slope's booking plus connect_cost
    // Auto-connect (3.8.3a): the ends opened (bit 0 the low end B, bit 1 the top end A) and what their drags booked.
    int connected = 0;
    std::int32_t connect_cost = 0;
    [[nodiscard]] bool ok() const noexcept { return refusal.none() && !refused_cash; }
};

// The slope tool (3.8.3): checks, price and - with `apply` - the four cells with their MH sub-steps through the piece
// writer, then book_expense(0 rail / 1 road, price) even if no cell was written. `free` (editor): no affordability
// test, no booking. With `req.connect` (3.8.3a) the end drags and the click run on a copy of the network and the
// game state, which replaces both only when the slope is built: one change, never half of it.
SlopeResult slope_tool(Network& net, GameState& state, const SlopeRequest& req, bool free, bool apply);

// The station / bus-stop tool (3c1f:0000, tools 3 and 8): one validation of the cursor cell plus the click.
struct StationRequest {
    bool bus = false;  // tool 8 (bus stop) instead of tool 3 (train station)
    int type = 0;      // station type T 0..7 (DS:0x108A / DS:0x1092): T & 3 orientation, T >= 4 large
    bool remove = false;
    int x = 0;  // cursor screen cell (cx, cys)
    int ys = 0;
    int view_level = 3;  // the window's level (start level searches, cell_free)
    // The live price words DS:0x0F02 (city::CityState::building_prices, raised by news 0x40); empty = the start values
    // of Tables. The station costs word T, the bus stop word 8 + T (tool_price, 3.8.4).
    std::span<const std::int16_t> prices{};
    // Remake extra station rails (transport.md 3.8.4d, issue #116; SPIELREGELN): building a train station where the
    // five straight rails are missing lays them first with the rail tool's straight drag. Off = the original.
    bool rails = false;
};

struct StationResult {
    int code = 0;               // status code (DS:0x47EA): 0 valid, -1..-6, -11..-13, -30
    Message message{};          // click refusal: (0x23, 0xD1) catalogue nearly full; (0x14, 0x26) record failed
    bool refused_cash = false;  // cash_check_afford((price + land) / 4) refused (message 0x0C)
    int level = -1;
    int anchor_x = 0;
    int anchor_y = 0;
    int record = -1;           // AS / SB index built or removed
    std::int32_t price = 0;    // 5c31:D730: tool price x 1000 / 4 (/5 removing)
    std::int32_t land = 0;     // 5c31:1AE0: land_price / 4 (building)
    std::int32_t booked = 0;   // booked before anything is built (quirk 23)
    int stage = 0;             // station: result of the stage call (not checked by the original)
    bool on_monorail = false;  // Modern (#203): the track row is a straight S-Bahn line (platform 1 stays S-Bahn track)
    // Station rails (3.8.4d): cells the drag laid and what it booked (included in `booked`).
    int rails_built = 0;
    std::int32_t rails_cost = 0;
    [[nodiscard]] bool ok() const noexcept { return code == 0 && message.none() && !refused_cash; }
};

// Validation and (with `apply`) the click (3.8.4b). `free` (editor): no affordability test and no booking. With
// `req.rails` (3.8.4d) a train station refused for missing rails (-1, -4, -5) is tried again after the rail drag over
// its track row, on copies of the network and the game state that replace both only when drag and station succeed:
// one change and one booking, never half of it.
StationResult station_tool(Network& net, GameState& state, const StationRequest& req, bool free, bool apply);
// Stage apply 3c1f:1a36 with apply: code 0 new (stage 1), 1 remove (2), 2 expand (3 / 4, -23 full), 3 reduce (5 / 6,
// -24); the map rebuild failing gives -21 (rows not free) or -22 (level) with the platform word restored. Returns the
// stage applied (1..6) or the negative result. With tweak.larger_country_station an expand of a small station goes
// from 0x0001 to kCountryExpanded (returns 3) and is refused with -23 from any other platform word (3.8.4e).
int station_stage(Network& net, std::size_t st, int code, int view_level);

// Super Project cost lines (super-projects.md 4.4): right of way, R&D, foundations, infrastructure, miscellaneous
// (i16) and total = (i16 sum of the lines) x multiplier, negative when the sum passes 32,767 (quirk 2).
// `wide` (fix.construction.super_project_cost): lines, miscellaneous line and sum in 32 bits. Every fixed line stays
// below 65,536, so `lines` holds its low word (read it back with project_line_value) and the total is positive.
struct ProjectCost {
    std::array<std::int16_t, 5> lines{};
    std::int32_t total = 0;
};
// project 0 = HGV, 1 = Schwebebahn; n = survey cells, land / terrain = low words of the survey sums.
[[nodiscard]] ProjectCost super_project_cost(int project, int n, int land, int terrain, bool wide = false,
                                             Currency currency = Currency::dm) noexcept;
// A stored cost line as a number: i16 in vanilla, u16 with the fix (whose lines are 0..65,535).
[[nodiscard]] constexpr std::int32_t project_line_value(std::int16_t word, bool wide) noexcept {
    return wide ? static_cast<std::int32_t>(static_cast<std::uint16_t>(word)) : static_cast<std::int32_t>(word);
}

}  // namespace oa4::sim::transport
