#include "oa4/editor/export.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <format>
#include <fstream>
#include <map>
#include <sstream>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/editor/autosave.hpp"
#include "oa4/editor/scenario.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/mods/mod_maps.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/mods/zip_writer.hpp"
#include "oa4/save/catalogue_ext.hpp"
#include "oa4/save/new_game.hpp"
#include "oa4/save/sidecar.hpp"

namespace oa4::editor {

namespace fs = std::filesystem;
using save::SaveFile;

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(),
                           [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    return out;
}

std::string upper(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(),
                           [](char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); });
    return out;
}

ExportResult refused(std::string message) {
    OA4_LOG_WARN("editor.export", "{}", message);
    return {.ok = false, .message = std::move(message)};
}

// The validator's errors, or an empty list.
// M9.16: a set that still needs the catalogue extension after compaction cannot go to the original.
std::optional<ExportResult> refuse_unlimited(const save::SaveSet& set, std::string_view what) {
    const auto ext = save::catalogue_extension(set);
    if (!ext) {
        return std::nullopt;
    }
    OA4_LOG_WARN("editor.export", "{} refused: catalogue extension with {} DB rows", what, ext->rows);
    return refused(std::format(
        "{} refused: the map uses the unlimited cell catalogue ({} DB rows; the original holds 512 incl. the void "
        "row), so it is remake-only and the original would list it as an empty slot. Remove stacks until at most "
        "511 are in use, or keep it as a remake map (Save)",
        what, ext->rows));
}

std::vector<Finding> blocking_findings(const Document& doc, const ValidateOptions& options) {
    std::vector<Finding> out;
    for (Finding& f : validate(doc, options)) {
        if (f.severity == Severity::error) {
            out.push_back(std::move(f));
        }
    }
    return out;
}

ExportResult refused_by_validator(const Document& doc, std::vector<Finding> blocking, std::string_view what) {
    ExportResult r{.ok = false,
                   .message = std::format("{} of '{}' refused: the validator reports {} error(s); fix them first "
                                          "(first: [{}] {})",
                                          what, doc.display_name(), blocking.size(), blocking.front().rule,
                                          blocking.front().message)};
    OA4_LOG_WARN("editor.export", "{}", r.message);
    r.blocking = std::move(blocking);
    return r;
}

// True when the folder's OPENA4.JSON has a map provenance (written by the editor).
bool editor_written(const fs::path& folder) {
    std::ifstream in(folder / std::string{save::kSidecarFileName}, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream text;
    text << in.rdbuf();
    try {
        const save::Sidecar side = save::Sidecar::from_json_text(text.str());
        const save::Json* map = side.unknown.find("map");
        return map != nullptr && map->is_object() && map->find("provenance") != nullptr;
    } catch (const std::exception& e) {
        OA4_LOG_WARN("editor.export", "{}: OPENA4.JSON unreadable ({}); treated as not written by the editor",
                     log::path_str(folder), e.what());
        return false;
    }
}

// A path below original/cd or original/floppy (the game media of this project; never written).
bool below_game_media(const fs::path& target) {
    std::error_code ec;
    fs::path full = fs::weakly_canonical(fs::absolute(target, ec), ec);
    if (ec) {
        full = target;
    }
    std::vector<std::string> parts;
    for (const fs::path& p : full) {
        parts.push_back(lower(log::path_str(p)));
    }
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        if (parts[i] == "original" && (parts[i + 1] == "cd" || parts[i + 1] == "floppy")) {
            return true;
        }
    }
    return false;
}

std::string name_utf8(const Document& doc) {
    return formats::game_text_to_utf8(doc.name());
}

bool write_bytes(const fs::path& path, std::span<const std::uint8_t> data) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    out.close();
    return static_cast<bool>(out);
}

std::vector<std::uint8_t> bytes_of(std::string_view text) {
    return {text.begin(), text.end()};
}

// MAP01..MAP99 belong to the original maps (mod_maps.hpp).
bool reserved_map_folder(std::string_view folder) {
    const std::string u = upper(folder);
    return u.size() == 5 && u.starts_with("MAP") && std::isdigit(static_cast<unsigned char>(u[3])) != 0 &&
           std::isdigit(static_cast<unsigned char>(u[4])) != 0;
}

