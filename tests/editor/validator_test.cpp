// Map validator (roadmap M9.10): one good and one bad synthetic fixture per rule, the save rule E8 (land class on
// save, unchanged documents untouched), the generated rule list, and a local-only check of the original maps.
#include "oa4/editor/validator.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/world/exe_tables.hpp"

using namespace oa4::editor;
namespace fs = std::filesystem;
using oa4::save::SaveFile;

namespace {

Tables test_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

fs::path temp_dir(const std::string& name) {
    const fs::path dir = oa4::test::unique_root("oa4-validator-test") / name;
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

// A blank map written to a folder that tests patch byte-wise. With `sidecar` = false OPENA4.JSON is removed, so the
// folder opens like an original map (provenance "original").
class Fixture {
public:
    explicit Fixture(const std::string& name, bool sidecar = true) : dir_(temp_dir(name)) {
        auto doc = Document::create_blank(test_tables(), 3, "FIXTURE");
        REQUIRE(doc->save(dir_).ok());
        if (!sidecar) {
            fs::remove(dir_ / "OPENA4.JSON");
        }
    }
    [[nodiscard]] const fs::path& dir() const { return dir_; }
    void patch(SaveFile f, std::size_t offset, std::initializer_list<std::uint8_t> bytes) const {
        const std::string name(oa4::save::file_spec(f).name);
        auto data = read_file(dir_ / name);
        REQUIRE(offset + bytes.size() <= data.size());
        std::copy(bytes.begin(), bytes.end(), data.begin() + static_cast<std::ptrdiff_t>(offset));
        write_file(dir_ / name, data);
    }
    [[nodiscard]] std::unique_ptr<Document> open(const Tables& tables) const {
        oa4::save::IoReport report;
        return Document::open(dir_, tables, report);
    }
    [[nodiscard]] std::unique_ptr<Document> open() const { return open(test_tables()); }
    [[nodiscard]] std::vector<Finding> validate() const { return oa4::editor::validate(*open()); }

private:
    fs::path dir_;
};

std::size_t count(const std::vector<Finding>& v, std::string_view id) {
    return static_cast<std::size_t>(std::ranges::count(v, id, &Finding::rule));
}
// By value: the vector is often a temporary.
std::optional<Finding> first(const std::vector<Finding>& v, std::string_view id) {
    const auto it = std::ranges::find(v, id, &Finding::rule);
    return it == v.end() ? std::nullopt : std::optional<Finding>(*it);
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

constexpr std::size_t cell(int x, int y) {
    return static_cast<std::size_t>(y) * 128 + static_cast<std::size_t>(x);
}

}  // namespace

TEST_CASE("validator: the blank template has no findings", "[editor][validator]") {
    const Fixture fx("blank");
    const auto findings = oa4::editor::validate(*fx.open(), {.track_kinds = true});
    for (const Finding& f : findings) {
        INFO(f.rule << ": " << f.message);
        CHECK(false);
    }
    CHECK(findings.empty());
}

TEST_CASE("validator: the catalogue is consistent", "[editor][validator]") {
    for (const RuleInfo& r : rule_catalogue()) {
        INFO(r.id);
        CHECK(find_rule(r.id) == &r);
        CHECK(!r.spec.empty());
        CHECK(!r.summary.empty());
        const char prefix = r.tier == RuleTier::format ? 'F' : r.tier == RuleTier::buildable ? 'B' : 'R';
        CHECK(r.id.front() == prefix);
        if (r.tier == RuleTier::format) {
            CHECK(r.severity != Severity::info);
        }
    }
}

TEST_CASE("F-FOLDER-FILES", "[editor][validator]") {
    const Fixture fx("folder");
    CHECK(validate_folder(fx.dir()).empty());
    fs::resize_file(fx.dir() / "MH.DAT", 100);
    fs::remove(fx.dir() / "DB.DAT");
    CHECK(count(validate_folder(fx.dir()), "F-FOLDER-FILES") == 2);
    CHECK(count(validate_folder(fx.dir() / "nope"), "F-FOLDER-FILES") == 1);
}

TEST_CASE("F-TERRAIN-SPREAD", "[editor][validator]") {
    const Fixture fx("terrain");
    fx.patch(SaveFile::mh, cell(10, 10), {16});  // one level above its neighbours: allowed
    CHECK(count(fx.validate(), "F-TERRAIN-SPREAD") == 0);
    fx.patch(SaveFile::mh, cell(10, 10), {20});  // two levels
    const auto bad = fx.validate();
    const auto f = first(bad, "F-TERRAIN-SPREAD");
    REQUIRE(f.has_value());
    CHECK(f->has_cell());
    CHECK(f->severity == Severity::error);
}

TEST_CASE("F-CELLTYPE-RANGE", "[editor][validator]") {
    const Fixture fx("celltype");
    fx.patch(SaveFile::mr, 2 * cell(4, 5) + 1, {0x10});  // bit 12: type 256 is a valid DB row
    CHECK(count(fx.validate(), "F-CELLTYPE-RANGE") == 0);
    fx.patch(SaveFile::mr, 2 * cell(4, 5) + 1, {0x20});  // bit 13: type 512
    const auto f = first(fx.validate(), "F-CELLTYPE-RANGE");
    REQUIRE(f.has_value());
    CHECK((f->x == 4 && f->y == 5));
}

TEST_CASE("F-CATALOGUE-UNCOUNTED and F-DC-MISMATCH", "[editor][validator]") {
    const Fixture fx("catalogue");
    // Good: a cell of type 5 with matching counts.
    fx.patch(SaveFile::mb, cell(7, 8), {5});
    fx.patch(SaveFile::dc, 2 * 5, {1, 0});
    fx.patch(SaveFile::dc, 2, {0xFF, 0x3F});  // type 1 (blank ground) loses one cell: 16383
    const auto good = fx.validate();
    CHECK(count(good, "F-CATALOGUE-UNCOUNTED") == 0);
    CHECK(count(good, "F-DC-MISMATCH") == 0);
    // Bad: the row is used but its count is 0; the recount differs.
    fx.patch(SaveFile::dc, 2 * 5, {0, 0});
    const auto bad = fx.validate();
    const auto u = first(bad, "F-CATALOGUE-UNCOUNTED");
    REQUIRE(u.has_value());
    CHECK((u->x == 7 && u->y == 8));
    CHECK(count(bad, "F-DC-MISMATCH") == 1);
    // A count for a row nobody uses: mismatch without a cell.
    fx.patch(SaveFile::dc, 2 * 5, {1, 0});
    fx.patch(SaveFile::mb, cell(7, 8), {1});
    fx.patch(SaveFile::dc, 2, {0, 0x40});  // back to 16384
    const auto m = first(fx.validate(), "F-DC-MISMATCH");
    REQUIRE(m.has_value());
    CHECK(!m->has_cell());
    CHECK(m->severity == Severity::error);
}

TEST_CASE("F-TRACK-KIND", "[editor][validator]") {
    const Fixture fx("trackkind");
    // Sprite 0x40 at level 0 of track entry 3, used by cell (2, 2).
    fx.patch(SaveFile::dr, 3 * 12, {0x40});
    fx.patch(SaveFile::mr, 2 * cell(2, 2), {3, 0});
    CHECK(count(validate(*fx.open(), {.track_kinds = true}), "F-TRACK-KIND") == 0);
    Tables t = test_tables();
    t.transport.set_u8(0x1D32U + 0x40U, 0xFE);  // kind -2: a support piece, valid
    CHECK(count(validate(*fx.open(t), {.track_kinds = true}), "F-TRACK-KIND") == 0);
    t.transport.set_u8(0x1D32U + 0x40U, 0x7F);  // kind 127: unknown
    const auto doc = fx.open(t);
    const auto f = first(validate(*doc, {.track_kinds = true}), "F-TRACK-KIND");
    REQUIRE(f.has_value());
    CHECK((f->x == 2 && f->y == 2));
    CHECK(count(validate(*doc), "F-TRACK-KIND") == 0);  // only checked with the option
}

TEST_CASE("towers: F-TOWER-RANGE, F-TOWER-STACK, B-TOWER-GROWTH, B-MA-NO-TOWER", "[editor][validator]") {
    const Fixture fx("tower");
    // Row 9 has a tower sprite at level 3; the cell (6, 6) uses it. Counts stay consistent.
    fx.patch(SaveFile::db, 9 * 16 + 3, {0x96});
    fx.patch(SaveFile::mb, cell(6, 6), {9});
    fx.patch(SaveFile::dc, 2 * 9, {1, 0});
    fx.patch(SaveFile::dc, 2, {0xFF, 0x3F});
    fx.patch(SaveFile::ma, cell(6, 6), {0x11});  // 2 storeys built, target 1... built 1 <= target 1
    const auto good = fx.validate();
    CHECK(count(good, "F-TOWER-RANGE") == 0);
    CHECK(count(good, "F-TOWER-STACK") == 0);
    CHECK(count(good, "B-TOWER-GROWTH") == 0);
    CHECK(count(good, "B-MA-NO-TOWER") == 0);

    fx.patch(SaveFile::ma, cell(6, 6), {0x13});  // built 3 > target 1
    const auto g = first(fx.validate(), "B-TOWER-GROWTH");
    REQUIRE(g.has_value());
    CHECK(g->severity == Severity::warning);
    CHECK((g->x == 6 && g->y == 6));

    fx.patch(SaveFile::ma, cell(6, 6), {0x11});
    fx.patch(SaveFile::db, 9 * 16 + 5, {0x01});  // a sprite above the tower
    CHECK(count(fx.validate(), "F-TOWER-STACK") == 1);
    fx.patch(SaveFile::db, 9 * 16 + 5, {0xFF});

    fx.patch(SaveFile::db, 9 * 16 + 3, {0xFF});
    fx.patch(SaveFile::db, 9 * 16 + 12, {0x96});  // level 12, 2 storeys: 12 + 2 + 1 = 15 fits
    CHECK(count(fx.validate(), "F-TOWER-RANGE") == 0);
    fx.patch(SaveFile::ma, cell(6, 6), {0x33});  // 4 storeys at level 12
    const auto r = first(fx.validate(), "F-TOWER-RANGE");
    REQUIRE(r.has_value());
    CHECK(r->severity == Severity::error);

    fx.patch(SaveFile::ma, cell(20, 20), {0x91});  // MA without a tower sprite
    const auto n = first(fx.validate(), "B-MA-NO-TOWER");
    REQUIRE(n.has_value());
    CHECK((n->x == 20 && n->y == 20));
}

TEST_CASE("stations and stops: F-STOP-DENSE, F-STOP-POSITION, F-STOP-NAME", "[editor][validator]") {
    const Fixture fx("stops");
    constexpr std::size_t kAs = 60;
    fx.patch(SaveFile::as, 0, {5, 5});
    fx.patch(SaveFile::as, 0x10, {'A', 'B', 'C', ' '});
    const auto good = fx.validate();
    CHECK(count(good, "F-STOP-DENSE") + count(good, "F-STOP-POSITION") + count(good, "F-STOP-NAME") == 0);

    fx.patch(SaveFile::as, 0x10, {0x01});
    const auto name = first(fx.validate(), "F-STOP-NAME");
    REQUIRE(name.has_value());
    CHECK((name->x == 5 && name->y == 5));
    fx.patch(SaveFile::as, 0x10, {'A'});

    fx.patch(SaveFile::as, kAs, {9, 9});  // record 1 right after record 0: dense
    CHECK(count(fx.validate(), "F-STOP-DENSE") == 0);
    fx.patch(SaveFile::as, 0, {0, 0});  // record 0 free, record 1 in use
    const auto dense = first(fx.validate(), "F-STOP-DENSE");
    REQUIRE(dense.has_value());
    CHECK((dense->x == 9 && dense->y == 9));

    fx.patch(SaveFile::as, 0, {200, 5});
    CHECK(count(fx.validate(), "F-STOP-POSITION") == 1);
    fx.patch(SaveFile::sb, 0, {3, 0xF0});  // bus stop outside the map (y = 240)
    CHECK(count(fx.validate(), "F-STOP-POSITION") == 2);
}

TEST_CASE("junctions: F-JUNCTION-TERMINATOR, F-JUNCTION-POSITION", "[editor][validator]") {
    const Fixture fx("junctions");
    fx.patch(SaveFile::ap, 0, {5, 5, 3});
    fx.patch(SaveFile::pb, 0, {6, 6, 3});
    const auto good = fx.validate();
    CHECK(count(good, "F-JUNCTION-TERMINATOR") + count(good, "F-JUNCTION-POSITION") == 0);

    fx.patch(SaveFile::ap, 7 * 3, {8, 9, 3});  // record 3 behind two free records
    const auto t = first(fx.validate(), "F-JUNCTION-TERMINATOR");
    REQUIRE(t.has_value());
    CHECK((t->x == 8 && t->y == 9));
    fx.patch(SaveFile::ap, 7 * 3, {0, 0, 0});

    fx.patch(SaveFile::pb, 0, {250, 6, 3});
    CHECK(count(fx.validate(), "F-JUNCTION-POSITION") == 1);
    fx.patch(SaveFile::pb, 23 * 5, {1, 1, 1});
    CHECK(count(fx.validate(), "F-JUNCTION-TERMINATOR") == 1);
}

TEST_CASE(
    "stations and junctions on the map: F-STOP-DUPLICATE, F-STOP-STAGE, F-STOP-PIECE, F-JUNCTION-DUPLICATE, "
    "F-JUNCTION-CELL, B-JUNCTION-RECORD, B-PORTAL-EDGE",
    "[editor][validator]") {
    constexpr std::size_t kAs = 60;
    constexpr std::size_t kSb = 52;
    const Fixture fx("stop-pieces");
    const auto with_tables = [&] { return oa4::editor::validate(*fx.open(), {.track_kinds = true}); };
    // A bus stop record on a cell without the stop sprite; a station record with P = 1 but no station track.
    fx.patch(SaveFile::sb, 0, {7, 7, 3, 0x05});
    fx.patch(SaveFile::as, 0, {9, 9, 3, 0x17});
    fx.patch(SaveFile::as, 0x3A, {0x01, 0x00});
    auto f = with_tables();
    CHECK(count(f, "F-STOP-PIECE") == 2);
    CHECK(count(f, "F-STOP-STAGE") == 0);
    CHECK(count(fx.validate(), "F-STOP-PIECE") == 0);  // needs the tables
    fx.patch(SaveFile::as, 0x3A, {0x05});
    CHECK(count(fx.validate(), "F-STOP-STAGE") == 1);
    fx.patch(SaveFile::as, 0x3A, {0x00});  // P = 0: a refused build, no pieces expected
    fx.patch(SaveFile::as, kAs, {9, 9, 3, 0x17});
    fx.patch(SaveFile::sb, kSb, {8, 7, 3, 0x05});
    f = fx.validate();
    CHECK(count(f, "F-STOP-DUPLICATE") == 1);
    CHECK(count(f, "F-STOP-STAGE") == 0);

    const Fixture jx("junction-pieces");
    jx.patch(SaveFile::ap, 0, {5, 5, 3});
    jx.patch(SaveFile::ap, 7, {5, 5, 3});
    f = jx.validate();
    CHECK(count(f, "F-JUNCTION-DUPLICATE") == 1);
    CHECK(count(f, "F-JUNCTION-CELL") == 2);
    // A switch, a road junction and portals through the document: records missing, one portal off the edge band.
    auto doc = jx.open();
    REQUIRE(doc->execute(SetTrackSprite{.x = 5, .y = 5, .level = 3, .sprite = 0x52}).ok());
    REQUIRE(doc->execute(SetTrackSprite{.x = 20, .y = 20, .level = 3, .sprite = 0x8E}).ok());
    REQUIRE(doc->execute(SetTrackSprite{.x = 1, .y = 40, .level = 3, .sprite = 0x08}).ok());
    REQUIRE(doc->execute(SetTrackSprite{.x = 40, .y = 40, .level = 3, .sprite = 0x08}).ok());
    f = oa4::editor::validate(*doc);
    CHECK(count(f, "F-JUNCTION-CELL") == 0);
    CHECK(count(f, "B-JUNCTION-RECORD") == 1);
    const auto portal = first(f, "B-PORTAL-EDGE");
    REQUIRE(portal.has_value());
    CHECK((portal->x == 40 && portal->y == 40));
    CHECK(count(f, "B-PORTAL-EDGE") == 1);
}

TEST_CASE("vehicles: F-VEHICLE-RECORD, F-VEHICLE-CELL, F-VEHICLE-OVERLAP", "[editor][validator]") {
    const Fixture fx("vehicles");
    constexpr std::size_t kRec = 64;
    const auto set_vehicle = [&](std::size_t slot, std::uint8_t model, std::uint8_t cars, std::uint8_t x,
                                 std::uint8_t y) {
        fx.patch(SaveFile::at, slot * kRec, {0x01, model});  // on the map
        fx.patch(SaveFile::at, slot * kRec + 2, {x, y, 3});  // car 0
        fx.patch(SaveFile::at, slot * kRec + 0x17, {cars});
        fx.patch(SaveFile::at, slot * kRec + 0x1C, {2});
    };
    set_vehicle(0, 1, 1, 10, 10);
    set_vehicle(1, 2, 1, 11, 10);
    set_vehicle(30, 43, 1, 12, 10);
    const auto good = fx.validate();
    CHECK(count(good, "F-VEHICLE-RECORD") + count(good, "F-VEHICLE-CELL") + count(good, "F-VEHICLE-OVERLAP") == 0);

    set_vehicle(2, 50, 1, 13, 10);  // a bus model in a train slot
    CHECK(count(fx.validate(), "F-VEHICLE-RECORD") == 1);
    set_vehicle(2, 3, 7, 13, 10);  // 7 cars
    CHECK(count(fx.validate(), "F-VEHICLE-RECORD") == 1);
    set_vehicle(2, 3, 1, 13, 10);
    fx.patch(SaveFile::at, 2 * kRec + 0x1C, {9});  // state 9
    CHECK(count(fx.validate(), "F-VEHICLE-RECORD") == 1);
    fx.patch(SaveFile::at, 2 * kRec + 0x1C, {2});
    fx.patch(SaveFile::at, 2 * kRec + 0x3F, {'X'});  // name runs to the last byte
    CHECK(count(fx.validate(), "F-VEHICLE-RECORD") == 1);
    fx.patch(SaveFile::at, 2 * kRec + 0x3F, {0});

    set_vehicle(2, 3, 1, 200, 10);
    CHECK(count(fx.validate(), "F-VEHICLE-CELL") == 1);
    set_vehicle(2, 3, 1, 10, 10);  // same cell as slot 0
    const auto o = first(fx.validate(), "F-VEHICLE-OVERLAP");
    REQUIRE(o.has_value());
    CHECK((o->x == 10 && o->y == 10));
}

TEST_CASE("F-SUBSIDIARY-TABLE", "[editor][validator]") {
    const Fixture fx("subsidiaries");
    fx.patch(SaveFile::av, 0x0E14, {1, 0});  // category 0: one subsidiary
    fx.patch(SaveFile::av, 0x0994, {7, 6});  // y (low), x (high) of entry 0
    CHECK(count(fx.validate(), "F-SUBSIDIARY-TABLE") == 0);
    fx.patch(SaveFile::av, 0x0994, {200, 6});
    CHECK(count(fx.validate(), "F-SUBSIDIARY-TABLE") == 1);
    fx.patch(SaveFile::av, 0x0994, {7, 6});
    fx.patch(SaveFile::av, 0x0E14, {0x58, 0x02});  // 600
    CHECK(count(fx.validate(), "F-SUBSIDIARY-TABLE") == 1);
}

TEST_CASE("AV rules: F-AV-SCENARIO, F-AV-NAME, F-AV-ZOOM, F-AV-CHECK", "[editor][validator]") {
    const Fixture fx("av");
    const auto good = fx.validate();
    CHECK(count(good, "F-AV-SCENARIO") + count(good, "F-AV-NAME") + count(good, "F-AV-ZOOM") +
              count(good, "F-AV-CHECK") ==
          0);
    fx.patch(SaveFile::av, 0x56, {0, 0});  // window 1 zoom 0: the original divides by it
    CHECK(count(fx.validate(), "F-AV-ZOOM") == 1);
    fx.patch(SaveFile::av, 0x56, {3, 0});
    CHECK(count(fx.validate(), "F-AV-ZOOM") == 1);
    fx.patch(SaveFile::av, 0x56, {2, 0});
    CHECK(count(fx.validate(), "F-AV-ZOOM") == 0);
    fx.patch(SaveFile::av, 0, {0, 0});
    CHECK(count(fx.validate(), "F-AV-SCENARIO") == 1);
    fx.patch(SaveFile::av, 0, {11, 0});
    CHECK(count(fx.validate(), "F-AV-SCENARIO") == 1);
    fx.patch(SaveFile::av, 0, {3, 0});
    fx.patch(SaveFile::av, 0x20, {0x01});
    CHECK(count(fx.validate(), "F-AV-NAME") == 1);
    fx.patch(SaveFile::av, 0x20, {'F'});
    const std::uint8_t v = fx.open()->av().raw[0x46];
    fx.patch(SaveFile::av, 0x46, {static_cast<std::uint8_t>(v + 1)});
    const auto c = first(fx.validate(), "F-AV-CHECK");
    REQUIRE(c.has_value());
    CHECK(c->severity == Severity::warning);
}

TEST_CASE("R rules", "[editor][validator]") {
    const Fixture fx("remake");
    const auto doc = fx.open();
    CHECK(count(validate(*doc), "R-REMAKE-OPTIONS") == 0);
    CHECK(count(validate(*doc), "R-DERIVED-LOCAL") == 0);
    oa4::save::Json info = oa4::save::Json::object();
    info.set("remake_only", oa4::save::Json::object());
    doc->set_map_info(std::move(info));
    const auto r = first(validate(*doc), "R-REMAKE-OPTIONS");
    REQUIRE(r.has_value());
    CHECK(r->severity == Severity::info);

    const Fixture original("remake-original", false);
    const auto d = first(original.validate(), "R-DERIVED-LOCAL");
    REQUIRE(d.has_value());
    CHECK(d->severity == Severity::info);
}

TEST_CASE("known oddities of an unchanged original are info, edited copies get the full severity",
          "[editor][validator]") {
    const Fixture fx("oddity", false);
    fx.patch(SaveFile::dc, 2 * 9, {4, 0});  // a count for a row nobody uses
    const auto doc = fx.open();
    REQUIRE(doc->provenance().origin == Origin::original);
    auto findings = validate(*doc);
    const auto f = first(findings, "F-DC-MISMATCH");
    REQUIRE(f.has_value());
    CHECK(f->severity == Severity::info);
    CHECK(count_severity(findings, Severity::error) == 0);
    REQUIRE(doc->execute(SetHeight{.x = 3, .y = 3, .height = 13}).ok());
    REQUIRE(doc->edited());
    findings = validate(*doc);
    const auto f2 = first(findings, "F-DC-MISMATCH");
    REQUIRE(f2.has_value());
    CHECK(f2->severity == Severity::warning);  // E7: repaired on save
}

TEST_CASE("E8: unchanged documents save byte-identically and are never rewritten", "[editor][validator]") {
    const Fixture fx("e8-unchanged", false);
    // Land class bits that a recompute would clear.
    fx.patch(SaveFile::mr, 2 * cell(30, 30) + 1, {0x0C});
    fx.patch(SaveFile::mr, 2 * cell(31, 30) + 1, {0x04});
    const auto doc = fx.open();
    CHECK_FALSE(doc->edited());

    const fs::path copy = temp_dir("e8-unchanged-copy");
    REQUIRE(doc->save(copy).ok());
    for (std::size_t i = 0; i < oa4::save::kMapFileCount; ++i) {
        const std::string name(oa4::save::file_specs()[i].name);
        INFO(name);
        CHECK(read_file(copy / name) == read_file(fx.dir() / name));
    }
    // Over its own folder nothing is written (no OPENA4.JSON appears).
    REQUIRE(doc->save(fx.dir()).ok());
    CHECK_FALSE(fs::exists(fx.dir() / "OPENA4.JSON"));
}

TEST_CASE("E8: an edited document gets the land class of the whole map recomputed on save", "[editor][validator]") {
    const Fixture fx("e8-edited", false);
    fx.patch(SaveFile::mr, 2 * cell(30, 30) + 1, {0x0C});
    const auto doc = fx.open();
    REQUIRE(doc->execute(SetHeight{.x = 3, .y = 3, .height = 13}).ok());
    REQUIRE(doc->edited());
    // write_copy leaves the document alone, but the written MR is recomputed.
    const fs::path copy = temp_dir("e8-edited-copy");
    REQUIRE(doc->write_copy(copy).ok());
    CHECK((read_file(copy / "MR.DAT")[2 * cell(30, 30) + 1] & 0x0C) == 0);
    CHECK((doc->map().mr[cell(30, 30)] & 0x0C00U) == 0x0C00U);
    // save() adopts it.
    const fs::path out = temp_dir("e8-edited-out");
    REQUIRE(doc->save(out).ok());
    CHECK((read_file(out / "MR.DAT")[2 * cell(30, 30) + 1] & 0x0C) == 0);
    CHECK((doc->map().mr[cell(30, 30)] & 0x0C00U) == 0);
    CHECK_FALSE(doc->dirty());
}

TEST_CASE("the rule list covers the catalogue", "[editor][validator]") {
    const std::string md = rules_markdown();
    for (const RuleInfo& r : rule_catalogue()) {
        CHECK(md.find(std::string(r.id)) != std::string::npos);
    }
}

TEST_CASE("original maps report no format errors (A4_TEST_MAPS)", "[editor][validator][real]") {
    const std::string maps = env("A4_TEST_MAPS");
    if (maps.empty()) {
        SKIP("A4_TEST_MAPS not set");
    }
    Tables tables;
    bool kinds = false;
    if (const std::string exe = env("A4_TEST_EXE"); !exe.empty()) {
        tables = tables_from_game(oa4::world::read_exe_tables(oa4::formats::FileSource(exe)));
        kinds = true;
    }
    std::istringstream list(maps);
    std::string folder;
    while (std::getline(list, folder, ';')) {
        if (folder.empty()) {
            continue;
        }
        INFO(folder);
        oa4::save::IoReport report;
        const auto doc = Document::open(folder, tables, report);
        const auto findings = validate(*doc, {.track_kinds = kinds});
        std::cout << folder << ": " << count_severity(findings, Severity::error) << " errors, "
                  << count_severity(findings, Severity::warning) << " warnings, "
                  << count_severity(findings, Severity::info) << " info\n";
        for (const Finding& f : findings) {
            if (f.severity == Severity::info) {
                std::cout << "  info [" << f.rule << "] (" << f.x << ", " << f.y << ") " << f.message << "\n";
            } else {
                INFO(f.rule << " (" << f.x << ", " << f.y << ") " << f.message);
                CHECK(f.severity != Severity::error);
            }
        }
    }
}
