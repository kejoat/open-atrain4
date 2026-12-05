// Round trips of the map editor (roadmap M9.12): a map built from the blank template with every kind of content
// (terrain, painted ground, an office tower, a rail line with a station, a road with a bus stop, a train and a bus with
// schedules, scenario settings and remake-only options) saves, opens and saves again byte-identically (OPENA4.JSON
// included), survives the MAPnn export and the package export -> import -> export unchanged, and the local-only test
// opens the player's original maps and saves them unchanged byte for byte, also after edits that were undone.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "command_fuzz.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/export.hpp"
#include "oa4/editor/scenario.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/editor/vehicle_tools.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/world/exe_tables.hpp"

using namespace oa4::editor;
namespace fs = std::filesystem;
namespace sc = oa4::sim::cmd;
namespace tr = oa4::sim::transport;

namespace {

Tables test_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

fs::path temp_dir(const std::string& name) {
    const fs::path dir = oa4::test::unique_root("oa4-roundtrip-test") / name;
    fs::remove_all(dir);
    return dir;
}

std::vector<std::uint8_t> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    const std::string t = s.str();
    return {t.begin(), t.end()};
}

// Every file of `a` exists in `b` with the same bytes; `game_only` compares only the 13 map files.
void check_same(const fs::path& a, const fs::path& b, bool game_only = false) {
    std::size_t n = 0;
    for (const auto& entry : fs::directory_iterator(a)) {
        const std::string name = entry.path().filename().string();
        if (game_only && name == oa4::save::kSidecarFileName) {
            continue;
        }
        INFO(name);
        REQUIRE(fs::exists(b / name));
        CHECK(read_file(entry.path()) == read_file(b / name));
        ++n;
    }
    CHECK(n >= oa4::save::kMapFileCount);
}

// The 13 map files of `a` and `b` are equal (marker files and the sidecar are not game files: saves.md 1).
void check_same_game_files(const fs::path& a, const fs::path& b) {
    for (std::size_t i = 0; i < oa4::save::kMapFileCount; ++i) {
        const std::string name(oa4::save::file_specs()[i].name);
        INFO(name);
        REQUIRE(fs::exists(b / name));
        CHECK(read_file(a / name) == read_file(b / name));
    }
}

std::unique_ptr<Document> reopen(const fs::path& dir, const Tables& tables = test_tables()) {
    oa4::save::IoReport report;
    auto doc = Document::open(dir, tables, report);
    REQUIRE(report.ok());
    return doc;
}

MapCell step(const Document& doc, MapCell c, int d, int n = 1) {
    for (int k = 0; k < n; ++k) {
        const tr::Cell p = tr::neighbour(doc.network().tables, c.x, c.y, d);
        c = {p.x, p.y};
    }
    return c;
}

void ok(Document& doc, const Command& c) {
    const Result r = doc.execute(c);
    INFO(to_string(c) << ": " << r.message);
    REQUIRE(r.ok());
}

