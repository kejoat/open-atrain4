#pragma once
// The map accessors of the city rules as the original uses them (docs/spec/city-and-market.md 1.12): the readers
// have no range check - the cell offset wraps inside one 64 KB block holding MB, MR and MH back to back, so a cell
// just outside the map reads a neighbouring row or another layer - while the setters refuse cells outside 0..127.

#include <cstddef>
#include <cstdint>

#include "oa4/sim/transport/map_layers.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim::city {

struct City;

// Byte read for memory beyond the EMS page frame (1.12): the MR reads of rows -1/-2 land at F000:3E00..3FFF, which
// is 0 in DOSBox Staging (the reference; other DOS set-ups may differ). Paris, station (75, 6): a candidate at y = -1.
inline constexpr std::uint8_t kBeyondFrame = 0x00;
// The 64 KB block of the reference set-up (1.12): MB at 0x0000, MR (little-endian words) at 0x4000, MH at 0xC000;
// offsets >= 0x10000 lie beyond the frame.
[[nodiscard]] std::uint8_t frame_byte(const transport::MapLayers& map, std::uint32_t offset);
// MB byte and MR word of cell (x, y) through the 16-bit offset of the layer's far pointer (wrapping, no range check).
[[nodiscard]] std::uint8_t mb_read(const transport::MapLayers& map, int x, int y);
[[nodiscard]] std::uint16_t mr_read(const transport::MapLayers& map, int x, int y);
// Cell type 0..1023 of the aliased reads (MB + MR bits 12-13).
[[nodiscard]] unsigned type_read(const transport::MapLayers& map, int x, int y);
// DB[i] for i = type * 16 + level up to 16,383: past DB the original reads DC (u16 little-endian) and then DR, which
// follow it in segment 5c31 (maps.md: DB 0x1D46, DC 0x3D46, DR 0x4946).
[[nodiscard]] std::uint8_t db_read(const transport::MapLayers& map, std::size_t i);

// Cell sprite / track sprite / land class (MR bits 10-11) through the aliased reads; 0xFF outside the level range.
[[nodiscard]] std::uint8_t sprite_at(const transport::MapLayers& map, int x, int y, int level);
[[nodiscard]] std::uint8_t track_at(const transport::MapLayers& map, int x, int y, int level);
[[nodiscard]] int landclass_at(const transport::MapLayers& map, int x, int y);

// MA byte of cell (x, y) as the growth routines address it (1bba:24ca / 25a0, cell_free): the offset y*128 + x from
// MA (5c31:971C) without a range check. Below the map (rows -1/-2) it lands in AT (vehicle records 47..51, read and
// written there) or in the MR far pointer 5c31:9718 (the reference set-up's E400:0000; writes skipped, the original
// would corrupt its pointer). Above the map (row 128) it lands in the far variables 5c31:D71C..D79C: the MB / MH far
// pointers (read as the reference set-up's bytes, writes skipped like the MR pointer), the outside A-IV holder D728
// (the City overloads read and write it), the BIOS tick base and other bytes that are not modelled (read 0, writes
// skipped with a warning).
[[nodiscard]] std::uint8_t ma_read(const transport::Network& net, int x, int y);
void ma_write(transport::Network& net, int x, int y, std::uint8_t value);
[[nodiscard]] std::uint8_t ma_read(const City& city, int x, int y);
void ma_write(City& city, int x, int y, std::uint8_t value);

// The cell setter (1f6e:00aa, 1.12; transport::MapLayers::set_cell_sprite). False (nothing changed) for a cell outside
// 0..127 (the original returns -2: unlike the readers, the setters check the range), outside levels 0..15 or with a
// full catalogue.
bool set_sprite(transport::MapLayers& map, int x, int y, int level, std::uint8_t sprite);
// The track setter (transport::MapLayers::set_track_sprite), with the same range check.
bool set_track(transport::MapLayers& map, int x, int y, int level, std::uint8_t sprite);

}  // namespace oa4::sim::city
