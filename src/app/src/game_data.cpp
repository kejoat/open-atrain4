#include "oa4/app/game_data.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <fstream>
#include <map>

#include "oa4/core/log.hpp"
#include "oa4/save/new_game.hpp"

namespace oa4::app {

namespace fs = std::filesystem;

const std::vector<std::string>& required_game_files() {
    static const std::vector<std::string> kFiles{
        "A4.FMT",       "ASC16L.M16",   "ASC16S.M16",   "ASC08L.M08",   "ASC08S.M08",   "DIALH.TXT",
        "PNAME.TXT",    "OVER05.256",   "MENUSYS2.256", "MENUTTL1.256", "MENUSYS1.256", "MENUDAY.256",
        "MENUC1A.256",  "MENUC3A.256",  "MENUSAT1.256", "MENUSAT2.256", "MENUSAT3.256", "MENUSATA.256",
        "MENUSATB.256", "MENUSATC.256", "MENURPT.256",  "PLTI.COL",     "PLT1.COL",     "PLT2.COL",
        "PLT3.COL",     "TILE.DAT",     "T01.X32",      "T02.X32",      "T03.X32",      "T04.X32",
        "T05.X32",      "T06.X32",      "T07.X32",      "T08.X32",      "MT.X32",       "TV.DAT"};
    return kFiles;
}

std::string read_map_name(const fs::path& folder) {
    std::ifstream in(folder / "AV.DAT", std::ios::binary);
    if (!in) {
        // Case-insensitive file systems are the common case; try the lower-case name too.
        in.open(folder / "av.dat", std::ios::binary);
    }
    std::array<char, 0x30> head{};
    in.read(head.data(), static_cast<std::streamsize>(head.size()));
    if (!in) {
        return {};
    }
    std::string name(head.data() + 0x20, 16);
    while (!name.empty() && (name.back() == ' ' || name.back() == '\0')) {
        name.pop_back();
    }
    std::ranges::replace(name, '\0', ' ');
    return name;
}

namespace {

std::string upper(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return s;
}

bool exists_in(const fs::path& dir, const std::string& name) {
    std::error_code ec;
    if (fs::exists(dir / name, ec)) {
        return true;
    }
    // Lower-case copies (Linux installs).
    std::string lower = name;
    for (char& c : lower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return fs::exists(dir / lower, ec);
}

}  // namespace

GameData discover_game_data(const viewer::DataSet& data) {
    OA4_LOG_SCOPE("discover_game_data", "root={}", data.root().string());
    GameData g;
    g.root = data.root();
    const viewer::AssetFile* fmt = data.find("A4.FMT");
    if (fmt == nullptr) {
        throw DataError(std::format(
            "{} holds no game data: A4.FMT was not found. Pass the folder of an import (openA4-cli import) or the "
            "game folder of your own installation with --data.",
            data.root().string()));
    }
    g.game_dir = fmt->path.parent_path();

    std::vector<std::string> missing;
    for (const std::string& name : required_game_files()) {
        if (!exists_in(g.game_dir, name)) {
            missing.push_back(name);
        }
    }
    if (exists_in(g.game_dir, "_.EXE.orig") || exists_in(g.game_dir, "_.EXE.ORIG")) {
        g.exe = g.game_dir / "_.EXE.orig";
        if (!fs::exists(g.exe)) {
            g.exe = g.game_dir / "_.EXE.ORIG";
        }
    } else if (exists_in(g.game_dir, "_.EXE")) {
        g.exe = g.game_dir / "_.EXE";
    } else {
        missing.emplace_back("_.EXE");
    }
    if (!missing.empty()) {
        std::string list;
        for (const std::string& m : missing) {
            list += (list.empty() ? "" : ", ") + m;
        }
        throw DataError(std::format("the game folder {} is incomplete; missing: {}", g.game_dir.string(), list));
    }
    g.dip_dat = g.game_dir / "DIP.DAT";

    // Maps: every AV.DAT in a folder named MAPnn; the first one found per number wins (one edition).
    std::map<unsigned, MapEntry> maps;
    for (const viewer::AssetFile& f : data.files()) {
        if (f.key != "AV.DAT") {
            continue;
        }
        const fs::path folder = f.path.parent_path();
        const std::string leaf = upper(folder.filename().string());
        if (leaf.size() != 5 || !leaf.starts_with("MAP")) {
            continue;
        }
        const unsigned number = save::scenario_from_folder_name(leaf);
        if (number < 1 || number > 10 || maps.contains(number)) {
            continue;
        }
        maps[number] = {.scenario = number, .folder = folder, .name = read_map_name(folder)};
    }
    for (auto& [number, entry] : maps) {
        OA4_LOG_INFO("app", "map {:02}: '{}' in {}", number, entry.name, entry.folder.string());
        g.maps.push_back(std::move(entry));
    }
    if (g.maps.empty()) {
        throw DataError(
            std::format("no maps (folders MAP01..MAP10 with AV.DAT) were found below {}", data.root().string()));
    }

    // Menu language default (ADR 0012): the edition's language. Imports carry the edition id; a plain folder is
    // German when it has the German readme.
    g.language = Language::en;
    if (fmt->edition.starts_with("de") || (fmt->edition.empty() && data.find("LIESMICH.TXT") != nullptr)) {
        g.language = Language::de;
    }
    OA4_LOG_INFO("app", "game data: folder {}, executable {}, {} maps, edition '{}', menus {}", g.game_dir.string(),
                 g.exe.filename().string(), g.maps.size(), fmt->edition, language_code(g.language));
    return g;
}

}  // namespace oa4::app
