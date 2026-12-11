#pragma once
// The player's own game data as the game needs it: which folder holds the game files (A4.FMT, pictures, fonts,
// sprites, palettes, texts), the unpatched executable (map view tables, cursor, clock names) and the maps MAP01..MAP10
// of every imported edition.
// Works on an imported data folder (docs/installer.md: <root>/editions/<id>/files/HD/..., .../files/MAPnn) and on a
// plain game folder (e.g. a DOSBox install). Nothing is ever written there.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "data_set.hpp"  // oa4::viewer::DataSet (src/viewer, shared data-folder scan)
#include "oa4/app/texts.hpp"
#include "oa4/mods/mod_maps.hpp"
#include "oa4/save/new_game.hpp"
#include "oa4/save/save_set.hpp"

namespace oa4::app {

// Missing or unusable data; the message names the folder and every missing file.
class DataError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct MapEntry {
    unsigned scenario = 0;         // from the folder name MAPnn (1..10); a mod map: map.json "scenario"
    std::filesystem::path folder;  // a mod map: "<mod id>/maps/<folder>" (for logs; the files are in `files`)
    std::string name;              // AV.DAT name field or map.json name (game encoding), may be empty
    std::string mod{};             // mod id of a mod map, empty for an original map
    std::string edition{};         // edition id of an imported original map (e.g. "en-floppy-a"), else empty
    std::shared_ptr<const save::SaveSet> files{};  // a mod map's files (read from the VFS, never from disk)
    bool own = false;                              // a map the editor saved in the user data folder (#416)
    save::StartOverrides start{};                  // remake-only start cash and date (own maps; unset = the original's)
};

struct GameData {
    std::filesystem::path root;
    std::filesystem::path game_dir;  // folder of A4.FMT
    std::filesystem::path exe;       // _.EXE.orig if present (a4patch backup), else _.EXE
    std::filesystem::path dip_dat;   // DIP.DAT (may not exist)
    // The preferred edition's maps by scenario number, then the maps only the other imported editions have (same
    // order; a scenario number can repeat), then mod maps.
    std::vector<MapEntry> maps;
    Language language = Language::de;
};

// Files the game cannot run without, looked up in the game folder.
[[nodiscard]] const std::vector<std::string>& required_game_files();

// Throws DataError when A4.FMT, a required file, the executable or every map is missing.
[[nodiscard]] GameData discover_game_data(const viewer::DataSet& data);

// The game reads its tables, cursor and some texts at known offsets of the `_.EXE` builds of the German CD, the US CD
// and the English floppy (world::is_supported_exe, issue #174). For any other file (`exe` read from `path`) this says
// why the game cannot start and what helps, in words for the player: another edition (named, issue #164), a patched
// or changed executable, or an unknown file.
[[nodiscard]] std::string unsupported_exe_message(const std::filesystem::path& path, std::span<const std::uint8_t> exe);

// Mod maps (M8.5): checks every map of `scan` like the original's loader would need it (the 13 map files with their
// exact sizes, then the map validator world::MapData) and appends the good ones to `game.maps` after the original
// maps, named in `language`. A rejected map is logged at WARN in module "mods" with mod, folder and reason (D5).
// Returns the number of maps added.
std::size_t add_mod_maps(GameData& game, const mods::ModMapScan& scan, Language language);

// Own maps (#416): every folder of `maps_dir` (the editor's <user data>/editor/maps) that holds a complete map (13
// files of the exact sizes, the map validator passes, scenario 1..10) is appended to `game.maps`, in folder-name
// order, with the remake-only start cash and date of its OPENA4.JSON. An unusable folder is skipped and logged at WARN (module
// "app") with the reason. Returns the number added. A missing folder adds none.
std::size_t add_own_maps(GameData& game, const std::filesystem::path& maps_dir);

// Map name from the AV.DAT of a map/save folder (16 characters at 0x20, trailing spaces/NULs removed); empty when the
// file is missing or short.
[[nodiscard]] std::string read_map_name(const std::filesystem::path& folder);

}  // namespace oa4::app
