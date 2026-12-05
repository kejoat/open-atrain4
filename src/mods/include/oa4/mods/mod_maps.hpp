#pragma once
// New maps from mods (M8.5, design docs/design/mod-api.md section 7; player docs docs/modding/assets.md): a folder
// maps/<folder>/ in a mod with the original map file set (MB.DAT ... AV.DAT) and a map.json:
//
//   { "name": { "de": "Neustadt", "en": "New Town" }, "description": { "de": "...", "en": "..." }, "scenario": 1,
//     "remake_only": { "start_cash": 5000000, "start_date": { "year": 3, "month": 1, "day": 1 } } }
//
// `name` needs at least one of de/en (at most kMaxMapNameLength characters of the game font); `description` is
// optional; `scenario` (1..10, default 1) picks the original's start rules for the outside A-IV holder and share count
// (save::start_new_game); `remake_only` (optional, written by the map editor, map-editor.md E6) holds the start cash
// (units of 10 DM, 0..2,000,000,000) and start date (year 1..999) only the remake honours. The folder must not be named
// MAPnn (reserved for the original maps). All files of a map come from the one mod layer that has its map.json (the
// topmost one when two mods use the same folder name).
//
// Rejected (logged at WARN in module "mods" with mod, folder and reason, D5): a bad map.json, a reserved folder name,
// and any map file whose size and SHA-256 equal a known original map file (data/editions/*.tsv): mods ship their own
// maps only. File sizes and the map validator (save::file_specs, world::MapData) are applied by the game (src/app),
// which knows the formats. Maps are game content (D3): they come from the mods recorded for the game.

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/content/vfs.hpp"
#include "oa4/mods/package.hpp"

namespace oa4::mods {

inline constexpr std::size_t kMaxMapNameLength = 24;  // characters that fit a row of the new-game list

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ModMap {
    std::string mod{};                                 // layer id
    std::string layer{};                               // layer label
    std::string folder{};                              // as spelled in the mod
    std::map<std::string, std::string> name{};         // lang -> game encoding
    std::map<std::string, std::string> description{};  // lang -> UTF-8
    unsigned scenario = 1;
    std::optional<std::int32_t> start_cash{};                  // remake_only.start_cash
    std::optional<std::array<unsigned, 3>> start_date{};       // remake_only.start_date: year, month, day
    std::map<std::string, std::vector<std::uint8_t>> files{};  // upper-case file name -> content (map.json excluded)

    // The name in `lang`, else the other language's.
    [[nodiscard]] std::string name_in(std::string_view lang) const;
};

struct MapRejection {
    std::string layer{};
    std::string folder{};
    std::string reason{};
};

struct ModMapScan {
    std::vector<ModMap> maps{};  // sorted by folder (upper case)
    std::vector<MapRejection> rejected{};
};
// NOLINTEND(readability-redundant-member-init)

// Parses a map.json into `map` (name, description, scenario, remake-only start values). Returns the problem, or
// nullopt when it is valid. Used by find_mod_maps and by the editor's package import.
[[nodiscard]] std::optional<std::string> read_map_json(std::span<const std::uint8_t> bytes, ModMap& map);

// `originals` = nullptr skips the original-file check (tests only).
[[nodiscard]] ModMapScan find_mod_maps(const content::Vfs& vfs, const OriginalFiles* originals);

}  // namespace oa4::mods
