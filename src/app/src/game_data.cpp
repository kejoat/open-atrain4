#include "oa4/app/game_data.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "oa4/content/edition.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/save/new_game.hpp"
#include "oa4/world/exe_tables.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::app {

namespace fs = std::filesystem;

namespace {
constexpr std::int64_t kMaxStartCash = 2'000'000'000;  // as the editor's range check
}  // namespace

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

// The four 128x128 grids MA/MB/MH/MR.DAT of a map folder, concatenated; nullopt when one is missing (such a map is
// never treated as a duplicate).
std::optional<std::string> map_grids(const fs::path& folder) {
    std::string out;
    for (const char* name : {"MA.DAT", "MB.DAT", "MH.DAT", "MR.DAT"}) {
        std::ifstream in(folder / name, std::ios::binary);
        if (!in) {
            std::string lower = name;
            for (char& c : lower) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            in.open(folder / lower, std::ios::binary);
        }
        if (!in) {
            return std::nullopt;
        }
        out.append(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        out.push_back('\n');  // keeps the files apart
    }
    return out;
}

// The map validator (world::MapData) on a complete 13-file set; empty = fine, else the reason.
std::string map_validator_problem(save::SaveSet& files, const std::string& origin) {
    try {
        static_cast<void>(world::MapData::from_files({.mb = files.file(save::SaveFile::mb),
                                                      .mr = files.file(save::SaveFile::mr),
                                                      .mh = files.file(save::SaveFile::mh),
                                                      .ma = files.file(save::SaveFile::ma),
                                                      .db = files.file(save::SaveFile::db),
                                                      .dr = files.file(save::SaveFile::dr),
                                                      .dc = files.file(save::SaveFile::dc),
                                                      .av = files.file(save::SaveFile::av),
                                                      .at = files.file(save::SaveFile::at),
                                                      .mx = {},
                                                      .pieces = {},
                                                      .at_extra = {}},
                                                     origin));
    } catch (const std::exception& e) {
        return e.what();
    }
    return {};
}

}  // namespace