std::string default_mod_id(std::string_view folder) {
    std::string id = "map_";
    for (const char c : folder) {
        id += (std::isalnum(static_cast<unsigned char>(c)) != 0)
                  ? static_cast<char>(std::tolower(static_cast<unsigned char>(c)))
                  : '_';
    }
    return id.substr(0, 48);
}

std::string map_info_string(const Document& doc, std::string_view key) {
    const save::Json* v = doc.map_info().find(key);
    return v != nullptr && v->kind() == save::Json::Kind::string ? v->as_string() : std::string{};
}

save::Json texts(std::string_view de, std::string_view en) {
    save::Json t = save::Json::object();
    if (!de.empty()) {
        t.set("de", save::Json::string(std::string{de}));
    }
    if (!en.empty()) {
        t.set("en", save::Json::string(std::string{en}));
    }
    return t;
}

// map.json of a package (mod_maps.hpp): name, description, scenario, remake_only.
std::string map_json_text(const Document& doc, const ScenarioOptions& options) {
    save::Json j = save::Json::object();
    const std::string name = name_utf8(doc);
    j.set("name", texts(name, name));
    if (!options.description_de.empty() || !options.description_en.empty()) {
        j.set("description", texts(options.description_de, options.description_en));
    }
    j.set("scenario", save::Json::number(doc.av().scenario()));
    if (options.start_cash || options.start_date) {
        save::Json r = save::Json::object();
        if (options.start_cash) {
            r.set("start_cash", save::Json::number(*options.start_cash));
        }
        if (options.start_date) {
            save::Json d = save::Json::object();
            d.set("year", save::Json::number((*options.start_date)[0]));
            d.set("month", save::Json::number((*options.start_date)[1]));
            d.set("day", save::Json::number((*options.start_date)[2]));
            r.set("start_date", std::move(d));
        }
        r.set("dosbox_ignores", save::Json::boolean(true));
        j.set("remake_only", std::move(r));
    }
    return j.dump(true);
}

std::string mod_json_text(const Document& doc, const PackageSettings& s, const ScenarioOptions& options) {
    save::Json j = save::Json::object();
    j.set("manifest", save::Json::number(1));
    j.set("id", save::Json::string(s.mod_id));
    const std::string name = name_utf8(doc);
    j.set("name", texts(name, name));
    if (!options.description_de.empty() || !options.description_en.empty()) {
        j.set("description", texts(options.description_de, options.description_en));
    }
    j.set("version", save::Json::string(s.version));
    save::Json authors = save::Json::array();
    authors.push_back(save::Json::string(s.author));
    j.set("authors", std::move(authors));
    j.set("license", save::Json::string(s.license));
    j.set("game", save::Json::string("*"));
    save::Json maps = save::Json::array();
    maps.push_back(save::Json::string("maps/" + s.folder));
    save::Json contents = save::Json::object();
    contents.set("maps", std::move(maps));
    j.set("contents", std::move(contents));
    save::Json tags = save::Json::array();
    tags.push_back(save::Json::string("maps"));
    j.set("tags", std::move(tags));
    return j.dump(true);
}

std::string package_errors(const mods::Package& p) {
    std::string out;
    for (const auto& e : p.errors) {
        out += (out.empty() ? "" : "; ") + e.to_string();
    }
    return out.empty() ? std::string{"mod.json is missing or invalid"} : out;
}

mods::Package read_checked(const fs::path& package, const mods::OriginalFiles& originals) {
    mods::Package p = mods::read_package(package, {.limits = {}, .originals = &originals});
    if (!p.ok()) {
        throw EditorError(std::format("{} is not a usable mod package: {}", log::path_str(package), package_errors(p)));
    }
    return p;
}

// Folder (as spelled) -> path of its map.json, for every maps/<folder>/map.json of the package.
std::map<std::string, std::string> map_folders(const mods::Package& p) {
    std::map<std::string, std::string> out;
    for (const mods::PackageFile& f : p.files) {
        const std::string l = lower(f.path);
        const std::size_t slash = l.find('/', 5);
        if (l.starts_with("maps/") && slash != std::string::npos && l.substr(slash + 1) == "map.json") {
            out.emplace(f.path.substr(5, slash - 5), f.path);
        }
    }
    return out;
}

}  // namespace

