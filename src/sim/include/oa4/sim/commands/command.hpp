#pragma once
// Player commands (plan.md section 2, docs/design/mod-api.md section 5): every player action that changes the
// simulation is a value-type command. The game's windows, the map editor (with the `free` flag), replays and later
// mods all issue the same commands; the simulation executes them at tick step 6 (main-loop.md, the dispatch of
// input events) through the existing sim functions, so rules, messages and bookings are exactly the original's.
//
// Every command has a stable name and named i32 fields (`fields()`), which makes them serialisable without a JSON
// dependency in `sim` (CommandRecord; the JSON form lives in oa4::save, command_json.hpp).

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace oa4::sim::cmd {

// --- bank (economy.md 9) ---
struct BankOpen {  // opening the bank window: the opening check fixes the visit's rate (9.1, 9.2)
    static constexpr std::string_view kName = "bank_open";
    template <class Self, class F>
    static void fields(Self& /*self*/, F&& /*f*/) {}
};
struct LoanTake {  // OK button of the bank window (loan_take 58ff:0788)
    static constexpr std::string_view kName = "loan_take";
    std::int32_t amount = 0;  // units of 10 DM
    std::int32_t term = 1;    // years 1..3
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("amount", s.amount);
        f("term", s.term);
    }
};
struct LoanRepay {  // early repayment: the original has none (economy.md 9.4); editor (free) only clears the slot
    static constexpr std::string_view kName = "loan_repay";
    std::int32_t slot = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
    }
};

// --- vehicles (transport.md 6.1, 6.2, 4.1, 4.6) ---
struct VehicleBuy {  // trains 0..29 (model 1..42, cars 2..5), buses 30..49 / 52..61 (#377; model 43..52)
    static constexpr std::string_view kName = "vehicle_buy";
    std::int32_t slot = 0;
    std::int32_t model = 0;
    std::int32_t cars = 2;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
        f("model", s.model);
        f("cars", s.cars);
    }
};
struct VehicleSell {
    static constexpr std::string_view kName = "vehicle_sell";
    std::int32_t slot = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
    }
};
struct VehiclePlace {  // tool 1 / 6 in place mode, click on map cell (x, y) at level
    static constexpr std::string_view kName = "vehicle_place";
    std::int32_t slot = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t level = 3;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
        f("x", s.x);
        f("y", s.y);
        f("level", s.level);
    }
};
struct VehicleRemove {  // tool 1 / 6 in remove mode; the fee is that of the slot selected in the list (quirk 10)
    static constexpr std::string_view kName = "vehicle_remove";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t level = 3;
    std::int32_t bus_tool = 0;  // 1 = tool 6
    std::int32_t selected = 0;  // slot selected in the list
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("level", s.level);
        f("bus_tool", s.bus_tool);
        f("selected", s.selected);
    }
};
struct VehicleReverse {  // a reversal mark executed when tool 1 / 6 closes (42b4:07e2)
    static constexpr std::string_view kName = "vehicle_reverse";
    std::int32_t slot = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
    }
};
struct ScheduleSet {  // one station of a vehicle's schedule: departure nibble, PM and TURN bits (4.6, 4.8)
    static constexpr std::string_view kName = "schedule_set";
    std::int32_t slot = 0;        // 0..29 trains (AS), 30..49 and 52..61 buses (SB, #377 ExtraBuses)
    std::int32_t stop = 0;        // AS / SB record
    std::int32_t departure = 14;  // 0..11 hour, 14 default one-hour stop, 15 pass (12 / 13 have no UI path: refused)
    std::int32_t pm = 0;          // 1 = departure hour + 12
    std::int32_t turn = 0;        // 1 = reverse at this stop
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
        f("stop", s.stop);
        f("departure", s.departure);
        f("pm", s.pm);
        f("turn", s.turn);
    }
};
struct ScheduleMonths {  // SPECIAL schedule: AT 0x23 month mask (bit m - 1 set = no run in month m)
    static constexpr std::string_view kName = "schedule_months";
    std::int32_t slot = 0;
    std::int32_t mask = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
        f("mask", s.mask);
    }
};

