#pragma once
// The player's own game data as the game needs it: which folder holds the game files (A4.FMT, pictures, fonts,
// sprites, palettes, texts), the unpatched executable (map view tables, cursor, clock names) and the maps MAP01..MAP10.
// Works on an imported data folder (docs/installer.md: <root>/editions/<id>/files/HD/..., .../files/MAPnn) and on a
// plain game folder (e.g. a DOSBox install). Nothing is ever written there.
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include "data_set.hpp"  // oa4::viewer::DataSet (src/viewer, shared data-folder scan)
#include "oa4/app/texts.hpp"

namespace oa4::app {

// Missing or unusable data; the message names the folder and every missing file.
class DataError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct MapEntry {
    unsigned scenario = 0;  // from the folder name MAPnn (1..10)
    std::filesystem::path folder;
    std::string name;  // AV.DAT name field (game encoding), may be empty
};

struct GameData {
    std::filesystem::path root;
    std::filesystem::path game_dir;  // folder of A4.FMT
    std::filesystem::path exe;       // _.EXE.orig if present (a4patch backup), else _.EXE
    std::filesystem::path dip_dat;   // DIP.DAT (may not exist)
    std::vector<MapEntry> maps;      // sorted by scenario number, one per number
    Language language = Language::de;
};

// Files the game cannot run without, looked up in the game folder.
[[nodiscard]] const std::vector<std::string>& required_game_files();

// Throws DataError when A4.FMT, a required file, the executable or every map is missing.
[[nodiscard]] GameData discover_game_data(const viewer::DataSet& data);

// Map name from the AV.DAT of a map/save folder (16 characters at 0x20, trailing spaces/NULs removed); empty when the
// file is missing or short.
[[nodiscard]] std::string read_map_name(const std::filesystem::path& folder);

}  // namespace oa4::app