std::optional<std::string> check_export_target(const fs::path& target, bool overwrite) {
    if (below_game_media(target)) {
        return std::format("{} is below original/cd or original/floppy: the game media are never written",
                           log::path_str(target));
    }
    std::error_code ec;
    if (fs::is_directory(target, ec)) {
        if (fs::exists(target / "AV.DAT", ec) && !editor_written(target)) {
            return std::format(
                "{} holds a map the editor did not write (an original map?); it is never overwritten "
                "(E8): choose another folder",
                log::path_str(target));
        }
        if (!overwrite && !fs::is_empty(target, ec)) {
            return std::format("{} exists and is not empty; confirm overwriting (CLI: --force)", log::path_str(target));
        }
    } else if (fs::exists(target, ec) && (!overwrite || target.extension() != ".zip")) {
        return std::format("{} exists{}", log::path_str(target),
                           overwrite ? " and is not a folder" : "; confirm overwriting (CLI: --force)");
    }
    return std::nullopt;
}

ExportResult export_map(Document& doc, const fs::path& folder, const ExportOptions& options) {
    OA4_LOG_SCOPE("editor::export_map", "map={} folder={} hash={}", doc.name(), log::path_str(folder),
                  doc.state_hash());
    if (auto blocking = blocking_findings(doc, options.validate); !blocking.empty()) {
        return refused_by_validator(doc, std::move(blocking), "MAPnn export");
    }
    if (auto bad = check_export_target(folder, options.overwrite)) {
        return refused("MAPnn export refused: " + *bad);
    }
    save::SaveSet set = doc.written_set();
    if (auto no = refuse_unlimited(set, "MAPnn export")) {
        return *no;
    }
    if (set.is_save()) {
        // A save written as a map: the 13 files only (CE/CI/CJ are running-game state), with a MAP marker.
        set.set_save(false);
        set.set_marker("MAP", {});
    }
    save::IoReport report;
    set.write(folder, save::WriteKind::map_folder, report);
    if (!report.ok()) {
        return refused(std::format("writing {} failed: {}", log::path_str(folder), report.summary()));
    }
    ExportResult r{.ok = true, .written = folder, .files_hash = Document::files_hash(set)};
    if (auto check = validate_folder(folder); count_severity(check, Severity::error) != 0) {
        r.ok = false;
        r.message = std::format("{} was written but does not pass the folder rules: {}", log::path_str(folder),
                                check.front().message);
        r.blocking = std::move(check);
        OA4_LOG_ERROR("editor.export", "{}", r.message);
        return r;
    }
    const std::string leaf = log::path_str(folder.filename());
    const unsigned slot = save::scenario_from_folder_name(leaf);
    const unsigned profile = doc.av().scenario();
    if (!reserved_map_folder(leaf) || slot < 1 || slot > 10) {
        r.notes.push_back(
            std::format("the original finds maps only as MAP01..MAP10; copy the folder into such a slot "
                        "(the slot number is the scenario profile, now {})",
                        profile));
    } else if (slot != profile) {
        r.notes.push_back(
            std::format("the original starts {} with scenario profile {} (the slot number), the map's "
                        "profile is {}",
                        leaf, slot, profile));
    }
    if (std::ranges::any_of(validate(doc, options.validate),
                            [](const Finding& f) { return f.rule == "R-EXTRA-BUSES"; })) {
        r.notes.push_back("buses 21..30 (slots 52..61) are not part of the original map format and were dropped");
    }
    r.message =
        std::format("'{}' written as map folder {} (hash {})", name_utf8(doc), log::path_str(folder), r.files_hash);
    OA4_LOG_INFO("editor.export", "{}", r.message);
    for (const std::string& n : r.notes) {
        OA4_LOG_WARN("editor.export", "{}", n);
    }
    return r;
}