// Schedule window edits on the vehicle's stop list (transport.md 4.10, ui.md 16.4): the list is rebuilt by the route
// trace, the edit applied like the window's handler (router for the station, platform and delete edits).
struct ScheduleStop {
    static constexpr std::string_view kName = "schedule_stop";
    std::int32_t slot = 0;  // 0..29 trains, 30..49 and 52..61 buses
    std::int32_t edit =
        0;  // transport::StopEdit: 0 action, 1 time, 2 time_all, 3 remove, 4/5 platform up/down, 6 station
    std::int32_t row = 0;      // row of the list (time_all: the first visible row)
    std::int32_t value = 0;    // action 0..4, hour 0..23 or AS / SB record
    std::int32_t extend = -1;  // rows where VERLAENGERN inserted an empty row before the edit (bytes, 0xFF = none)
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
        f("edit", s.edit);
        f("row", s.row);
        f("value", s.value);
        f("extend", s.extend);
    }
};

// Name buttons of the schedule windows (AT 0x2E) and the station window (AS / SB 0x10): text_input writes 17 bytes
// (the text padded with zeros) and a zero after them, which for a station is the last-boarding hour 0x21 (quirk).
// Up to 20 characters packed four per field.
struct NameText {
    static constexpr std::int32_t kMaxLength = 17;
    std::int32_t length = 0;
    std::array<std::int32_t, 5> text{};
};
struct VehicleRename {
    static constexpr std::string_view kName = "vehicle_rename";
    std::int32_t slot = 0;
    NameText name{};
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
        f("length", s.name.length);
        f("t0", s.name.text[0]);
        f("t1", s.name.text[1]);
        f("t2", s.name.text[2]);
        f("t3", s.name.text[3]);
        f("t4", s.name.text[4]);
    }
};
struct StationRename {
    static constexpr std::string_view kName = "station_rename";
    std::int32_t bus = 0;  // 1 = bus stop (SB)
    std::int32_t station = 0;
    NameText name{};
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("bus", s.bus);
        f("station", s.station);
        f("length", s.name.length);
        f("t0", s.name.text[0]);
        f("t1", s.name.text[1]);
        f("t2", s.name.text[2]);
        f("t3", s.name.text[3]);
        f("t4", s.name.text[4]);
    }
};
// Packs `text` (game encoding, at most 17 bytes; longer is cut) and reads it back.
[[nodiscard]] NameText make_name_text(std::string_view text);
[[nodiscard]] std::string name_text(const NameText& n);

