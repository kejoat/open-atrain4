// Writers and export (roadmap M9.11): MAPnn folders, scenario as save (E6), the DOSBox copy helper, mod packages with
// the provenance guard (E5) and their import. Synthetic data only.
#include "oa4/editor/export.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/scenario.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/save/sidecar.hpp"

using namespace oa4::editor;
namespace fs = std::filesystem;
using oa4::save::SaveFile;
namespace sc = oa4::sim::cmd;

namespace {

Tables test_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

fs::path temp_dir(const std::string& name) {
    const fs::path dir = oa4::test::unique_root("oa4-export-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::vector<std::uint8_t> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    const std::string t = s.str();
    return {t.begin(), t.end()};
}

void write_file(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::unique_ptr<Document> reopen(const fs::path& dir) {
    oa4::save::IoReport report;
    auto doc = Document::open(dir, test_tables(), report);
    REQUIRE(doc != nullptr);
    return doc;
}

// A small own map with a name, an author, a license and remake-only options.
std::unique_ptr<Document> own_map(unsigned profile = 3) {
    auto doc = Document::create_blank(test_tables(), profile, "SEESTADT");
    REQUIRE(doc->execute(SetHeight{.x = 20, .y = 30, .height = 13}).ok());
    ScenarioOptions o;
    o.start_cash = 5'000'000;
    o.start_date = std::array<unsigned, 3>{3, 1, 1};
    o.description_de = "Eine kleine Stadt.";
    o.description_en = "A small town.";
    oa4::save::Json info = scenario_options_to_json(doc->map_info(), o);
    info.set("author", oa4::save::Json::string("Test Author"));
    info.set("license", oa4::save::Json::string("CC0-1.0"));
    doc->set_map_info(std::move(info));
    return doc;
}

oa4::mods::OriginalFiles no_originals() {
    return {};
}

}  // namespace

TEST_CASE("export: buses 21..30 are reported before and by a MAPnn export (#387)", "[editor][export][i387]") {
    const fs::path dir = temp_dir("extra-bus");
    auto doc = own_map(3);
    const auto warned = [](const std::vector<Finding>& f) {
        return std::ranges::any_of(f, [](const Finding& x) { return x.rule == "R-EXTRA-BUSES"; });
    };
    CHECK_FALSE(warned(validate(*doc)));
    REQUIRE(doc->execute(SimCommand{sc::VehicleBuy{.slot = 52, .model = 44, .cars = 1}}).ok());
    CHECK(warned(validate(*doc)));
    const ExportResult r = export_map(*doc, dir / "MAP03");
    REQUIRE(r.ok);  // a warning, not a refusal
    CHECK_FALSE(r.notes.empty());
}

TEST_CASE("export: a scenario save with buses 21..30 carries tweak.more_buses (#390)", "[editor][export][i390]") {
    const fs::path dir = temp_dir("extra-bus-save");
    auto doc = own_map(3);
    REQUIRE(doc->execute(SimCommand{sc::VehicleBuy{.slot = 52, .model = 44, .cars = 1}}).ok());
    REQUIRE(export_scenario_save(*doc, dir / "SAV01").ok);
    oa4::save::IoReport report;
    const auto set = oa4::save::SaveSet::read(dir / "SAV01", oa4::save::SetKind::detect, report);
    REQUIRE(report.ok());
    REQUIRE(set.sidecar_opt().has_value());
    const oa4::sim::RuleOptions rules = oa4::save::options_from_json(set.sidecar_opt()->options);
    CHECK(rules.tweak.more_buses);
    CHECK(set.sidecar_opt()->remake_only);

    // Without extra buses the options stay as the caller gave them (vanilla here).
    auto plain = own_map(3);
    REQUIRE(export_scenario_save(*plain, dir / "SAV02").ok);
    const auto set2 = oa4::save::SaveSet::read(dir / "SAV02", oa4::save::SetKind::detect, report);
    if (set2.sidecar_opt()) {
        CHECK_FALSE(oa4::save::options_from_json(set2.sidecar_opt()->options).tweak.more_buses);
    }
}

TEST_CASE("export: a MAPnn folder is byte-valid, loads in the remake and passes the validator", "[editor][export]") {
    const fs::path dir = temp_dir("map");
    auto doc = own_map(3);
    const ExportResult r = export_map(*doc, dir / "MAP03");
    INFO(r.message);
    REQUIRE(r.ok);
    CHECK(r.notes.empty());  // slot 3 = profile 3
    CHECK(count_severity(validate_folder(dir / "MAP03"), Severity::error) == 0);
    for (std::size_t f = 0; f < oa4::save::kMapFileCount; ++f) {
        const auto& spec = oa4::save::file_spec(static_cast<SaveFile>(f));
        CHECK(fs::file_size(dir / "MAP03" / std::string{spec.name}) == spec.size);
    }
    CHECK(fs::is_regular_file(dir / "MAP03" / "MAP"));
    CHECK(fs::file_size(dir / "MAP03" / "MAP") == 0);
    CHECK(fs::is_regular_file(dir / "MAP03" / "OPENA4.JSON"));
    CHECK_FALSE(fs::exists(dir / "MAP03" / "CE.DAT"));

    const auto again = reopen(dir / "MAP03");
    CHECK(again->state_hash() == r.files_hash);
    CHECK(count_severity(validate(*again), Severity::error) == 0);
    CHECK_FALSE(again->provenance().derived_from_original());
    CHECK(scenario_options_from_json(again->map_info()) == scenario_options_from_json(doc->map_info()));

    // An existing editor folder needs `overwrite`; another slot number is a note, not a refusal.
    CHECK_FALSE(export_map(*doc, dir / "MAP03").ok);
    CHECK(export_map(*doc, dir / "MAP03", {.validate = {}, .overwrite = true}).ok);
    const ExportResult other = export_map(*doc, dir / "MAP05");
    CHECK(other.ok);
    CHECK(other.notes.size() == 1);
}

TEST_CASE("export: an original map folder is never overwritten, the game media never written", "[editor][export]") {
    const fs::path dir = temp_dir("protect");
    auto doc = own_map();
    REQUIRE(export_map(*doc, dir / "MAP01").ok);
    fs::remove(dir / "MAP01" / "OPENA4.JSON");  // now it looks like an original map
    const ExportResult r = export_map(*doc, dir / "MAP01", {.validate = {}, .overwrite = true});
    CHECK_FALSE(r.ok);
    CHECK(r.message.find("did not write") != std::string::npos);
    CHECK(check_export_target(dir / "original" / "cd" / "MAP01", true).has_value());
    CHECK(check_export_target(dir / "Original" / "Floppy" / "x", true).has_value());
    CHECK_FALSE(check_export_target(dir / "original" / "drive_c" / "MAP01", false).has_value());
}

TEST_CASE("export: validator errors block every export and are returned", "[editor][export]") {
    const fs::path dir = temp_dir("blocked");
    auto doc = own_map();
    REQUIRE(export_map(*doc, dir / "src").ok);
    auto mh = read_file(dir / "src" / "MH.DAT");
    mh[10 * 128 + 10] = 20;  // two levels above its neighbours: F-TERRAIN-SPREAD
    write_file(dir / "src" / "MH.DAT", mh);
    auto bad = reopen(dir / "src");
    const ExportResult m = export_map(*bad, dir / "MAP02");
    CHECK_FALSE(m.ok);
    REQUIRE_FALSE(m.blocking.empty());
    CHECK(m.blocking.front().severity == Severity::error);
    CHECK_FALSE(fs::exists(dir / "MAP02"));
    CHECK_FALSE(export_scenario_save(*bad, dir / "SAV01").ok);
    CHECK_FALSE(export_package(*bad, dir / "pkg", {}, no_originals()).ok);
}

TEST_CASE("export: the SAVnn scenario save carries the remake-only options", "[editor][export]") {
    const fs::path dir = temp_dir("save");
    auto doc = own_map(4);
    const ExportResult r = export_scenario_save(*doc, dir / "SAV01");
    INFO(r.message);
    REQUIRE(r.ok);
    for (const char* name : {"CE.DAT", "CI.DAT", "CJ.DAT", "SAV", "OPENA4.JSON"}) {
        CHECK(fs::is_regular_file(dir / "SAV01" / name));
    }
    oa4::save::IoReport report;
    const auto set = oa4::save::SaveSet::read(dir / "SAV01", oa4::save::SetKind::detect, report);
    CHECK(report.ok());
    CHECK(set.is_save());
    const auto av = set.av();
    CHECK(av.state.cash == 5'000'000);
    CHECK((av.state.year == 3 && av.state.month == 1 && av.state.day == 1));
    CHECK(av.scenario() == 4);
    CHECK(count_severity(validate_folder(dir / "SAV01"), Severity::error) == 0);

    // Without options the save starts with the original's values (and says so).
    auto plain = Document::create_blank(test_tables(), 2, "PLAIN");
    const ExportResult p = export_scenario_save(*plain, dir / "SAV02");
    REQUIRE(p.ok);
    CHECK_FALSE(p.notes.empty());
    const auto av2 = oa4::save::SaveSet::read(dir / "SAV02", oa4::save::SetKind::detect, report).av();
    CHECK(av2.state.cash == 12'500'000);
}

TEST_CASE("export: copy to a DOSBox drive-C slot", "[editor][export]") {
    const fs::path dir = temp_dir("dosbox");
    auto doc = own_map(3);
    REQUIRE(export_map(*doc, dir / "out").ok);
    const fs::path drive_c = dir / "drive_c";
    CHECK_FALSE(copy_to_dosbox(dir / "out", drive_c, 3).ok);  // no installed game
    fs::create_directories(drive_c / "INFOGRAM" / "A4");
    CHECK_FALSE(copy_to_dosbox(dir / "out", drive_c, 11).ok);
    const ExportResult r = copy_to_dosbox(dir / "out", drive_c, 3);
    INFO(r.message);
    REQUIRE(r.ok);
    CHECK(r.written == dosbox_slot_folder(drive_c, 3));
    CHECK(r.notes.empty());
    CHECK(fs::is_regular_file(drive_c / "INFOGRAM" / "A4" / "MAP03" / "AV.DAT"));
    CHECK(r.files_hash == reopen(dir / "out")->state_hash());
    CHECK_FALSE(copy_to_dosbox(dir / "out", drive_c, 3).ok);  // exists: needs overwrite
    CHECK(copy_to_dosbox(dir / "out", drive_c, 3, true).ok);
    CHECK(copy_to_dosbox(dir / "out", drive_c, 7).notes.size() == 1);  // profile 3 in slot 7
    // A slot holding a map the editor did not write stays untouched.
    fs::remove(drive_c / "INFOGRAM" / "A4" / "MAP07" / "OPENA4.JSON");
    CHECK_FALSE(copy_to_dosbox(dir / "out", drive_c, 7, true).ok);
    // An incomplete source is refused.
    fs::remove(dir / "out" / "AT.DAT");
    CHECK_FALSE(copy_to_dosbox(dir / "out", drive_c, 4).ok);
}

TEST_CASE("export: DOSBox slots are listed, replaced only when allowed and backed up (#417)",
          "[editor][export][i417]") {
    const fs::path dir = temp_dir("dosbox-slots");
    auto doc = own_map(3);
    REQUIRE(export_map(*doc, dir / "out").ok);
    const fs::path drive_c = dir / "drive_c";
    CHECK(list_dosbox_slots(drive_c).size() == 10);                 // no installed game: ten free slots
    fs::create_directories(drive_c / "INFOGRAM" / "A4" / "SAV02");  // the game ships empty SAVnn folders
    {
        std::ofstream marker(drive_c / "INFOGRAM" / "A4" / "SAV02" / "SAV", std::ios::binary);
    }
    REQUIRE(copy_to_dosbox(dir / "out", drive_c, 3).ok);
    REQUIRE(copy_to_dosbox(dir / "out", drive_c, 5).ok);
    fs::remove(drive_c / "INFOGRAM" / "A4" / "MAP05" / "OPENA4.JSON");  // now "the game's"
    const auto slots = list_dosbox_slots(drive_c);
    REQUIRE(slots.size() == 10);
    CHECK(slots[0].state == SlotState::empty);
    CHECK(slots[2].state == SlotState::own);
    CHECK(slots[2].name == "SEESTADT");
    CHECK(slots[2].profile == 3);
    CHECK(slots[4].state == SlotState::original);
    CHECK(list_dosbox_slots(drive_c, SlotKind::save)[1].state == SlotState::empty);

    // Backup: the replaced folder is copied, a free slot has nothing to copy, an original is refused even with backup.
    ExportResult r = copy_to_dosbox(dir / "out", drive_c, 3, true, true);
    INFO(r.message);
    REQUIRE(r.ok);
    REQUIRE(r.notes.size() == 1);
    const ExportResult none = backup_dosbox_slot(drive_c, 9);
    CHECK(none.ok);
    CHECK(none.written.empty());
    std::size_t backups = 0;
    for (const auto& e : fs::directory_iterator(drive_c / "INFOGRAM" / "BACKUP")) {
        CHECK(fs::is_regular_file(e.path() / "AV.DAT"));
        ++backups;
    }
    CHECK(backups == 1);
    CHECK_FALSE(copy_to_dosbox(dir / "out", drive_c, 5, true, true).ok);
    CHECK_FALSE(fs::exists(dosbox_slot_folder(drive_c, 5) / "OPENA4.JSON"));

    // Scenario as save: into a free SAVnn at once, over an own save only after confirming.
    // A slot without AV.DAT is free, even with that marker.
    const ExportResult s1 = export_scenario_save_to_dosbox(*doc, drive_c, 2);
    INFO(s1.message);
    REQUIRE(s1.ok);
    CHECK_FALSE(export_scenario_save_to_dosbox(*doc, drive_c, 2).ok);  // now an own save: asks first
    CHECK(fs::is_regular_file(drive_c / "INFOGRAM" / "A4" / "SAV02" / "CE.DAT"));
    CHECK(list_dosbox_slots(drive_c, SlotKind::save)[1].state == SlotState::own);
    const ExportResult s2 = export_scenario_save_to_dosbox(*doc, drive_c, 2, {.validate = {}, .overwrite = true}, true);
    REQUIRE(s2.ok);
    CHECK(s2.notes.size() == 2);  // backup + how to load
    CHECK_FALSE(export_scenario_save_to_dosbox(*doc, drive_c, 11).ok);

    // The combined export: map and save in one go through a staging folder.
    const ExportResult both = export_to_dosbox(*doc, drive_c, 8, dir / "staging", {.save_slot = 4U});
    INFO(both.message);
    REQUIRE(both.ok);
    CHECK(fs::is_regular_file(dosbox_slot_folder(drive_c, 8) / "AV.DAT"));
    CHECK(fs::is_regular_file(dosbox_save_folder(drive_c, 4) / "CE.DAT"));
    CHECK_FALSE(export_to_dosbox(*doc, drive_c, 8, dir / "staging", {}).ok);  // exists: not replaced unasked
    CHECK(export_to_dosbox(*doc, drive_c, 8, dir / "staging", {.replace = true, .backup = true}).ok);
    fs::remove_all(dir);
}

TEST_CASE("export: packaging a map derived from an original map is refused (E5)", "[editor][export]") {
    const fs::path dir = temp_dir("derived");
    auto doc = own_map();
    REQUIRE(export_map(*doc, dir / "MAP01").ok);
    fs::remove(dir / "MAP01" / "OPENA4.JSON");  // a folder without editor provenance = an original map
    auto original = reopen(dir / "MAP01");
    REQUIRE(original->provenance().derived_from_original());
    const ExportResult r = export_package(*original, dir / "pkg", {.author = "A", .license = "MIT"}, no_originals());
    CHECK_FALSE(r.ok);
    CHECK(r.message.find("E5") != std::string::npos);
    CHECK_FALSE(fs::exists(dir / "pkg"));
    // A cleared copy is still derived; local exports stay allowed.
    auto cleared = Document::create_cleared_copy(*original);
    CHECK_FALSE(export_package(*cleared, dir / "pkg", {.author = "A", .license = "MIT"}, no_originals()).ok);
    CHECK(export_map(*original, dir / "MAP02").ok);
}

TEST_CASE("export: a package file equal to a known original file is refused", "[editor][export]") {
    const fs::path dir = temp_dir("guard");
    auto doc = own_map();
    REQUIRE(export_map(*doc, dir / "map").ok);
    const auto mb = read_file(dir / "map" / "MB.DAT");
    oa4::mods::OriginalFiles originals;
    originals.add(mb.size(), oa4::sha256_hex(mb), {.edition = "test", .path = "MAP01/MB.DAT"});
    const ExportResult r = export_package(*doc, dir / "pkg", {}, originals);
    CHECK_FALSE(r.ok);
    CHECK(r.message.find("MAP01/MB.DAT") != std::string::npos);
}

TEST_CASE("export: a mod package passes mod validate and round-trips", "[editor][export]") {
    const fs::path dir = temp_dir("package");
    auto doc = own_map(6);
    const auto originals = no_originals();
    for (const bool zip : {false, true}) {
        const fs::path out = dir / (zip ? "seestadt.zip" : "seestadt");
        const ExportResult r = export_package(*doc, out, {.zip = zip}, originals);
        INFO(r.message);
        REQUIRE(r.ok);
        const auto p = oa4::mods::read_package(out, {.limits = {}, .originals = &originals});
        INFO(p.label());
        REQUIRE(p.ok());
        CHECK(p.manifest->id == "map_seestadt");
        CHECK(p.manifest->contents.maps == std::vector<std::string>{"maps/seestadt"});
        CHECK(p.find("maps/seestadt/map.json") != nullptr);
        CHECK(p.find("maps/seestadt/AV.DAT") != nullptr);

        REQUIRE(looks_like_package(out));
        const auto maps = package_maps(out, originals);
        REQUIRE(maps.size() == 1);
        CHECK(maps.front().name == "SEESTADT");
        auto back = import_package_map(out, "", test_tables(), originals);
        CHECK(back->state_hash() == r.files_hash);
        CHECK(back->av().scenario() == 6);
        CHECK(scenario_options_from_json(back->map_info()) == scenario_options_from_json(doc->map_info()));
        CHECK_FALSE(back->provenance().derived_from_original());
        CHECK_FALSE(back->edited());
        // Export -> import -> export gives the same files.
        const ExportResult again = export_package(*back, dir / (zip ? "again.zip" : "again"),
                                                  {.author = "B", .license = "MIT", .zip = zip}, originals);
        REQUIRE(again.ok);
        CHECK(again.files_hash == r.files_hash);
    }
    // A saved document has the same hash as its package.
    REQUIRE(doc->save(dir / "saved").ok());
    const ExportResult r = export_package(*doc, dir / "saved-pkg", {}, originals);
    REQUIRE(r.ok);
    CHECK(import_package_map(dir / "saved-pkg", "seestadt", test_tables(), originals)->state_hash() ==
          doc->state_hash());
    CHECK_THROWS_AS(import_package_map(dir / "saved-pkg", "other", test_tables(), originals), EditorError);
}

TEST_CASE("export: a package needs an author and a license and a free folder name", "[editor][export]") {
    const fs::path dir = temp_dir("settings");
    auto doc = Document::create_blank(test_tables(), 1, "NOAUTHOR");
    CHECK_FALSE(export_package(*doc, dir / "a", {}, no_originals()).ok);
    CHECK(export_package(*doc, dir / "b", {.author = "Me", .license = "MIT"}, no_originals()).ok);
    CHECK_FALSE(
        export_package(*doc, dir / "c", {.author = "Me", .license = "MIT", .folder = "map03"}, no_originals()).ok);
}