ExportResult export_scenario_save(Document& doc, const fs::path& folder, const ExportOptions& options,
                                  const sim::RuleOptions& rules) {
    OA4_LOG_SCOPE("editor::export_scenario_save", "map={} folder={} hash={}", doc.name(), log::path_str(folder),
                  doc.state_hash());
    if (auto blocking = blocking_findings(doc, options.validate); !blocking.empty()) {
        return refused_by_validator(doc, std::move(blocking), "scenario-as-save export");
    }
    std::vector<std::string> problems;
    const ScenarioOptions scenario = scenario_options_from_json(doc.map_info(), &problems);
    if (auto bad = check_scenario_options(scenario)) {
        return refused("scenario-as-save export refused: remake-only options: " + *bad);
    }
    const unsigned profile = doc.av().scenario();
    if (profile < 1 || profile > 10) {
        return refused(std::format("scenario-as-save export refused: scenario profile {} outside 1..10", profile));
    }
    if (auto bad = check_export_target(folder, options.overwrite)) {
        return refused("scenario-as-save export refused: " + *bad);
    }
    save::SaveSet set = doc.written_set();
    if (auto no = refuse_unlimited(set, "scenario-as-save export")) {
        return *no;
    }
    std::optional<save::NewGameResult> start;
    try {
        start.emplace(save::start_new_game(set, profile, sim::null_world(), {}, rules,
                                           {.cash = scenario.start_cash, .date = scenario.start_date}));
    } catch (const formats::FormatError& e) {
        return refused(std::string{"scenario-as-save export refused: "} + e.what());
    }
    if (doc.network().extra_buses_used()) {
        // #390: buses 21..30 only exist with tweak.more_buses; the save carries the rule (and says it is remake-only)
        // so that loading and re-saving it keeps them.
        sim::RuleOptions with_buses = rules;
        with_buses.tweak.more_buses = true;
        save::Sidecar& sc = set.sidecar();
        sc.options = save::options_to_json(with_buses);
        sc.vanilla = false;
        sc.remake_only = true;
        save::Json extras = save::Json::array();
        extras.push_back(save::Json::string("more_buses"));
        sc.unknown.set("remake_extras", std::move(extras));
        OA4_LOG_INFO("editor.export", "scenario save: buses 21..30 in use, tweak.more_buses stored in the save");
    }
    save::IoReport report;
    set.write(folder, save::WriteKind::save_folder, report);
    if (!report.ok()) {
        return refused(std::format("writing {} failed: {}", log::path_str(folder), report.summary()));
    }
    ExportResult r{.ok = true, .written = folder, .files_hash = Document::files_hash(set)};
    for (std::string& p : problems) {
        r.notes.push_back(std::move(p));
    }
    const sim::GameState& s = start->av.state;
    if (!scenario.start_cash && !scenario.start_date) {
        r.notes.push_back("the map has no remake-only start cash or date: the save starts with the original's values");
    }
    r.message = std::format("'{}' written as scenario save {}: profile {}, cash {}, date {}-{:02}-{:02}",
                            name_utf8(doc), log::path_str(folder), profile, s.cash, s.year, s.month, s.day);
    OA4_LOG_INFO("editor.export", "{}", r.message);
    return r;
}

fs::path dosbox_slot_folder(const fs::path& drive_c, unsigned slot) {
    return drive_c / "INFOGRAM" / "A4" / std::format("MAP{:02}", slot);
}

fs::path dosbox_save_folder(const fs::path& drive_c, unsigned slot) {
    return drive_c / "INFOGRAM" / "A4" / std::format("SAV{:02}", slot);
}

namespace {

std::string slot_name(SlotKind kind, unsigned slot) {
    return std::format("{}{:02}", kind == SlotKind::map ? "MAP" : "SAV", slot);
}

fs::path slot_folder(const fs::path& drive_c, unsigned slot, SlotKind kind) {
    return kind == SlotKind::map ? dosbox_slot_folder(drive_c, slot) : dosbox_save_folder(drive_c, slot);
}

bool holds_files(const fs::path& folder) {
    std::error_code ec;
    return fs::is_directory(folder, ec) && !fs::is_empty(folder, ec);
}

// Local time stamp for backup folder names.
std::string stamp() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y%m%d-%H%M%S", &tm);
    return buf;
}

}  // namespace

std::vector<DosboxSlot> list_dosbox_slots(const fs::path& drive_c, SlotKind kind) {
    std::vector<DosboxSlot> out;
    for (unsigned slot = 1; slot <= 10; ++slot) {
        DosboxSlot s{
            .slot = slot, .folder = slot_folder(drive_c, slot, kind), .profile = kind == SlotKind::map ? slot : 0U};
        std::error_code ec;
        if (fs::exists(s.folder / "AV.DAT", ec)) {
            s.state = editor_written(s.folder) ? SlotState::own : SlotState::original;
            if (kind == SlotKind::map) {
            }
            try {
                save::IoReport report;
                const save::SaveSet set = save::SaveSet::read(
                    s.folder, kind == SlotKind::map ? save::SetKind::map : save::SetKind::save, report);
                s.name = formats::game_text_to_utf8(set.av().name());
            } catch (const std::exception& e) {
                OA4_LOG_WARN("editor.export", "{}: name unreadable: {}", log::path_str(s.folder), e.what());
            }
        }
        out.push_back(std::move(s));
    }
    return out;
}