// The M9 exit map in small: every content kind the editor makes.
std::unique_ptr<Document> full_map() {
    auto doc = Document::create_blank(test_tables(), 4, "RUNDREISE");
    Document& d = *doc;
    const auto& tables = d.network().tables;
    ok(d, TerrainEdit{.tool = "raise", .x = 100, .y = 100, .radius = 3, .strength = 8, .height = 12});
    Stack ground{};
    ground.fill(0xFF);
    ground[0] = 0x36;
    ground[3] = 0xB0;
    ok(d, SetCellStack{.x = 20, .y = 90, .stack = stack_to_hex(ground)});
    ok(d, SetTower{.x = 24, .y = 90, .sprite = 0x98, .built = 1, .target = 3, .growing = 1, .protect = 1});
    const MapCell cursor{40, 40};
    const MapCell row = step(d, cursor, 7);
    ok(d, SimCommand{track_drag_command(tables, tr::TrackTool::rail, false, row, step(d, row, 5, 12), 3)});
    ok(d, SimCommand{station_command(false, 1, false, cursor, 3)});
    const MapCell road{60, 70};
    ok(d, SimCommand{track_drag_command(tables, tr::TrackTool::road, false, road, step(d, road, 3, 8), 3)});
    ok(d, SimCommand{station_command(true, 3, false, step(d, step(d, road, 3, 2), 1), 3)});
    ok(d, SetStopName{.bus = 0, .record = 0, .name = "Hauptbahnhof"});
    ok(d, SimCommand{sc::VehicleBuy{.slot = 0, .model = 18, .cars = 3}});
    ok(d, SetVehicleName{.slot = 0, .name = "Nord-Süd"});
    ok(d, SimCommand{place_command(0, step(d, row, 5, 9), 3)});
    ok(d, SimCommand{sc::VehicleBuy{.slot = 31, .model = 43, .cars = 1}});
    ok(d, SimCommand{place_command(31, step(d, road, 3, 6), 3)});
    ok(d, SimCommand{sc::ScheduleSet{.slot = 0, .stop = 0, .departure = 9, .pm = 1, .turn = 0}});
    ok(d, SimCommand{sc::ScheduleMonths{.slot = 0, .mask = 0x0801}});
    ok(d, SetTrackPiece{.x = 90, .y = 20, .level = 3, .sprite = 0x50});
    ok(d, SetJunctionChoice{.x = 90, .y = 20, .level = 3, .slot = 0, .field = 0, .value = 1});
    ok(d, SetStartCamera{.window = 0, .x = 30, .y = 20, .zoom = 2, .level = 12});
    ok(d, SetLoan{.slot = 1, .amount = 200'000, .rate = 60, .year = 2, .month = 3, .day = 31});
    ok(d, SetStammkapital{.amount = 2'500'000});
    ok(d, SetEconomyIndex{.value = 130});
    ScenarioOptions o;
    o.start_cash = 6'000'000;
    o.description_de = "Alles drin.";
    o.description_en = "Everything inside.";
    oa4::save::Json info = scenario_options_to_json(d.map_info(), o);
    info.set("author", oa4::save::Json::string("Test"));
    info.set("license", oa4::save::Json::string("CC0-1.0"));
    d.set_map_info(std::move(info));
    return doc;
}

std::string env(const char* name) {
    std::string value;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, name) == 0 && raw != nullptr) {
        value = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv(name)) {  // NOLINT(concurrency-mt-unsafe)
        value = v;
    }
#endif
    return value;
}

}  // namespace

TEST_CASE("round trip: blank template -> save -> open -> save is byte-identical", "[editor][roundtrip]") {
    for (const bool full : {false, true}) {
        INFO("full map " << full);
        auto doc = full ? full_map() : Document::create_blank(test_tables(), 2, "LEER");
        const fs::path a = temp_dir(full ? "full-a" : "blank-a");
        const fs::path b = temp_dir(full ? "full-b" : "blank-b");
        const fs::path c = temp_dir(full ? "full-c" : "blank-c");
        REQUIRE(doc->save(a).ok());
        auto again = reopen(a);
        CHECK(again->state_hash() == doc->state_hash());
        CHECK(again->map_info().dump() == doc->map_info().dump());
        CHECK(again->network().vehicles == doc->network().vehicles);
        CHECK_FALSE(again->dirty());
        REQUIRE(again->save(b).ok());
        check_same(a, b);
        check_same(b, a);
        // A third generation through Save as of an edited-then-undone document stays the same too.
        REQUIRE(again->execute(SetHeight{.x = 3, .y = 3, .height = 13}).ok());
        REQUIRE(again->undo());
        REQUIRE(again->save(c).ok());
        check_same(a, c);
        CHECK(count_severity(validate(*again, {.track_kinds = true}), Severity::error) == 0);
    }
}