// --- construction (transport.md 3.8) ---
struct TrackDrag {  // straight drag of a track tool (454e:0006), the inputs the original reads
    static constexpr std::string_view kName = "track_drag";
    std::int32_t tool =
        0;  // transport::TrackTool: 0 rail, 1 road, 2/3 tunnel rail/road, 4/5 bridge rail/road, 6 monorail
    std::int32_t remove = 0;
    std::int32_t x = 0;  // cursor screen cell; the map cell at level L is (x, ys + 2L)
    std::int32_t ys = 0;
    std::int32_t view_level = 3;
    std::int32_t tunnel_level = 0;
    std::int32_t dir = -1;
    std::int32_t steps = 0;
    // Remake extra auto-connect on removal (transport.md 3.8.3b; Optionen): 1 = neighbours lose the side that led into
    // the removed cells (rail and road tool only). 0 = original.
    std::int32_t connect = 0;
    // Remake, Modern only (#400): the chosen build height of the rail and road tools (transport::DragRequest::height);
    // -1 = auto, the original's start level. Older records without the field keep -1.
    std::int32_t height = -1;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("tool", s.tool);
        f("remove", s.remove);
        f("x", s.x);
        f("ys", s.ys);
        f("view_level", s.view_level);
        f("tunnel_level", s.tunnel_level);
        f("dir", s.dir);
        f("steps", s.steps);
        f("connect", s.connect);
        f("height", s.height);
    }
};
struct TrackSlope {  // rail / road tool with a slope variant (454e:0b3c, 3.8.3): build or remove one slope
    static constexpr std::string_view kName = "track_slope";
    std::int32_t road = 0;
    std::int32_t variant = 1;  // 1..4: rising in direction 1, 3, 5, 7
    std::int32_t remove = 0;
    std::int32_t x = 0;  // cursor screen cell
    std::int32_t ys = 0;
    std::int32_t view_level = 3;
    // Remake extra auto-connect (transport.md 3.8.3a; Optionen): 1 = open a blocking end piece first. 0 = original.
    // The result's `index` then holds the ends opened (bit 0 low end, bit 1 top end), `amount` includes their cost.
    std::int32_t connect = 0;
    // Remake, Modern only (#401): the chosen build height (transport::SlopeRequest::height); -1 = auto, the original.
    std::int32_t height = -1;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("road", s.road);
        f("variant", s.variant);
        f("remove", s.remove);
        f("x", s.x);
        f("ys", s.ys);
        f("view_level", s.view_level);
        f("connect", s.connect);
        f("height", s.height);
    }
};
struct StationTool {  // station (tool 3) or bus stop (tool 8): build or remove (3.8.4b)
    static constexpr std::string_view kName = "station_tool";
    std::int32_t bus = 0;
    std::int32_t type = 0;  // T 0..7
    std::int32_t remove = 0;
    std::int32_t x = 0;  // cursor screen cell
    std::int32_t ys = 0;
    std::int32_t view_level = 3;
    // Remake extra station rails (transport.md 3.8.4d; SPIELREGELN): 1 = lay the missing straight rails first, as one
    // change. 0 = original. The result's `amount` then includes the rails, `code` stays the stage.
    std::int32_t rails = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("bus", s.bus);
        f("type", s.type);
        f("remove", s.remove);
        f("x", s.x);
        f("ys", s.ys);
        f("view_level", s.view_level);
        f("rails", s.rails);
    }
};
struct StationStage {  // EXPAND / REDUCE of the station window (3c1f:1232)
    static constexpr std::string_view kName = "station_stage";
    std::int32_t station = 0;
    std::int32_t expand = 1;
    std::int32_t view_level = 3;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("station", s.station);
        f("expand", s.expand);
        f("view_level", s.view_level);
    }
};
// Building tools 10..18, 22, 23 (transport.md 3.8.5): build or remove one building at the cursor cell.
struct BuildingPlace {
    static constexpr std::string_view kName = "building_place";
    std::int32_t tool = 10;
    std::int32_t variant = 0;
    std::int32_t group = 0;    // tool 18: tower group 0..2 (DS:0x0FDC)
    std::int32_t storeys = 0;  // tool 18: storeys 1..limit (0 = the table value)
    std::int32_t x = 0;        // cursor screen cell; the map cell at level L is (x, ys + 2L)
    std::int32_t ys = 0;
    std::int32_t view_level = 3;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("tool", s.tool);
        f("variant", s.variant);
        f("group", s.group);
        f("storeys", s.storeys);
        f("x", s.x);
        f("ys", s.ys);
        f("view_level", s.view_level);
    }
};
struct BuildingRemove {
    static constexpr std::string_view kName = "building_remove";
    std::int32_t tool = 10;
    std::int32_t variant = 0;
    std::int32_t group = 0;
    std::int32_t x = 0;
    std::int32_t ys = 0;
    std::int32_t view_level = 3;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("tool", s.tool);
        f("variant", s.variant);
        f("group", s.group);
        f("x", s.x);
        f("ys", s.ys);
        f("view_level", s.view_level);
    }
};
// Remake extra build_over (transport.md 3.8.5g): building_place that may replace single-cell buildings the player does
// not own, buying them at their market valuation and paying their removal. Not in the original: a game that uses it
// is marked remake-only. The game sends it while Shift is held and the Optionen extra is on.
struct BuildingReplace {
    static constexpr std::string_view kName = "building_replace";
    std::int32_t tool = 10;
    std::int32_t variant = 0;
    std::int32_t group = 0;
    std::int32_t storeys = 0;
    std::int32_t x = 0;
    std::int32_t ys = 0;
    std::int32_t view_level = 3;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("tool", s.tool);
        f("variant", s.variant);
        f("group", s.group);
        f("storeys", s.storeys);
        f("x", s.x);
        f("ys", s.ys);
        f("view_level", s.view_level);
    }
};
// Land tool 19 (transport.md 3.8.5f): the rectangle between the cursor at the button press and at the click.
struct LandBuy {
    static constexpr std::string_view kName = "land_buy";
    std::int32_t x0 = 0;
    std::int32_t ys0 = 0;
    std::int32_t x1 = 0;
    std::int32_t ys1 = 0;
    std::int32_t view_level = 3;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x0", s.x0);
        f("ys0", s.ys0);
        f("x1", s.x1);
        f("ys1", s.ys1);
        f("view_level", s.view_level);
    }
};
struct LandSell {
    static constexpr std::string_view kName = "land_sell";
    std::int32_t x0 = 0;
    std::int32_t ys0 = 0;
    std::int32_t x1 = 0;
    std::int32_t ys1 = 0;
    std::int32_t view_level = 3;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x0", s.x0);
        f("ys0", s.ys0);
        f("x1", s.x1);
        f("ys1", s.ys1);
        f("view_level", s.view_level);
    }
};
// Remake convenience: building_remove with the tool and variant whose building stands at map cell (x, y, level).
struct Demolish {
    static constexpr std::string_view kName = "demolish";
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t level = 3;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("level", s.level);
    }
};