ExportResult backup_dosbox_slot(const fs::path& drive_c, unsigned slot, SlotKind kind) {
    OA4_LOG_SCOPE("editor::backup_dosbox_slot", "drive_c={} slot={} kind={}", log::path_str(drive_c), slot,
                  kind == SlotKind::map ? "map" : "save");
    if (slot < 1 || slot > 10) {
        return refused(std::format("backup refused: slot {} outside 1..10", slot));
    }
    const fs::path source = slot_folder(drive_c, slot, kind);
    if (!holds_files(source)) {
        return {.ok = true, .message = std::format("{} is empty: nothing to back up", log::path_str(source))};
    }
    const fs::path base = drive_c / "INFOGRAM" / "BACKUP";
    const std::string leaf = slot_name(kind, slot) + "-" + stamp();
    fs::path target = base / leaf;
    std::error_code ec;
    for (unsigned n = 2; fs::exists(target, ec) && n < 100; ++n) {
        target = base / std::format("{}-{}", leaf, n);
    }
    fs::create_directories(base, ec);
    if (!ec) {
        fs::copy(source, target, fs::copy_options::recursive, ec);
    }
    if (ec) {
        return refused(
            std::format("backup of {} to {} failed: {}", log::path_str(source), log::path_str(target), ec.message()));
    }
    ExportResult r{.ok = true, .written = target};
    r.message = std::format("backed up {} to {}", log::path_str(source), log::path_str(target));
    OA4_LOG_INFO("editor.export", "{}", r.message);
    return r;
}

ExportResult export_scenario_save_to_dosbox(Document& doc, const fs::path& drive_c, unsigned slot,
                                            const ExportOptions& options, bool backup, const sim::RuleOptions& rules) {
    OA4_LOG_SCOPE("editor::export_scenario_save_to_dosbox", "map={} drive_c={} slot={} overwrite={} backup={}",
                  doc.name(), log::path_str(drive_c), slot, options.overwrite, backup);
    std::error_code ec;
    if (slot < 1 || slot > 10) {
        return refused(
            std::format("save export refused: slot {} outside 1..10 (the original lists SAV01..SAV10)", slot));
    }
    if (!fs::is_directory(drive_c / "INFOGRAM" / "A4", ec)) {
        return refused(
            std::format("save export refused: {} is not a DOSBox drive C with the installed game "
                        "(INFOGRAM\\A4 is missing)",
                        log::path_str(drive_c)));
    }
    const fs::path target = dosbox_save_folder(drive_c, slot);
    // The game ships SAVnn folders that only hold an empty marker file: a slot without AV.DAT is free.
    const bool free_slot = !fs::exists(target / "AV.DAT", ec);
    ExportOptions effective = options;
    effective.overwrite = options.overwrite || free_slot;
    if (auto bad = check_export_target(target, effective.overwrite)) {
        return refused("save export refused: " + *bad);
    }
    // A refused export (validator) after the backup leaves a spare copy, never a lost save.
    const fs::path backup_note = [&]() -> fs::path {
        if (!backup) {
            return {};
        }
        ExportResult b = backup_dosbox_slot(drive_c, slot, SlotKind::save);
        return b.ok ? b.written : fs::path{};
    }();
    ExportResult r = export_scenario_save(doc, target, effective, rules);
    if (r.ok && !backup_note.empty()) {
        r.notes.push_back(std::format("the replaced save was backed up to {}", log::path_str(backup_note)));
    }
    if (r.ok) {
        r.notes.push_back(std::format("load it in the game: System > load game, slot {}", slot));
    }
    return r;
}

