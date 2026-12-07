#pragma once
// The remake-only catalogue extension (roadmap M9.16, docs/spec/formats/saves.md 13, ADR 0006, map-editor.md E7).
//
// With tweak.unlimited_catalogue the cell catalogue (DB) may grow beyond the 512 rows of DB.DAT. A map or save that
// needs more rows keeps the original's files for everything that fits (MB, MR bit 12, the first 512 DB rows, DC of
// them) and stores the rest in OPENA4.JSON under "catalogue": the rows 512.. and the high part of every cell's type.
// Such a set is clearly remake-only: SaveSet::write stores AV.DAT with the scenario word 0, so the original lists the
// slot as empty (saves.md 2.5) instead of misreading the map, and the sidecar keeps the real number; SaveSet::read puts
// it back. A map that fits 511 stacks is always written as plain original files (compacted first if needed).
//
//   save::store_map_layers(net.map, set);                   // vanilla files, or vanilla files + extension
//   if (auto why = save::load_map_layers(set, net.map, rules.tweak.unlimited_catalogue)) throw Error(*why);

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/save/json.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/transport/map_layers.hpp"

namespace oa4::save {

inline constexpr std::string_view kCatalogueKey = "catalogue";  // OPENA4.JSON top-level key
inline constexpr std::int64_t kCatalogueFormat = 1;             // bump when the object's layout changes

struct CatalogueExtensionInfo {
    std::size_t rows = 0;   // DB rows incl. the 512 of DB.DAT
    unsigned scenario = 0;  // the scenario number AV.DAT hides (0 = not recorded yet)
};
// The extension a set carries (from its sidecar), or nullopt for a set of the original's format.
[[nodiscard]] std::optional<CatalogueExtensionInfo> catalogue_extension(const SaveSet& set);
// Same for a folder (reads only OPENA4.JSON; for slot lists and the DOSBox copy guard).
[[nodiscard]] std::optional<CatalogueExtensionInfo> catalogue_extension(const std::filesystem::path& folder);

// The "catalogue" object of `map` (needs map.extended()): format, rows, db (hex rows 512..) and mx (128 hex lines).
[[nodiscard]] Json catalogue_to_json(const sim::transport::MapLayers& map);

// Writes the seven layer files (MB, MR, MH, MA, DB, DR, DC) of `map` into `set`. An extended map is compacted on a copy
// first; when it still needs more than 512 rows, the extension goes into the sidecar (remake_only), DC.DAT gets the
// recount and true is returned. Otherwise any old extension is removed from the sidecar and false is returned. The
// piece layer (kPieceLayerKey, below) is written or removed in the same call.
bool store_map_layers(const sim::transport::MapLayers& map, SaveSet& set);

// Reads the seven layer files and the extension of `set` into `map`. nullopt on success; else why (the file sizes are
// wrong, the extension is malformed or newer, or the set needs the unlimited catalogue and `allow_unlimited` is false:
// "remake-only map ..."). An extended set is recounted (its counts are derived) and turns map.unlimited_catalogue on.
// Then the piece layer, if the sidecar has one (piece_layer_from_json; map.pieces is empty otherwise).
[[nodiscard]] std::optional<std::string> load_map_layers(const SaveSet& set, sim::transport::MapLayers& map,
                                                         bool allow_unlimited);

// --- the piece layer of freely placed buildings (tweak.free_building_placement, issue #195, saves.md 15) ---
//
// OPENA4.JSON "piece_layer": {"format": 1, "cells": [[x, y, level, su, sv], ...]}, one array per cell with an entry
// (MapLayers::pieces, core/piece_layer.hpp). Written by store_map_layers whenever the map has entries (it also lists
// kFreePlacementExtra in "remake_extras" and marks the sidecar remake-only), removed when none are left; read by
// load_map_layers after the layer files and the catalogue extension. A set without the key is the original's format.
inline constexpr std::string_view kPieceLayerKey = "piece_layer";
inline constexpr std::int64_t kPieceLayerFormat = 1;  // bump when the object's layout changes
inline constexpr std::string_view kFreePlacementExtra = "free_building_placement";  // its "remake_extras" id
// The "piece_layer" object of `map` (its cells in row order).
[[nodiscard]] Json piece_layer_to_json(const sim::transport::MapLayers& map);
// Replaces map.pieces with the object's entries. nullopt on success; else why (not an object, no format, a newer
// format, no "cells"). A cell that is malformed, out of range, or whose map cell does not hold a multi-cell building
// id (0xA8..0xBF) at its level is skipped with a message in `problems` and a warning in the log.
[[nodiscard]] std::optional<std::string> piece_layer_from_json(const Json& json, sim::transport::MapLayers& map,
                                                               std::vector<std::string>* problems = nullptr);

// --- the original's empty slot (saves.md 13, 15) ---
//
// A set with the catalogue extension or a piece layer is hidden from the original: SaveSet::write stores AV.DAT with
// scenario word 0 (the original lists the slot as empty and never loads it) and records the real number as "scenario"
// in each of these objects; SaveSet::read puts it back.
// The OPENA4.JSON objects that hide the scenario: "catalogue" and "piece_layer".
[[nodiscard]] std::array<std::string_view, 2> hiding_keys() noexcept;
// The sidecar has one of them (an object).
[[nodiscard]] bool hides_scenario(const Sidecar& sc) noexcept;
// The scenario number one of them records (1..65535), 0 = none.
[[nodiscard]] unsigned hidden_scenario(const Sidecar& sc) noexcept;

// "<what> uses the unlimited cell catalogue (N stacks; the original holds 511) ...": the refusal text for vanilla mode.
[[nodiscard]] std::string unlimited_refusal(std::string_view what, const CatalogueExtensionInfo& info);

}  // namespace oa4::save