// --- stock market (city-and-market.md 4.6) ---
struct SharesBuy {
    static constexpr std::string_view kName = "shares_buy";
    std::int32_t company = 0;
    std::int32_t quantity = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("company", s.company);
        f("quantity", s.quantity);
    }
};
struct SharesSell {
    static constexpr std::string_view kName = "shares_sell";
    std::int32_t company = 0;
    std::int32_t quantity = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("company", s.company);
        f("quantity", s.quantity);
    }
};

// Börse window (stock_window 518d:0278, ui.md 15.1, 8.4). Opening: the day-type and office-hours checks (no bank
// rate, no event flag), then the company list's recompute of the shares held and their value (518d:088c). Later
// redraws of the list during the visit recompute the same values: the game stands still and every trade recomputes.
struct StockOpen {
    static constexpr std::string_view kName = "stock_open";
    template <class Self, class F>
    static void fields(Self& /*self*/, F&& /*f*/) {}
};
// Closing: news 0x26 when the shares held are more than 5,000 below `held_at_open` (DS:0x1ABE read on opening).
// `trend_key` = 1: event 0x40 (an unshifted `@` key) came during the visit, which sets the market trend state
// DS:0x16C2 to 8 (518d:06d2, city-and-market.md 4.4). The window is modal and the clock stands still, so setting it
// at closing is the same as at the key press.
struct StockClose {
    static constexpr std::string_view kName = "stock_close";
    std::int32_t held_at_open = 0;
    std::int32_t trend_key = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("held_at_open", s.held_at_open);
        f("trend_key", s.trend_key);
    }
};

// --- windows with a simulation effect when opened (ui.md 8.4) ---
struct ReportOpen {  // Bericht (52c6:0006): balance_sheet_update runs once more, mid-day (economy.md 5)
    static constexpr std::string_view kName = "report_open";
    template <class Self, class F>
    static void fields(Self& /*self*/, F&& /*f*/) {}
};
struct SubsidiaryMarketOpen {  // Filialen (5388:0002): the market list 5388:1002 is rebuilt, with its RNG draws
    static constexpr std::string_view kName = "subsidiary_market_open";
    template <class Self, class F>
    static void fields(Self& /*self*/, F&& /*f*/) {}
};
struct GrowthOpen {  // Wachstum (531f:000c): city_blocks_rebuild 1bba:0182 (city-and-market.md 1.9)
    static constexpr std::string_view kName = "growth_open";
    template <class Self, class F>
    static void fields(Self& /*self*/, F&& /*f*/) {}
};

