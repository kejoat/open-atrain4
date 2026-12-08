#pragma once
// The Super Projects HGV (p = 0) and Schwebebahn (p = 1), docs/spec/super-projects.md: the dialog's reduced-map pick
// (4.2), the level rule (4.3), the survey and the i16 cost lines (4.4), ACCEPT (4.5), the build tick and step (5),
// completion (6) and the line guard of the rail tools (7). Pure functions over the Network and the GameState records;
// the game's dialog, the editor's replay and the main-map placement extra all use them, so every path builds the
// same line. Money and news are left to the callers (commands/execute.cpp): the functions here report what the
// original would book or show.

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "oa4/sim/currency.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim::transport {

inline constexpr int kProjectHgv = 0;
inline constexpr int kProjectSchwebebahn = 1;
// Slot and train model of a finished project (6).
inline constexpr unsigned kProjectSlot[kSuperProjects] = {50, 51};
inline constexpr std::uint8_t kProjectModel[kSuperProjects] = {53, 54};
// Price per cost point: 2,500 / 3,750 in DM; the editions' own values come from currency.hpp (#274).
[[nodiscard]] std::int32_t project_multiplier(int project, Currency currency = Currency::dm) noexcept;
// Reduced map of the dialog (4.2): screen origin, 255 x 121 pixels, rows 6..126.
inline constexpr int kReducedMapX = 25;
inline constexpr int kReducedMapY = 70;
inline constexpr int kReducedMapW = 255;
inline constexpr int kReducedMapH = 121;
inline constexpr int kReducedMapFirstRow = 6;
// Messages (show_message a, b) of the dialog.
inline constexpr Message kProjectUnsuitable{.a = 0x16, .b = 0x39};
// News of the HGV window (4.6).
inline constexpr unsigned kNewsHgvBegins = 0x2D;
inline constexpr unsigned kNewsHgvDone = 0x55;

// Direction d of a flag: 0 -> 3, 1 -> 5.
[[nodiscard]] constexpr int project_dir(int flag) noexcept {
    return flag == 0 ? 3 : 5;
}

// The 45 degree diagonal through the cursor (u, w) = (mouse - (25, 70)) on the reduced map (4.2), in reduced-map
// pixels: start (0..254, 0..120) and end. nullopt outside 0 <= u < 255, 0 <= w < 121.
struct ReducedLine {
    int sx = 0;
    int sy = 0;
    int ex = 0;
    int ey = 0;
};
[[nodiscard]] std::optional<ReducedLine> reduced_line(int flag, int u, int w) noexcept;
// P of a pick at that cursor: ((start x) / 2, start y).
[[nodiscard]] std::optional<Cell> reduced_pick(int flag, int u, int w) noexcept;
// True for a P the dialog can produce for `flag`: (0..127, 0), or (0, 1..120) for flag 1 / (127, 1..120) for flag 0.
[[nodiscard]] bool valid_pick_point(int flag, int px, int py) noexcept;
// The start cell S = (P.x, P.y + 6) and back.
[[nodiscard]] constexpr Cell start_of(int px, int py) noexcept {
    return {.x = px, .y = py + kReducedMapFirstRow};
}
// The pick whose line passes through cell C (SP.4 main-map placement, 9): walk back from C against d to the first
// allowed start position. nullopt when C is on rows 0..5 or 127 or the walk leaves the map first.
[[nodiscard]] std::optional<Cell> pick_through_cell(const Tables& tables, int flag, int x, int y);

// The blocked test 4fa9:0600 at level l (a DB sprite or a track piece at l, or MA != 0 with ground + (MA & 8) > l);
// cells outside the map are free.
[[nodiscard]] bool project_blocked(const Network& net, int x, int y, int level);
// Terrain class 5051:11b4 from the land class of the ground sprite: 0 water, 1 open ground, 2 / 3 other land, 4
// buildings, stations, towers (never crossed), -1 others.
[[nodiscard]] int project_terrain_class(const Network& net, int x, int y);
// The cells of the line of pick P (flag): S, then its successors along d until the map edge (at most 128 steps) -
// the cells line_free and the build step test.
[[nodiscard]] std::vector<Cell> project_cells(const Tables& tables, int flag, int px, int py);
// line_free (5051:0312): true when the line from S along d is free at level l (4.3).
[[nodiscard]] bool project_line_free(const Network& net, int d, int sx, int sy, int level);
// The project level (5051:02be): 3, 4, or -1 (refused).
[[nodiscard]] int project_level(const Network& net, int flag, int sx, int sy);

// Survey 5051:0d38 from P along d (4.4): cells n, land price sum and terrain sum (i32; the cost lines use the low
// words).
struct ProjectSurvey {
    std::int32_t n = 0;
    std::int32_t land = 0;
    std::int32_t terrain = 0;
};
[[nodiscard]] ProjectSurvey project_survey(const Network& net, int flag, int px, int py);
// Cost lines of a survey (low words) and the booked total; `wide` = fix.construction.super_project_cost.
[[nodiscard]] ProjectCost project_cost(int project, const ProjectSurvey& s, bool wide = false,
                                       Currency currency = Currency::dm) noexcept;
// Total of a record's stored lines: (i16 sum) x multiplier, negative above 32,767 (quirk 2); with `wide` the lines
// are read as u16 and summed in 32 bits.
[[nodiscard]] std::int32_t project_total(int project, const SuperProject& r, bool wide = false,
                                         Currency currency = Currency::dm) noexcept;

// --- the dialog (4.2 - 4.5) ---

