#pragma once
// New maps from mods (M8.5, design docs/design/mod-api.md section 7; player docs docs/modding/assets.md): a folder
// maps/<folder>/ in a mod with the original map file set (MB.DAT ... AV.DAT) and a map.json:
//
//   { "name": { "de": "Neustadt", "en": "New Town" }, "description": { "de": "...", "en": "..." }, "scenario": 1 }
//
// `name` needs at least one of de/en (at most kMaxMapNameLength characters of the game font); `description` is
// optional; `scenario` (1..10, default 1) picks the original's start rules for the outside A-IV holder and share count
// (save::start_new_game). The folder must not be named MAPnn (reserved for the original maps). All files of a map come
// from the one mod layer that has its map.json (the topmost one when two mods use the same folder name).
//
// Rejected (logged at WARN in module "mods" with mod, folder and reason, D5): a bad map.json, a reserved folder name,
// and any map file whose size and SHA-256 equal a known original map file (data/editions/*.tsv): mods ship their own
// maps only. File sizes and the map validator (save::file_specs, world::MapData) are applied by the game (src/app),
// which knows the formats. Maps are game content (D3): they come from the mods recorded for the game.

#include <cstddef>
#include <cstdint>
#include <map>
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

// `originals` = nullptr skips the original-file check (tests only).
[[nodiscard]] ModMapScan find_mod_maps(const content::Vfs& vfs, const OriginalFiles* originals);

}  // namespace oa4::mods