ExportResult copy_to_dosbox(const fs::path& map_folder, const fs::path& drive_c, unsigned slot, bool overwrite,
                            bool backup) {
    OA4_LOG_SCOPE("editor::copy_to_dosbox", "source={} drive_c={} slot={} overwrite={} backup={}",
                  log::path_str(map_folder), log::path_str(drive_c), slot, overwrite, backup);
    if (slot < 1 || slot > 10) {
        return refused(
            std::format("copy to DOSBox refused: slot {} outside 1..10 (the original lists MAP01..MAP10)", slot));
    }
    std::error_code ec;
    if (!fs::is_directory(drive_c / "INFOGRAM" / "A4", ec)) {
        return refused(
            std::format("copy to DOSBox refused: {} is not a DOSBox drive C with the installed game "
                        "(INFOGRAM\\A4 is missing)",
                        log::path_str(drive_c)));
    }
    if (const auto ext = save::catalogue_extension(map_folder)) {
        return refused(std::format(
            "copy to DOSBox refused: {} uses the remake-only unlimited cell catalogue ({} DB rows; the original "
            "holds 512): the original would list it as an empty slot",
            log::path_str(map_folder), ext->rows));
    }
    if (auto check = validate_folder(map_folder); count_severity(check, Severity::error) != 0) {
        ExportResult r = refused(std::format("copy to DOSBox refused: {} is not a complete map folder: {}",
                                             log::path_str(map_folder), check.front().message));
        r.blocking = std::move(check);
        return r;
    }
    const fs::path target = dosbox_slot_folder(drive_c, slot);
    if (auto bad = check_export_target(target, overwrite)) {
        return refused("copy to DOSBox refused: " + *bad);
    }
    std::string backed_up;
    if (backup && holds_files(target)) {
        const ExportResult b = backup_dosbox_slot(drive_c, slot, SlotKind::map);
        if (!b.ok) {
            return b;  // never replace what could not be saved
        }
        backed_up = log::path_str(b.written);
    }
    fs::create_directories(target, ec);
    if (ec) {
        return refused(std::format("cannot create {}: {}", log::path_str(target), ec.message()));
    }
    std::vector<std::string> names;
    for (std::size_t f = 0; f < save::kMapFileCount; ++f) {
        names.emplace_back(save::file_spec(static_cast<SaveFile>(f)).name);
    }
    for (const char* extra : {"MAP", "OPENA4.JSON"}) {
        if (fs::is_regular_file(map_folder / extra, ec)) {
            names.emplace_back(extra);
        }
    }
    for (const std::string& n : names) {
        fs::copy_file(map_folder / n, target / n, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            return refused(std::format("copying {} to {} failed: {}", n, log::path_str(target), ec.message()));
        }
    }
    ExportResult r{.ok = true, .written = target};
    save::IoReport report;
    const save::SaveSet set = save::SaveSet::read(target, save::SetKind::map, report);
    r.files_hash = Document::files_hash(set);
    if (const unsigned profile = set.av().scenario(); profile != slot) {
        r.notes.push_back(std::format("the original starts MAP{:02} with scenario profile {}, the map's profile is {}",
                                      slot, slot, profile));
    }
    if (!backed_up.empty()) {
        r.notes.push_back(std::format("the replaced map was backed up to {}", backed_up));
    }
    r.message = std::format("copied {} into the DOSBox slot {} ({} files)", log::path_str(map_folder),
                            log::path_str(target), names.size());
    OA4_LOG_INFO("editor.export", "{}", r.message);
    return r;
}

ExportResult export_to_dosbox(Document& doc, const fs::path& drive_c, unsigned slot, const fs::path& staging,
                              const DosboxExportOptions& options) {
    OA4_LOG_SCOPE("editor::export_to_dosbox", "map={} drive_c={} slot={} replace={} backup={} save_slot={}", doc.name(),
                  log::path_str(drive_c), slot, options.replace, options.backup,
                  options.save_slot ? static_cast<int>(*options.save_slot) : 0);
    ExportResult staged = export_map(doc, staging, {.validate = options.validate, .overwrite = true});
    if (!staged.ok) {
        return staged;
    }
    ExportResult r = copy_to_dosbox(staging, drive_c, slot, options.replace, options.backup);
    if (!r.ok || !options.save_slot) {
        return r;
    }
    const ExportResult sv = export_scenario_save_to_dosbox(
        doc, drive_c, *options.save_slot, {.validate = options.validate, .overwrite = options.replace}, options.backup);
    if (!sv.ok) {
        r.ok = false;  // the map is in place, the save is not: say so
        r.message += "; " + sv.message;
        r.blocking = sv.blocking;
    } else {
        r.message += "; " + sv.message;
    }
    for (const std::string& n : sv.notes) {
        r.notes.push_back(n);
    }
    return r;
}