// Wachstum name fields (ui.md 14): the city name (AV 0x20, DS:0x1648) or the company name (AV 0x0E3E, DS:0x165E) in
// the game's character set, up to 16 characters packed four per field so the record stays integer-only.
struct SetName {
    static constexpr std::string_view kName = "set_name";
    static constexpr std::int32_t kMaxLength = 16;
    std::int32_t company = 0;  // 0 city, 1 company
    std::int32_t length = 0;   // characters, 1..16
    std::array<std::int32_t, 4> text{};
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("company", s.company);
        f("length", s.length);
        f("t0", s.text[0]);
        f("t1", s.text[1]);
        f("t2", s.text[2]);
        f("t3", s.text[3]);
    }
};
// Packs `name` (game encoding, at most 16 bytes; longer is cut) into a SetName command.
[[nodiscard]] SetName make_set_name(bool company, std::string_view name);
// The name a SetName carries.
[[nodiscard]] std::string name_text(const SetName& c);

// --- subsidiaries (city-and-market.md 3.5; ui.md 13) and Super Projects (super-projects.md 4; ui.md 16.5) ---
// The trade commands act on the market list of the last subsidiary_market_open (or new game). The Super Project
// commands are the input events of windows 55 / 56; a project not in state 0 ignores pick and ACCEPT (no message).
struct SubsidiaryBuy {
    static constexpr std::string_view kName = "subsidiary_buy";
    std::int32_t category = 0;  // row 0..20 of the Filialen list
    std::int32_t entry = 0;     // offer in the market list
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("category", s.category);
        f("entry", s.entry);
    }
};
struct SubsidiarySell {
    static constexpr std::string_view kName = "subsidiary_sell";
    std::int32_t category = 0;
    std::int32_t entry = 0;  // owned subsidiary k of the category (row of the VERK list)
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("category", s.category);
        f("entry", s.entry);
    }
};
// ANNEHMEN (button 0x3EA) in window 55 / 56 (4.5). build_over = 1: the remake extra sp_build_over (super-projects.md
// 12, not in the original; the game sends it while the Optionen extra is on): the buildings on the line that the
// extra may replace are bought and removed now, their price added to the total; a game that used it is marked
// remake-only.
struct SuperProjectStart {
    static constexpr std::string_view kName = "super_project_start";
    std::int32_t project = 0;  // 0 HGV (tool 25), 1 Schwebebahn (tool 26)
    std::int32_t build_over = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("project", s.project);
        f("build_over", s.build_over);
    }
};
// Direction button 1000 / 1001 (flag 0 / 1), then - when x >= 0 - a click on the reduced map whose 45 degree line
// starts at P = (x, y) (4.2: (0..127, 0), or (127 / 0, 1..120) for flag 0 / 1; transport::reduced_pick turns a
// cursor into P). Level rule, survey and cost lines as 4.3 / 4.4; a refused pick shows (0x16, 0x39). build_over = 1:
// the remake extra sp_build_over (super-projects.md 12): the level rule reads the line with the buildings the extra
// may buy cleared, and the result's amount includes their price.
struct SuperProjectPick {
    static constexpr std::string_view kName = "super_project_pick";
    std::int32_t project = 0;
    std::int32_t flag = 0;  // 0: d = 3, 1: d = 5
    std::int32_t x = -1;    // P; -1 = direction button only
    std::int32_t y = 0;
    std::int32_t build_over = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("project", s.project);
        f("flag", s.flag);
        f("x", s.x);
        f("y", s.y);
        f("build_over", s.build_over);
    }
};
// Window 55 / 56 drawn (opening): the HGV window raises news 0x2D in state 1 and 0x55 in state 2 (4.6).
struct SuperProjectOpen {
    static constexpr std::string_view kName = "super_project_open";
    std::int32_t project = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("project", s.project);
    }
};

