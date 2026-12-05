#pragma once
// Helpers shared by the track tools (track_build.cpp) and the station tool (station_build.cpp): the supports routine
// 2142:0e7a with the tool classes it distinguishes (transport.md 3.8.2b).

#include <cstdint>

#include "oa4/sim/transport/network.hpp"

namespace oa4::sim::transport::detail {

// Tool classes of supports(): the real track tools and the station pseudo tools of the row stamping (3.8.4a; their
// track rows use the rail tool).
enum class Builder : std::uint8_t { rail, road, monorail, bridge_rail, bridge_road, tunnel, station };

// Sprite class of cell_free (2142:09b2): sprite 0..6 -> 1, 0xB3 -> 2, 0xBC -> 3, 0xBD -> 4, 0xFF -> 5, 0x36 -> 6,
// else 0 (not buildable).
[[nodiscard]] int buildable_class(std::uint8_t sprite) noexcept;

// Pillar-free level (2142:0dfe): no track piece and - bridge tools: DB sprite 0x34 or 0xFF; others: a buildable sprite.
[[nodiscard]] bool pillar_free(const Network& net, Builder b, int x, int y, int level);

// supports(x, y, L, remove) (2142:0e7a) with support piece `piece` (-1 = none); `drag_cells` is the running count of
// the drag (bridge pillars). Returns 0, or -1 when the cell is refused.
int supports(Network& net, Builder b, int piece, int x, int y, int level, bool remove, std::uint16_t drag_cells);

}  // namespace oa4::sim::transport::detail