ExportResult export_package(Document& doc, const fs::path& out, const PackageSettings& settings,
                            const mods::OriginalFiles& originals, const ExportOptions& options) {
    OA4_LOG_SCOPE("editor::export_package", "map={} out={} zip={} hash={}", doc.name(), log::path_str(out),
                  settings.zip, doc.state_hash());
    const Provenance& prov = doc.provenance();
    if (prov.derived_from_original()) {
        return refused(std::format(
            "mod package refused: '{}' is derived from the original map '{}' ({}). Maps made from the original maps "
            "may be edited and played locally, but never packaged or shared (map-editor.md E5). Start from "
            "\"New blank map\" for a map you can share.",
            name_utf8(doc), formats::game_text_to_utf8(prov.base_name), origin_name(prov.origin)));
    }
    if (auto blocking = blocking_findings(doc, options.validate); !blocking.empty()) {
        return refused_by_validator(doc, std::move(blocking), "mod package");
    }
    PackageSettings s = settings;
    if (s.author.empty()) {
        s.author = map_info_string(doc, "author");
    }
    if (s.license.empty()) {
        s.license = map_info_string(doc, "license");
    }
    if (s.author.empty() || s.license.empty()) {
        return refused("mod package refused: set an author and a license (map info, or CLI --author/--license)");
    }
    if (s.folder.empty()) {
        s.folder = folder_name(name_utf8(doc));
    }
    if (reserved_map_folder(s.folder)) {
        return refused(
            std::format("mod package refused: maps/{} is reserved for the original maps (MAP01..MAP99); "
                        "choose another folder name",
                        s.folder));
    }
    if (s.mod_id.empty()) {
        s.mod_id = default_mod_id(s.folder);
    }
    const unsigned profile = doc.av().scenario();
    if (profile < 1 || profile > 10) {
        return refused(std::format("mod package refused: scenario profile {} outside 1..10", profile));
    }
    if (auto bad = check_export_target(out, options.overwrite)) {
        return refused("mod package refused: " + *bad);
    }

    const save::SaveSet set = doc.written_set();
    // Packages hold the 13 files and map.json only; the extension has no place there yet.
    if (auto no = refuse_unlimited(set, "mod package")) {
        return *no;
    }
    std::vector<mods::ZipFile> entries;
    const std::string base = "maps/" + s.folder + "/";
    for (std::size_t f = 0; f < save::kMapFileCount; ++f) {
        const auto& spec = save::file_spec(static_cast<SaveFile>(f));
        const auto& bytes = set.file(spec.id);
        // E5: content match, whatever the provenance says (a copied original file stays an original file).
        if (const mods::OriginalFiles::Match* hit = originals.find(bytes.size(), sha256_hex(bytes))) {
            return refused(
                std::format("mod package refused: {} equals the original game's file {} ({}); packages may "
                            "only contain your own maps (E5)",
                            spec.name, hit->path, hit->edition));
        }
        entries.push_back({.path = base + std::string{spec.name}, .data = bytes});
    }
    std::vector<std::string> problems;
    const ScenarioOptions scenario = scenario_options_from_json(doc.map_info(), &problems);
    entries.push_back({.path = base + "map.json", .data = bytes_of(map_json_text(doc, scenario))});
    mods::ModMap check;
    if (auto bad = mods::read_map_json(entries.back().data, check)) {
        return refused("mod package refused: " + *bad);
    }
    entries.insert(entries.begin(), {.path = "mod.json", .data = bytes_of(mod_json_text(doc, s, scenario))});

    if (s.zip) {
        if (auto error = mods::write_zip(out, entries)) {
            return refused(std::format("writing {} failed: {}", log::path_str(out), *error));
        }
    } else {
        std::error_code ec;
        fs::create_directories(out / "maps" / s.folder, ec);
        if (ec) {
            return refused(std::format("cannot create {}: {}", log::path_str(out / "maps" / s.folder), ec.message()));
        }
        for (const mods::ZipFile& e : entries) {
            if (!write_bytes(out / fs::path(e.path), e.data)) {
                return refused(std::format("cannot write {}", log::path_str(out / fs::path(e.path))));
            }
        }
    }
    // The same checks `openA4-cli mod validate` runs (paths, file types, original-file guard, mod.json).
    const mods::Package p = mods::read_package(out, {.limits = {}, .originals = &originals});
    if (!p.ok()) {
        ExportResult r = refused(
            std::format("{} was written but is not a valid mod package: {}", log::path_str(out), package_errors(p)));
        r.written = out;
        return r;
    }
    ExportResult r{.ok = true, .notes = std::move(problems), .written = out, .files_hash = Document::files_hash(set)};
    r.message = std::format("'{}' written as mod package {} (mod '{}' {}, maps/{}, package hash {})", name_utf8(doc),
                            log::path_str(out), s.mod_id, s.version, s.folder, p.hash);
    OA4_LOG_INFO("editor.export", "{}", r.message);
    return r;
}