// Remake tool ABREISSEN / DEMOLISH (Modern only, transport.md 3.8.5h, issue #81): at screen cell (x, ys) of the view
// level, the remove click of the player's own building there (any of its cells), or the buy-out and removal of a town
// building at the build-over price (city::building_demolish). A game that bought one out is marked remake-only.
struct BuildingDemolish {
    static constexpr std::string_view kName = "building_demolish";
    std::int32_t x = 0;
    std::int32_t ys = 0;
    std::int32_t view_level = 3;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("ys", s.ys);
        f("view_level", s.view_level);
    }
};

// Remake, Modern only (#133, transport.md 4.5a; rule switch tweak.player_portals): the flat straight rail piece at map
// cell (x, y, level) in the map's edge band becomes a map-edge portal 0x08 for a one-time fee, or (remove = 1, the rail
// tool's remove mode) the portal there becomes the straight piece of its line again for the fee / remove divisor. A
// game that used it is marked remake-only.
struct PortalBuild {
    static constexpr std::string_view kName = "portal_build";
    std::int32_t x = 0;  // map cell
    std::int32_t y = 0;
    std::int32_t level = 3;
    std::int32_t remove = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("y", s.y);
        f("level", s.level);
        f("remove", s.remove);
    }
};

// Remake, Modern (#200, transport.md 4.6a; rule switch tweak.freight_stop_control): the L / A (EN L / U) toggles of a
// freight train's timetable row. Sets whether train `slot` may load (1) and unload (1) material at AS record `stop`;
// both 1 = the original's automatic rule. Refused while the switch is off, for an empty slot and for passenger trains.
struct FreightStop {
    static constexpr std::string_view kName = "freight_stop";
    std::int32_t slot = 0;  // 0..29
    std::int32_t stop = 0;  // AS record 0..59
    std::int32_t load = 1;
    std::int32_t unload = 1;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("slot", s.slot);
        f("stop", s.stop);
        f("load", s.load);
        f("unload", s.unload);
    }
};

// --- game controls ---
struct SetSpeed {  // game speed 0..80 (DS:0x0FAA): pace only, never simulation results (main-loop.md "Game speed")
    static constexpr std::string_view kName = "set_speed";
    std::int32_t speed = 40;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("speed", s.speed);
    }
};
struct SetPause {  // the pause window: no ticks while paused (pace only)
    static constexpr std::string_view kName = "set_pause";
    std::int32_t paused = 1;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("paused", s.paused);
    }
};
struct SetFastForward {  // DS:0x0EC8: the action counter grows every tick, no cash milestones (rng.md, economy.md 11)
    static constexpr std::string_view kName = "set_fast_forward";
    std::int32_t on = 1;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("on", s.on);
    }
};
struct SetViewLevel {  // the active map window's level: town growth's cell_free reads it (city-and-market.md 1.11)
    static constexpr std::string_view kName = "set_view_level";
    std::int32_t level = 3;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("level", s.level);
    }
};

// Spielregeln / Patches page of a running Modern game (issue #148): one rule option (sim/rules.hpp) to a new value,
// acting from this step on. Refused in Classic, for an unknown option or value, for an option a running game never
// changes and while the game's state forbids the change (cmd::rule_lock). Not offered to mods (mod_command_names).
struct SetRule {
    static constexpr std::string_view kName = "set_rule";
    std::int32_t option = 0;  // sim::option_key(id); the JSON form and to_string() show the id
    std::int32_t value = 0;   // a switch 0 / 1, a number its value
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("option", s.option);
        f("value", s.value);
    }
};
[[nodiscard]] SetRule make_set_rule(std::string_view id, std::int32_t value) noexcept;

