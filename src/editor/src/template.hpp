#pragma once
// The blank map template (owner decision E4 (a), design 4.9/4.10): synthesized from the spec, no byte of an original
// map inside.

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "oa4/save/save_set.hpp"
#include "oa4/sim/transport/map_layers.hpp"

namespace oa4::editor::detail {

// Flat ground at level 3 (corners 12 = level 3, maps.md "Heights"): every cell has type 1 = soil 0x36 on levels 0..2
// and ground sprite 0x00 on level 3; type 0 stays the void row; no track (entry 0 = all 0xFF); DC recounted.
void blank_layers(sim::transport::MapLayers& map);

// Writes the blank layers and empty AT/AS/SB/AP/PB into `set` (13 files).
void write_blank_map(save::SaveSet& set);

// A blank AV.DAT: scenario number = profile, the name, date 1 April year 1 (new game overwrites it anyway, saves.md
// 11), both map windows at the map centre with the deepest level 15, the window geometry the spec documents for Berlin,
// economy index and reference index 100; every other field 0 (open fields: to confirm in DOSBox, M9.13).
[[nodiscard]] std::vector<std::uint8_t> blank_av(unsigned profile, std::string_view name);

// Clears the content fields of an AV image (E4 b): the subsidiary table (counters, last year, cells, counts per
// category). Scenario fields, loans and the rest stay.
void clear_av_content(std::vector<std::uint8_t>& av);

// Writes `name` into AV 0x0020 (16 characters, space padded).
void write_av_name(std::span<std::uint8_t> av, std::string_view name);

}  // namespace oa4::editor::detail
