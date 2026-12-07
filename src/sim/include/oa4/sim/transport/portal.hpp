#pragma once
// Player-built map-edge portals (remake, Modern only, issue #133; docs/spec/transport.md 4.5a). The original has no
// tool for them: only the shipped maps (and the Super Projects) put the portal piece 0x08 on the map. With the rule
// switch tweak.player_portals in a Modern run (RuleOptions::modern_construction) a flat straight rail piece in the
// map's edge band (at the top and bottom widened to the outermost rows the view shows, in_portal_band) whose line
// leaves the map can become a portal for a one-time fee; trains then use it exactly like a
// map portal (4.5: drain, wait outside by city size, passengers, freight swap). The rail tool's remove mode takes a
// portal away again and leaves the straight piece of its line.

#include <cstdint>
#include <optional>
#include <string_view>

#include "oa4/sim/game_state.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim::transport {

inline constexpr std::uint8_t kPortalPiece = 0x08;  // kind -1 (3.1)
// The two outermost columns and rows: the shipped maps have their portals there (also at x = 126).
inline constexpr int kEdgeBand = 2;
// The last screen row the camera limits can bring into view (docs/spec/formats/maps.md "Camera limits": map pixels
// y 0 .. 911, the middle of row 114, at every view size). A piece at level L is drawn on screen row y - 2L.
inline constexpr int kLastScreenRow = 114;

// The switch is on and the run is Modern.
[[nodiscard]] bool player_portals_on(const RuleOptions& rules) noexcept;
// The map's edge band (x or y 0, 1, 126, 127).
[[nodiscard]] bool in_edge_band(int x, int y) noexcept;
// Where a player portal may stand at `level`: the edge band, widened at the top and the bottom to the two outermost
// screen rows the view can show of that level (screen rows 0, 1 and 113, 114, i.e. y <= 2L + 1 and y >= 113 + 2L).
// The rows y 0, 1 and 126, 127 themselves are drawn on screen rows -2L .. and 126 - 2L .., which the camera never
// shows at most levels, so a line could not be dragged there (#133, owner decision 2026-12-07).
[[nodiscard]] bool in_portal_band(int x, int y, int level) noexcept;

// One-time fee in units of 10 DM: tweak.player_portals.amount + size_class x tweak.player_portals.class.amount (size
// class DS:0x1674, 0..4), saturating.
[[nodiscard]] std::int32_t portal_fee(const RuleOptions& rules, unsigned size_class) noexcept;
// Removing a portal costs the fee / construction.remove_divisor, like every removal of the construction tools.
[[nodiscard]] std::int32_t portal_removal_fee(const RuleOptions& rules, unsigned size_class) noexcept;

// The axis of a portal at (x, y, L): 1 (the line runs in directions 1 / 5, straight piece 0x41, tunnel mouth 0x45) or 3
// (directions 3 / 7: 0x43, 0x47), from the first neighbour in direction 1, 3, 5, 7 that holds a track piece; failing
// that, the first one that holds another portal (the shipped maps chain them across the band). -1: none.
[[nodiscard]] int portal_axis(const Network& net, int x, int y, int level);

enum class PortalCheck : std::uint8_t {
    ok,
    disabled,      // tweak.player_portals off or not a Modern run
    outside,       // outside the portal band (in_portal_band) or the levels 0..11
    not_straight,  // build: the piece is no flat straight rail piece along an axis (0x41, 0x43)
    no_exit,       // build: the line does not leave the map inside the portal band
    station,       // the cell belongs to a train station
    vehicle,       // a vehicle stands on the cell
    no_portal,     // remove: the piece is no portal
};
[[nodiscard]] std::string_view portal_check_name(PortalCheck c) noexcept;

// Whether the piece at map cell (x, y, L) may become a portal, and whether the portal there may be removed.
[[nodiscard]] PortalCheck check_portal_build(const Network& net, int x, int y, int level);
[[nodiscard]] PortalCheck check_portal_remove(const Network& net, int x, int y, int level);

struct PortalResult {
    PortalCheck check = PortalCheck::ok;
    Message refusal{};            // the message of a refusal (none for ok, disabled and the cash)
    bool refused_cash = false;    // cash_check_afford(price) refused (message 0x0C); nothing changed
    bool catalogue_full = false;  // (0x23, 0xD1): no free track catalogue entry; nothing changed
    std::int32_t price = 0;       // fee or removal fee
    std::int32_t booked = 0;
    [[nodiscard]] bool ok() const noexcept { return check == PortalCheck::ok && !refused_cash && !catalogue_full; }
};

// Builds (the straight piece becomes 0x08) or removes (the portal becomes the straight piece of its axis, or nothing
// when it has none) the portal at (x, y, L) and books the price as a rail construction expense (category 0). `free`
// (editor, replays of free commands): no affordability test, no booking. A booked change sets
// Network::player_portals_used (the save's "remake_extras": ["player_portals"]).
PortalResult portal_build(Network& net, GameState& state, int x, int y, int level, bool remove, bool free);

// The cell a successful rail drag from map cell `start` to `end` at `level` offers as a portal: `end` when it passes
// check_portal_build, else `start`; nullopt for none (also when the switch is off).
struct PortalSite {
    int x = 0;
    int y = 0;
    int level = 0;
    bool operator==(const PortalSite&) const = default;
};
[[nodiscard]] std::optional<PortalSite> drag_portal_site(const Network& net, Cell start, Cell end, int level);

}  // namespace oa4::sim::transport