// Remake extra "reserve buildings" (transport.md 3.8.5i, issue #230; Optionen GEBÄUDE RESERVIEREN, the building tool
// with Alt held): the ghost of a building on land the player owns. Same fields as building_place; costs nothing and
// builds nothing; the site is blocked for material piles and the other building tools until a normal click builds it
// (building_place on the same site) or a removal (building_remove, building_demolish) takes the reservation away. A
// game that used it is marked remake-only.
struct BuildingReserve {
    static constexpr std::string_view kName = "building_reserve";
    std::int32_t tool = 10;
    std::int32_t variant = 0;
    std::int32_t group = 0;
    std::int32_t storeys = 0;
    std::int32_t x = 0;  // cursor screen cell; the map cell at level L is (x, ys + 2L)
    std::int32_t ys = 0;
    std::int32_t view_level = 3;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("tool", s.tool);
        f("variant", s.variant);
        f("group", s.group);
        f("storeys", s.storeys);
        f("x", s.x);
        f("ys", s.ys);
        f("view_level", s.view_level);
    }
};

// Remake, Modern only (#365, transport.md 3.8.5k): the demolish tool on a material pile at screen cell (x, ys) of the
// view level. remove = 0 moves the whole pile to the nearest free cell (city::goods_target), remove = 1 deletes it.
// Both are free and keep the pile's units; refused for a cell without a pile and, when moving, when no cell is free.
struct DemolishGoods {
    static constexpr std::string_view kName = "demolish_goods";
    std::int32_t x = 0;
    std::int32_t ys = 0;
    std::int32_t view_level = 3;
    std::int32_t remove = 0;
    template <class Self, class F>
    static void fields(Self& s, F&& f) {
        f("x", s.x);
        f("ys", s.ys);
        f("view_level", s.view_level);
        f("remove", s.remove);
    }
};

using Command =
    std::variant<BankOpen, LoanTake, LoanRepay, VehicleBuy, VehicleSell, VehiclePlace, VehicleRemove, VehicleReverse,
                 ScheduleSet, ScheduleMonths, TrackDrag, StationTool, StationStage, LandBuy, LandSell, Demolish,
                 SharesBuy, SharesSell, SetSpeed, SetPause, SetFastForward, SetViewLevel, TrackSlope, BuildingPlace,
                 BuildingRemove, ReportOpen, SubsidiaryMarketOpen, GrowthOpen, SubsidiaryBuy, SubsidiarySell,
                 SuperProjectStart, SetName, StockOpen, StockClose, ScheduleStop, VehicleRename, StationRename,
                 BuildingReplace, SuperProjectPick, SuperProjectOpen, BuildingDemolish, PortalBuild, SetRule,
                 FreightStop, BuildingReserve, DemolishGoods>;

[[nodiscard]] std::string_view name(const Command& c) noexcept;
// "loan_take amount=1000 term=2" for logs and journals; set_rule shows its option's id ("option=tweak.no_tax").
[[nodiscard]] std::string to_string(const Command& c);

// A command with its execution point: applied at step 6 of tick `tick` (= number of ticks completed before it).
// `free` = issued by the map editor: no affordability test, no booking, the same validity.
struct Issued {
    std::uint64_t tick = 0;
    bool free = false;
    Command command{};
};

// Flat serialisable form: name + named integer fields (every field of the command, in declaration order).
struct CommandRecord {
    std::string name{};
    std::vector<std::pair<std::string, std::int64_t>> fields{};
    bool operator==(const CommandRecord&) const = default;
};
[[nodiscard]] CommandRecord to_record(const Command& c);
// Missing fields keep their defaults. Unknown name or field, or a value outside i32 -> nullopt with `error` naming
// the problem.
[[nodiscard]] std::optional<Command> from_record(const CommandRecord& r, std::string& error);
// Names of all commands (documentation, CLI help).
[[nodiscard]] std::vector<std::string_view> command_names();
// The commands a mod's ui script may issue (oa4.commands): all but set_rule, the rules stay the player's choice.
[[nodiscard]] std::vector<std::string_view> mod_command_names();

}  // namespace oa4::sim::cmd