// Direction buttons 1000 / 1001: the flag of a project in state 0 (ignored in other states). False when ignored.
bool project_set_direction(GameState& state, int project, int flag);
// A click on the reduced map with pick point P (4.3, 4.4) for a project in state 0. Returns the message shown
// (kProjectUnsuitable for a refused pick, none otherwise); nothing at all happens in other states. `level_net`: the
// network the level rule reads instead of `net` (the remake extra sp_build_over: a copy with the line's bought
// buildings cleared, 12); the survey always reads `net`.
struct PickResult {
    bool handled = false;  // false: the project is not in state 0 (the handler ignores input)
    bool accepted = false;
    Message message{};
};
PickResult project_pick(const Network& net, GameState& state, int project, int px, int py,
                        const Network* level_net = nullptr);
// ACCEPT (4.5) up to the affordability test: what the original would do with the current words.
enum class AcceptStep : std::uint8_t {
    ignored,    // state != 0
    duplicate,  // same direction and P as the other project: message (0x16, 0x39)
    afford,     // cash_check_afford(total); then L > 0: booking and state 1, else message (0x16, 0x39)
};
struct AcceptPlan {
    AcceptStep step = AcceptStep::ignored;
    std::int32_t total = 0;
};
// `wide`: the total of fix.construction.super_project_cost.
[[nodiscard]] AcceptPlan project_accept_plan(const GameState& state, int project, bool wide = false,
                                             Currency currency = Currency::dm);
// What ACCEPT books (4.5, 12; issue #79): the record's total plus the price of the buildings the extra sp_build_over
// buys (`bought`: at least one). The original - vanilla lines (`wide` off), nothing bought - books its total as it is,
// a negative one included (quirk 2: a credit). Every remake path never credits: a negative part gives nullopt (ACCEPT
// refuses with the original's message 0x16, 0x39), and the sum is taken in 64 bits and saturates at INT32_MAX, above
// the cash cap of 2,000,000,000 units, so cash_check_afford refuses it with the original's message (0x21, 0x0C).
[[nodiscard]] std::optional<std::int32_t> project_charge(std::int32_t total, bool wide, bool bought,
                                                         std::int64_t buy_out) noexcept;

// --- construction (5) ---

// The build step 5051:0ede on head H (in/out) at level L: 1 edge reached, 0 one cell built, -1 blocked.
int project_build_step(Network& net, int project, int flag, int& hx, int& hy, int level);
// Completion 5051:1250 (6): portals at S and H on L + 1 and the slot 50 / 51 train record.
void project_complete(Network& net, int project, const SuperProject& r);
// Modern run (#142): a Super Project pillar on level 3 of (x, y) - piece 0x37 there and up to the guideway over a
// pillar (0x64 / 0x65); road-bridge pillars (also 0x37) end under a road piece and do not count.
[[nodiscard]] bool project_pillar(const Network& net, int x, int y);
// Modern run (#142): removes such a pillar (the support pieces 0x37 / 0x0F below the guideway, from the top down to
// the first other piece) and turns the guideway into the one without a pillar (0x66 / 0x67). False without one.
bool remove_project_pillar(Network& net, int x, int y);
// Main-loop steps 14 / 15 (5.1): Mon-Fri, Schwebebahn at 15:00 sub-tick 21, HGV at 16:00 sub-tick 55. Returns the
// project that finished in this tick (-1 none). Modern run (net.rules.modern_construction, super-projects.md 13): the
// step puts no supports on the cells of the port ships' lanes (city::ship_lanes).
int project_tick(Network& net, GameState& state);

// Editor replay (super-projects.md 9): from H = S, run the build step `cells` times (or to the edge when cells < 0);
// a blocked cell ends the replay. Returns the cells built; when the step reports the edge and `complete`, the record
// becomes state 2 with its completion.
struct ReplayResult {
    int built = 0;
    bool edge = false;     // the step returned 1
    bool blocked = false;  // the replay stopped on a blocked cell
};
ReplayResult project_replay(Network& net, SuperProject& r, int project, int cells);
// The line of a pick as it stands once finished (#32, the SP.4 ghost; call it on a copy): the build step from S to the
// edge with the test of its step 3 left out, so it builds on past the cells where the game's step would wait now
// (blocked, MA != 0, the start-cell rule), then the completion (6). Those cells keep their track pieces as they are
// (the obstacle stays in the picture); everything else is what the build ticks write. `blocked`: such cells exist.
// `ships`: in a Modern run (net.rules.modern_construction) the cells of their lanes get no supports, as in the build
// tick (13).
ReplayResult project_finished_line(Network& net, int project, int flag, int px, int py, int level,
                                   const Ships* ships = nullptr);

// Line guard 454e:175a for a rail-tool write at (x, y, level) (7): true = refused. Uses the stored L and P of both
// projects in every state, like the original.
[[nodiscard]] bool project_line_guard(const Network& net, const GameState& state, int x, int y, int level);

// SP.4 / editor preview of a pick (pure): the line from S to the edge with per-cell validity at L and L + 1.
struct PreviewCell {
    int x = 0;
    int y = 0;
    bool blocked_l = false;   // fails the level test at the chosen level (red)
    bool blocked_l1 = false;  // at the track level
    bool stall = false;       // passes the level test but would stop the build step (MA != 0 / start-cell rule)
};
struct PickPreview {
    int level = -1;  // project_level; -1 = refused
    // The level the cells were tested at: L, or for a refused pick 3 or 4 (the levels the rule tries), whichever runs
    // farther before its first failing cell (the ghost draws the line there).
    int cell_level = 3;
    Cell start{};
    std::vector<PreviewCell> cells;
    ProjectSurvey survey{};
    ProjectCost cost{};
};
[[nodiscard]] PickPreview project_preview(const Network& net, int project, int flag, int px, int py);

}  // namespace oa4::sim::transport