TEST_CASE("round trip: MAPnn export and package export -> import -> export keep vehicles and towers",
          "[editor][roundtrip]") {
    auto doc = full_map();
    REQUIRE(doc->network().vehicles[0].on_map());
    REQUIRE(doc->network().vehicles[31].on_map());
    const fs::path dir = temp_dir("export");
    const ExportResult map = export_map(*doc, dir / "MAP04");
    INFO(map.message);
    REQUIRE(map.ok);
    auto opened = reopen(dir / "MAP04");
    CHECK(opened->state_hash() == map.files_hash);
    CHECK(opened->network().vehicles == doc->network().vehicles);
    CHECK(opened->map().ma == doc->map().ma);  // the tower's MA byte
    CHECK(opened->map().db == doc->map().db);
    CHECK(opened->av().state.loan_slots[1].amount == doc->av().state.loan_slots[1].amount);
    CHECK(scenario_options_from_json(opened->map_info()) == scenario_options_from_json(doc->map_info()));
    // The exported folder saves unchanged.
    REQUIRE(opened->save(dir / "MAP04-again").ok());
    check_same(dir / "MAP04", dir / "MAP04-again", true);

    const oa4::mods::OriginalFiles originals{};
    for (const bool zip : {false, true}) {
        INFO("zip " << zip);
        const fs::path out = dir / (zip ? "pkg.zip" : "pkg");
        const ExportResult p = export_package(*doc, out, {.zip = zip}, originals);
        INFO(p.message);
        REQUIRE(p.ok);
        CHECK(p.files_hash == map.files_hash);
        auto back = import_package_map(out, "", test_tables(), originals);
        CHECK(back->state_hash() == p.files_hash);
        CHECK(back->network().vehicles == doc->network().vehicles);
        CHECK(back->map().ma == doc->map().ma);
        const ExportResult again = export_package(*back, dir / (zip ? "pkg2.zip" : "pkg2"),
                                                  {.author = "B", .license = "MIT", .zip = zip}, originals);
        REQUIRE(again.ok);
        CHECK(again.files_hash == p.files_hash);
        auto twice = import_package_map(dir / (zip ? "pkg2.zip" : "pkg2"), "", test_tables(), originals);
        CHECK(twice->state_hash() == back->state_hash());
        CHECK(twice->network().vehicles == back->network().vehicles);
    }
}

TEST_CASE("round trip: undo/redo across saves keeps the saved files reproducible", "[editor][roundtrip]") {
    auto doc = full_map();
    const fs::path dir = temp_dir("undo");
    const std::string full_hash = doc->state_hash();
    const std::size_t steps = doc->history().cursor();
    REQUIRE(steps > 20);
    REQUIRE(doc->save(dir / "a").ok());
    const std::string saved = doc->state_hash();  // E8: the land class may be adopted on save
    while (doc->undo()) {
    }
    CHECK(doc->dirty());
    for (std::size_t k = 0; k < steps; ++k) {
        REQUIRE(doc->redo());
    }
    CHECK(doc->state_hash() == full_hash);
    // The redo tail ends where the document was before the save; the save adopted the land class, so the file set is
    // the one written at the first save.
    REQUIRE(doc->save(dir / "b").ok());
    CHECK(doc->state_hash() == saved);
    check_same(dir / "a", dir / "b", true);
}

TEST_CASE("original maps: no-op open/save is byte-identical, also after undone edits (A4_TEST_MAPS)",
          "[editor][roundtrip][real]") {
    const std::string maps = env("A4_TEST_MAPS");
    if (maps.empty()) {
        SKIP("A4_TEST_MAPS not set");
    }
    Tables tables = test_tables();
    if (const std::string exe = env("A4_TEST_EXE"); !exe.empty()) {
        tables = tables_from_game(oa4::world::read_exe_tables(oa4::formats::FileSource(exe)));
    }
    std::istringstream list(maps);
    std::string folder;
    std::size_t n = 0;
    while (std::getline(list, folder, ';')) {
        if (folder.empty()) {
            continue;
        }
        INFO(folder);
        ++n;
        auto doc = reopen(folder, tables);
        CHECK_FALSE(doc->edited());
        const fs::path out = temp_dir("original-" + std::to_string(n));
        REQUIRE(doc->save(out).ok());
        check_same_game_files(folder, out);

        // Edits of every family, undone, leave an unchanged document that saves the original bytes again.
        std::vector<std::uint8_t> noise(600);
        std::uint32_t x = static_cast<std::uint32_t>(n) * 2654435761U + 7U;
        for (auto& b : noise) {
            x ^= x << 13U;
            x ^= x >> 17U;
            x ^= x << 5U;
            b = static_cast<std::uint8_t>(x);
        }
        oa4::editor::fuzz::ByteReader in(noise);
        unsigned applied = 0;
        for (int k = 0; k < 40; ++k) {
            applied += doc->execute(oa4::editor::fuzz::detail::command(in, *doc, true)).ok() ? 1U : 0U;
        }
        INFO("commands applied: " << applied);
        while (doc->undo()) {
        }
        CHECK_FALSE(doc->edited());
        const fs::path out2 = temp_dir("original-undone-" + std::to_string(n));
        REQUIRE(doc->save(out2).ok());
        check_same_game_files(folder, out2);
    }
    CHECK(n > 0);
}