std::size_t add_own_maps(GameData& game, const fs::path& maps_dir) {
    std::error_code ec;
    if (maps_dir.empty() || !fs::is_directory(maps_dir, ec)) {
        return 0;
    }
    std::vector<fs::path> folders;
    for (const fs::directory_entry& e : fs::directory_iterator(maps_dir, ec)) {
        if (e.is_directory(ec)) {
            folders.push_back(e.path());
        }
    }
    std::ranges::sort(folders);
    std::size_t added = 0;
    for (const fs::path& folder : folders) {
        const std::string leaf = folder.filename().string();
        save::IoReport report;
        std::string problem;
        std::optional<save::SaveSet> set;
        try {
            set = save::SaveSet::read(folder, save::SetKind::map, report);
            // The original tolerates short or long files; an own map must have the exact sizes (like a mod map).
            for (const save::FileIssue& issue : report.issues) {
                if (issue.kind != save::IssueKind::bad_sidecar && issue.kind != save::IssueKind::newer_sidecar) {
                    problem += (problem.empty() ? "" : "; ") + (issue.message.empty() ? issue.file : issue.message);
                }
            }
            if (report.original_failed && problem.empty()) {
                problem = report.summary();
            }
        } catch (const std::exception& e) {
            problem = e.what();
        }
        if (problem.empty()) {
            problem = map_validator_problem(*set, folder.generic_string());
        }
        unsigned scenario = 0;
        if (problem.empty()) {
            try {
                scenario = set->av().scenario();
            } catch (const std::exception& e) {
                problem = e.what();
            }
            if (problem.empty() && scenario == 0) {
                OA4_LOG_WARN("app", "own map {}: no scenario number in AV.DAT; slot 1's start rules are used", leaf);
                scenario = 1;
            } else if (problem.empty() && scenario > 10) {
                problem = std::format("the scenario number {} is outside 1..10", scenario);
            }
        }
        if (!problem.empty()) {
            OA4_LOG_WARN("app", "own map {} skipped: {}", folder.string(), problem);
            continue;
        }
        MapEntry entry{.scenario = scenario, .folder = folder, .name = read_map_name(folder), .own = true};
        // A blank or default name tells maps apart badly: the folder name stands in (#423).
        if (entry.name.empty() || entry.name == "NEW MAP" || entry.name == "NEUE KARTE") {
            entry.name = leaf;
        }
        // The remake-only start cash and date (map.json content kept in OPENA4.JSON, map-editor.md E6).
        if (const auto& sidecar = set->sidecar_opt()) {
            if (const save::Json* info = sidecar->unknown.find("map"); info != nullptr && info->is_object()) {
                if (const save::Json* r = info->find("remake_only"); r != nullptr && r->is_object()) {
                    if (const save::Json* v = r->find("start_cash");
                        v != nullptr && v->kind() == save::Json::Kind::number) {
                        const std::int64_t cash = v->as_int(-1);
                        if (cash >= 0 && cash <= kMaxStartCash) {
                            entry.start.cash = static_cast<std::int32_t>(cash);
                        } else {
                            OA4_LOG_WARN("app", "own map {}: start_cash {} outside 0..{}; ignored", leaf, cash,
                                         kMaxStartCash);
                        }
                    }
                    if (const save::Json* d = r->find("start_date"); d != nullptr && d->is_object()) {
                        std::array<unsigned, 3> date{};
                        bool good = true;
                        const std::array<std::string_view, 3> keys{"year", "month", "day"};
                        for (std::size_t k = 0; k < 3; ++k) {
                            const save::Json* f = d->find(keys[k]);
                            const bool number = f != nullptr && f->kind() == save::Json::Kind::number;
                            const std::int64_t n = number ? f->as_int(-1) : -1;
                            good = good && n >= 0 && n <= 65535;
                            date[k] = good ? static_cast<unsigned>(n) : 0U;
                        }
                        if (good) {
                            entry.start.date = date;
                        } else {
                            OA4_LOG_WARN("app", "own map {}: start_date is not year/month/day numbers; ignored", leaf);
                        }
                    }
                }
            }
        }
        OA4_LOG_INFO("app", "own map '{}' in {} (scenario {}{}{})", entry.name, folder.string(), scenario,
                     entry.start.cash ? ", own start cash" : "", entry.start.date ? ", own start date" : "");
        game.maps.push_back(std::move(entry));
        ++added;
    }
    // The list shows the names, so it is sorted by them (case-blind; #423). Maps with the same name show their
    // folder names instead, so no two rows look alike.
    const auto first_own = std::ranges::find_if(game.maps, [](const MapEntry& m) { return m.own; });
    std::vector<bool> twins;
    for (auto a = first_own; a != game.maps.end(); ++a) {
        twins.push_back(
            std::any_of(first_own, game.maps.end(), [&](const MapEntry& b) { return &b != &*a && b.name == a->name; }));
    }
    for (auto a = first_own; a != game.maps.end(); ++a) {
        if (twins[static_cast<std::size_t>(a - first_own)]) {
            a->name = a->folder.filename().string();
        }
    }
    std::stable_sort(first_own, game.maps.end(), [](const MapEntry& a, const MapEntry& b) {
        const auto lower = [](std::string t) {
            std::ranges::transform(t, t.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return t;
        };
        return lower(a.name) < lower(b.name);
    });
    return added;
}

std::size_t add_mod_maps(GameData& game, const mods::ModMapScan& scan, Language language) {
    std::size_t added = 0;
    for (const mods::ModMap& m : scan.maps) {
        auto files = std::make_shared<save::SaveSet>(save::SetKind::map);
        std::string problem;
        for (std::size_t i = 0; i < save::kMapFileCount && problem.empty(); ++i) {
            const save::FileSpec& spec = save::file_specs()[i];
            const auto it = m.files.find(std::string(spec.name));
            if (it == m.files.end()) {
                problem = std::format("{} is missing", spec.name);
            } else if (it->second.size() != spec.size) {
                problem = std::format("{} has {} bytes, a map file has {}", spec.name, it->second.size(), spec.size);
            } else {
                files->file(spec.id) = it->second;
            }
        }
        if (problem.empty()) {
            problem = map_validator_problem(*files, m.mod + "/maps/" + m.folder);
        }
        if (!problem.empty()) {
            OA4_LOG_WARN("mods", "{}: map maps/{} rejected: {}", m.layer, m.folder, problem);
            continue;
        }
        MapEntry entry{.scenario = m.scenario,
                       .folder = fs::path(m.mod) / "maps" / m.folder,
                       .name = m.name_in(language_code(language)),
                       .mod = m.mod,
                       .files = std::move(files)};
        entry.start.cash =
            m.start_cash;  // remake-only start values of map.json (#422); Modern only (GameApp::new_game)
        entry.start.date = m.start_date;
        OA4_LOG_INFO("app", "mod map '{}' from {} (scenario {}{}{})", entry.name, m.layer, entry.scenario,
                     entry.start.cash ? ", own start cash" : "", entry.start.date ? ", own start date" : "");
        game.maps.push_back(std::move(entry));
        ++added;
    }
    return added;
}

std::string unsupported_exe_message(const fs::path& path, std::span<const std::uint8_t> exe) {
    const std::string sha = sha256_hex(exe);
    const content::EditionDb db = content::EditionDb::builtin();
    const std::vector<const content::Edition*> known = db.find_by_exe(exe.size(), sha);
    const std::string edition = known.empty() ? std::string{} : known.front()->name;
    constexpr std::string_view kWhy =
        "OpenA4 reads the game's map, rule and window tables, the mouse pointer and some texts from the program file "
        "(_.EXE) and knows where they are in the builds of the German CD (A IV Network$, 1995), the US CD (C.E.O.) "
        "and the English floppy release only.";
    if (!edition.empty()) {
        return std::format(
            "{} is recognised, but OpenA4 cannot play with it yet. {} In this edition's program file they lie at "
            "other places, so it cannot drive the game.\n\nImport one of those editions as well (it is then "
            "preferred): the maps that only this edition has are listed in the new-game list too. docs/editions.md "
            "says what each edition supports.\n\n(file {}, {} bytes, SHA-256 {})",
            edition, kWhy, path.string(), exe.size(), sha);
    }
    return std::format(
        "{} is not a program file OpenA4 knows ({} bytes, SHA-256 {}). {} A program file changed by the EXE patcher "
        "(a4patch) does not work either: pass the game folder with the unpatched _.EXE or the patcher's backup "
        "_.EXE.orig next to it, or import your own copy of a supported edition.",
        path.string(), exe.size(), sha, kWhy);
}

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

    // Maps: every AV.DAT in a folder named MAPnn, the preferred edition first. An import of several editions lists
    // the maps of all of them (e.g. the English floppy's Como and Vancouver after the CD's ten); a map whose four
    // grids equal those of a map listed before is the same map under another name and is skipped (the importer's
    // duplicate rule, docs/installer.md).
    struct Found {
        std::size_t rank;
        unsigned number;
        fs::path folder;
        std::string edition;
    };
    std::vector<Found> found;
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
        if (number >= 1 && number <= 10) {
            found.push_back({data.edition_rank(f.edition), number, folder, f.edition});
        }
    }
    std::ranges::sort(found, [](const Found& a, const Found& b) {
        return std::tie(a.rank, a.number, a.folder) < std::tie(b.rank, b.number, b.folder);
    });
    std::map<std::string, std::string> first_by_grids;  // the four grid files -> folder of the map listed first
    for (Found& f : found) {
        if (const std::optional<std::string> grids = map_grids(f.folder)) {
            const auto [it, inserted] = first_by_grids.emplace(*grids, f.folder.string());
            if (!inserted) {
                OA4_LOG_INFO("app", "map {} is the same map as {}; listed once", f.folder.string(), it->second);
                continue;
            }
        }
        MapEntry entry{
            .scenario = f.number, .folder = f.folder, .name = read_map_name(f.folder), .edition = std::move(f.edition)};
        OA4_LOG_INFO("app", "map {:02}{}: '{}' in {}", entry.scenario,
                     entry.edition.empty() ? std::string{} : " [" + entry.edition + "]", entry.name,
                     entry.folder.string());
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