bool looks_like_package(const fs::path& path) {
    std::error_code ec;
    if (fs::is_regular_file(path, ec)) {
        return lower(log::path_str(path.extension())) == ".zip";
    }
    return fs::is_regular_file(path / "mod.json", ec);
}

std::vector<PackageMap> package_maps(const fs::path& package, const mods::OriginalFiles& originals) {
    OA4_LOG_SCOPE("editor::package_maps", "package={}", log::path_str(package));
    const mods::Package p = read_checked(package, originals);
    std::vector<PackageMap> out;
    for (const auto& [folder, json] : map_folders(p)) {
        PackageMap m{.folder = folder, .name = folder};
        std::vector<std::uint8_t> bytes;
        mods::ModMap parsed;
        if (!mods::read_package_file(p, json, bytes) && !mods::read_map_json(bytes, parsed)) {
            m.name = formats::game_text_to_utf8(parsed.name_in("en"));
        }
        out.push_back(std::move(m));
    }
    return out;
}

std::unique_ptr<Document> import_package_map(const fs::path& package, std::string_view folder, const Tables& tables,
                                             const mods::OriginalFiles& originals) {
    OA4_LOG_SCOPE("editor::import_package_map", "package={} folder={}", log::path_str(package), folder);
    const mods::Package p = read_checked(package, originals);
    const auto folders = map_folders(p);
    std::string chosen;
    if (folder.empty()) {
        if (folders.size() != 1) {
            std::string list;
            for (const auto& [f, json] : folders) {
                list += (list.empty() ? "" : ", ") + f;
            }
            throw EditorError(std::format("{} has {} maps ({}); name the one to open", log::path_str(package),
                                          folders.size(), list.empty() ? "none" : list));
        }
        chosen = folders.begin()->first;
    } else {
        for (const auto& [f, json] : folders) {
            if (lower(f) == lower(folder)) {
                chosen = f;
            }
        }
        if (chosen.empty()) {
            throw EditorError(std::format("{} has no map maps/{}", log::path_str(package), folder));
        }
    }
    const auto read = [&](std::string_view name) {
        const std::string want = lower(std::format("maps/{}/{}", chosen, name));
        const auto it =
            std::ranges::find_if(p.files, [&](const mods::PackageFile& f) { return lower(f.path) == want; });
        if (it == p.files.end()) {
            throw EditorError(std::format("{}: maps/{}/{} is missing", log::path_str(package), chosen, name));
        }
        std::vector<std::uint8_t> bytes;
        if (auto error = mods::read_package_file(p, it->path, bytes)) {
            throw EditorError(std::format("{}: {}: {}", log::path_str(package), it->path, *error));
        }
        return bytes;
    };
    mods::ModMap info;
    if (auto bad = mods::read_map_json(read("map.json"), info)) {
        throw EditorError(std::format("{}: maps/{}: {}", log::path_str(package), chosen, *bad));
    }
    save::SaveSet set(save::SetKind::map);
    set.set_save(false);
    set.set_marker("MAP", {});
    for (std::size_t f = 0; f < save::kMapFileCount; ++f) {
        const auto& spec = save::file_spec(static_cast<SaveFile>(f));
        set.file(spec.id) = read(spec.name);
    }
    ScenarioOptions options{.start_cash = info.start_cash, .start_date = info.start_date};
    if (const auto it = info.description.find("de"); it != info.description.end()) {
        options.description_de = it->second;
    }
    if (const auto it = info.description.find("en"); it != info.description.end()) {
        options.description_en = it->second;
    }
    const std::string label = std::format("{} maps/{}", log::path_str(package), chosen);
    auto doc =
        Document::open_set(std::move(set), tables, label, scenario_options_to_json(save::Json::object(), options));
    if (doc->av().scenario() != info.scenario) {
        OA4_LOG_WARN("editor.io", "{}: map.json scenario {} differs from the map's profile {} (AV); the map keeps {}",
                     label, info.scenario, doc->av().scenario(), doc->av().scenario());
    }
    return doc;
}

}  // namespace oa4::editor
