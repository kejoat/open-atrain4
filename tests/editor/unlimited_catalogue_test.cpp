// Unlimited catalogue (roadmap M9.16, map-editor.md E7, saves.md 13): off by default (vanilla limit and DC rules), on
// it lifts the 511-stack limit; maps beyond the limit round-trip through the remake-only extension in OPENA4.JSON (AV
// scenario word 0 on disk), are refused by the DOSBox / package exports and in vanilla mode, and flagged by the
// validator. Within the limit the option changes no byte. Synthetic data only.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <filesystem>
#include <fstream>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/export.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/save/catalogue_ext.hpp"
#include "oa4/save/save_set.hpp"

using namespace oa4::editor;
namespace fs = std::filesystem;
namespace tr = oa4::sim::transport;
namespace save = oa4::save;
using Catch::Matchers::ContainsSubstring;
using save::SaveFile;

namespace {

constexpr int kLevel = 3;

fs::path temp_dir(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-unlimited-test") / name;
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

Tables test_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

// Distinct stacks for i = 0..2047, sprites below 0x80 (no towers, which the validator checks).
Stack stack_no(int i) {
    Stack s{};
    s.fill(tr::kNoSprite);
    s[kLevel] = static_cast<std::uint8_t>(i & 0x7F);
    s[kLevel + 1] = static_cast<std::uint8_t>(0x10 + (i >> 7));
    return s;
}

Command paint(int i, int x, int y) {
    return SetCellStack{.x = x, .y = y, .stack = stack_to_hex(stack_no(i))};
}

// Paints distinct stacks from row 2 on until `used` stacks are in use.
void fill_to(Document& doc, unsigned used) {
    for (int i = 0; catalogue_usage(doc.map()).db_used < used; ++i) {
        REQUIRE(i < 2000);
        REQUIRE(doc.execute(paint(i, i % 128, 2 + i / 128)).ok());
    }
}

bool has_rule(const std::vector<Finding>& f, std::string_view id, Severity s) {
    return std::ranges::any_of(f, [&](const Finding& x) { return x.rule == id && x.severity == s; });
}

}  // namespace

TEST_CASE("unlimited catalogue: off by default, the 511 limit and DC rules stay", "[editor][catalogue][m916]") {
    auto doc = Document::create_blank(test_tables(), 1, "VANILLA");
    CHECK_FALSE(doc->unlimited_catalogue());
    fill_to(*doc, kDbUsable);
    const Result r = doc->execute(paint(3000, 100, 100));
    CHECK(r.refusal == Refusal::catalogue_full);
    CHECK_THAT(r.message, ContainsSubstring("511 of 511"));
    CHECK_FALSE(doc->remake_only_catalogue());
    CHECK(doc->files()[kCatalogueImageSlot].empty());
    // The sim setter and the 2142:135e test keep the vanilla behaviour too.
    tr::MapLayers m = doc->map();
    CHECK(m.catalogue_nearly_full(1, 1));
    CHECK_FALSE(m.set_cell_sprite(100, 100, 9, 0x42));
    m.unlimited_catalogue = true;
    CHECK_FALSE(m.catalogue_nearly_full(1, 1));
    REQUIRE(m.set_cell_sprite(100, 100, 9, 0x42));
    CHECK(m.cell_types() == tr::kCellTypes + 1);
    CHECK(m.cell_sprite(100, 100, 9) == 0x42);
    CHECK(catalogue_problems(m).empty());
}

TEST_CASE("unlimited catalogue: more than 511 stacks, undo/redo and the validator", "[editor][catalogue][m916]") {
    auto doc = Document::create_blank(test_tables(), 4, "BIGCITY");
    REQUIRE(doc->set_unlimited_catalogue(true).ok());
    const std::string start = doc->state_hash();
    fill_to(*doc, 600);
    CHECK(doc->map().cell_types() > tr::kCellTypes);
    CHECK(doc->remake_only_catalogue());
    CHECK(catalogue_problems(doc->map()).empty());
    CHECK_FALSE(doc->files()[kCatalogueImageSlot].empty());
    CHECK(catalogue_entries(doc->map()).size() == 600);

    const std::vector<Finding> f = validate(*doc);
    CHECK(has_rule(f, "R-UNLIMITED-CATALOGUE", Severity::info));
    CHECK(count_severity(f, Severity::error) == 0);
    CHECK_FALSE(std::ranges::any_of(f, [](const Finding& x) { return x.rule == "F-DC-MISMATCH"; }));

    // Turning it off is refused while more than 511 stacks are in use.
    const Result off = doc->set_unlimited_catalogue(false);
    CHECK(off.refusal == Refusal::catalogue_full);
    CHECK_THAT(off.message, ContainsSubstring("600 stacks"));
    CHECK(doc->unlimited_catalogue());

    // Undo goes back through the size-changing extension; redo restores it exactly.
    const std::string full = doc->state_hash();
    while (doc->undo()) {
        CHECK(catalogue_problems(doc->map()).empty());
    }
    CHECK(doc->state_hash() == start);
    CHECK_FALSE(doc->remake_only_catalogue());
    while (doc->redo()) {
    }
    CHECK(doc->state_hash() == full);
    CHECK(catalogue_problems(doc->map()).empty());
}

TEST_CASE("unlimited catalogue: save, reopen and the remake-only files", "[editor][catalogue][m916]") {
    const fs::path dir = temp_dir("roundtrip");
    auto doc = Document::create_blank(test_tables(), 4, "BIGCITY");
    REQUIRE(doc->set_unlimited_catalogue(true).ok());
    fill_to(*doc, 700);
    const fs::path folder = dir / "MAP04";
    REQUIRE(doc->save(folder).ok());

    // The original's files keep their sizes; AV.DAT hides the scenario (the original lists an empty slot).
    for (std::size_t i = 0; i < save::kMapFileCount; ++i) {
        const save::FileSpec& spec = save::file_specs()[i];
        INFO(spec.name);
        CHECK(fs::file_size(folder / std::string(spec.name)) == spec.size);
    }
    const auto av = read_file(folder / "AV.DAT");
    CHECK(av[0] == 0);
    CHECK(av[1] == 0);
    const auto mr = read_file(folder / "MR.DAT");
    for (std::size_t i = 1; i < mr.size(); i += 2) {
        REQUIRE((mr[i] & 0x20) == 0);  // MR bit 13 stays clear
    }
    const auto ext = save::catalogue_extension(folder);
    REQUIRE(ext.has_value());
    CHECK(ext->rows > tr::kCellTypes);
    CHECK(ext->scenario == 4);
    const std::vector<Finding> folder_check = validate_folder(folder);
    CHECK(has_rule(folder_check, "R-UNLIMITED-CATALOGUE", Severity::error));

    // The remake reads it back: same state, scenario restored, option on.
    save::IoReport report;
    const save::SaveSet set = save::SaveSet::read(folder, save::SetKind::map, report);
    CHECK(set.av().scenario() == 4);
    CHECK(set.sidecar_opt()->remake_only);
    CHECK(Document::files_hash(set) == doc->state_hash());
    auto again = Document::open(folder, test_tables(), report);
    CHECK(again->state_hash() == doc->state_hash());
    CHECK(again->unlimited_catalogue());
    CHECK(again->av().scenario() == 4);
    CHECK(catalogue_entries(again->map()).size() == catalogue_entries(doc->map()).size());
    for (int x = 0; x < 128; ++x) {
        REQUIRE(cell_stack(again->map(), x, 6) == cell_stack(doc->map(), x, 6));
    }

    // Vanilla mode refuses it with a clear message; the unlimited mode loads it.
    tr::MapLayers m;
    const auto why = save::load_map_layers(set, m, false);
    REQUIRE(why.has_value());
    CHECK_THAT(*why, ContainsSubstring("tweak.unlimited_catalogue"));
    CHECK_THAT(*why, ContainsSubstring("empty slot"));
    CHECK_FALSE(save::load_map_layers(set, m, true).has_value());
    CHECK(m.unlimited_catalogue);
    CHECK(m.cell_types() == again->map().cell_types());

    // Saving the reopened document unchanged over itself writes nothing; a no-op save elsewhere is identical.
    REQUIRE(again->save(dir / "COPY").ok());
    for (const char* name : {"MB.DAT", "MR.DAT", "DB.DAT", "DC.DAT", "AV.DAT", "OPENA4.JSON"}) {
        INFO(name);
        if (std::string_view{name} == "OPENA4.JSON") {
            CHECK(save::catalogue_extension(dir / "COPY")->rows == ext->rows);
        } else {
            CHECK(read_file(dir / "COPY" / name) == read_file(folder / name));
        }
    }
}

TEST_CASE("unlimited catalogue: exports for the original refuse it", "[editor][catalogue][m916]") {
    const fs::path dir = temp_dir("exports");
    auto doc = Document::create_blank(test_tables(), 2, "BIGCITY");
    REQUIRE(doc->set_unlimited_catalogue(true).ok());
    fill_to(*doc, 520);
    const ExportResult m = export_map(*doc, dir / "MAP02");
    CHECK_FALSE(m.ok);
    CHECK_THAT(m.message, ContainsSubstring("unlimited cell catalogue"));
    CHECK_FALSE(fs::exists(dir / "MAP02" / "AV.DAT"));
    const ExportResult s = export_scenario_save(*doc, dir / "SAV02");
    CHECK_FALSE(s.ok);
    CHECK_THAT(s.message, ContainsSubstring("unlimited cell catalogue"));

    REQUIRE(doc->save(dir / "edited").ok());
    const fs::path drive_c = dir / "drive_c";
    fs::create_directories(drive_c / "INFOGRAM" / "A4");
    const ExportResult c = copy_to_dosbox(dir / "edited", drive_c, 2);
    CHECK_FALSE(c.ok);
    CHECK_THAT(c.message, ContainsSubstring("empty slot"));
    CHECK_FALSE(fs::exists(dosbox_slot_folder(drive_c, 2) / "AV.DAT"));
}

TEST_CASE("unlimited catalogue: back below the limit the map is vanilla again", "[editor][catalogue][m916]") {
    const fs::path dir = temp_dir("compact");
    auto doc = Document::create_blank(test_tables(), 3, "SHRINK");
    REQUIRE(doc->set_unlimited_catalogue(true).ok());
    fill_to(*doc, 530);
    REQUIRE(doc->save(dir / "big").ok());
    REQUIRE(save::catalogue_extension(dir / "big").has_value());
    // Repaint 40 cells of the first rows with one stack: 491 stacks remain, some still in rows >= 512.
    for (int i = 0; i < 40; ++i) {
        REQUIRE(doc->execute(paint(0, i % 128, 2 + i / 128)).ok());
    }
    CHECK(doc->remake_only_catalogue());
    CHECK(catalogue_usage(doc->map()).db_used <= kDbUsable);
    const auto before = catalogue_entries(doc->map()).size();

    // Off compacts into DB.DAT's rows (one undo step) and is then allowed.
    const std::size_t steps = doc->history().cursor();
    REQUIRE(doc->set_unlimited_catalogue(false).ok());
    CHECK_FALSE(doc->unlimited_catalogue());
    CHECK_FALSE(doc->remake_only_catalogue());
    CHECK(doc->history().cursor() == steps + 1);
    CHECK(catalogue_entries(doc->map()).size() == before);
    CHECK(catalogue_problems(doc->map()).empty());

    // Saving over the remake-only folder makes it a plain original map again.
    REQUIRE(doc->save(dir / "big").ok());
    CHECK_FALSE(save::catalogue_extension(dir / "big").has_value());
    CHECK(read_file(dir / "big" / "AV.DAT")[0] == 3);
    CHECK(count_severity(validate_folder(dir / "big"), Severity::error) == 0);
    save::IoReport report;
    CHECK_FALSE(save::SaveSet::read(dir / "big", save::SetKind::map, report).sidecar_opt()->remake_only);
    CHECK(export_map(*doc, dir / "MAP03").ok);

    // Undo brings the extended state back, and with it the option.
    REQUIRE(doc->undo());
    CHECK(doc->remake_only_catalogue());
    CHECK(doc->unlimited_catalogue());
}

TEST_CASE("unlimited catalogue: within the limit the option changes no byte", "[editor][catalogue][m916]") {
    const fs::path dir = temp_dir("identity");
    auto plain = Document::create_blank(test_tables(), 5, "SAME");
    auto lifted = Document::create_blank(test_tables(), 5, "SAME");
    REQUIRE(lifted->set_unlimited_catalogue(true).ok());
    for (int i = 0; i < 300; ++i) {
        REQUIRE(plain->execute(paint(i, i % 128, 10 + i / 128)).ok());
        REQUIRE(lifted->execute(paint(i, i % 128, 10 + i / 128)).ok());
    }
    for (int i = 0; i < 50; ++i) {  // free rows in the middle are reused the same way
        REQUIRE(plain->execute(paint(7, i, 10)).ok());
        REQUIRE(lifted->execute(paint(7, i, 10)).ok());
        REQUIRE(plain->execute(paint(400 + i, i, 11)).ok());
        REQUIRE(lifted->execute(paint(400 + i, i, 11)).ok());
    }
    CHECK(plain->state_hash() == lifted->state_hash());
    REQUIRE(plain->save(dir / "plain").ok());
    REQUIRE(lifted->save(dir / "lifted").ok());
    for (std::size_t i = 0; i < save::kMapFileCount; ++i) {
        const std::string name{save::file_specs()[i].name};
        INFO(name);
        CHECK(read_file(dir / "plain" / name) == read_file(dir / "lifted" / name));
    }
    CHECK_FALSE(save::catalogue_extension(dir / "lifted").has_value());
}

TEST_CASE("unlimited catalogue: extension bytes, compaction and malformed sidecars", "[sim][save][m916]") {
    tr::MapLayers m;
    m.unlimited_catalogue = true;
    m.db.assign(tr::kCellTypes * tr::kDbLevels, tr::kNoSprite);
    m.recount();
    CHECK(m.extension_bytes().empty());
    // 520 distinct stacks on level 5.
    for (int i = 0; i < 520; ++i) {
        REQUIRE(m.set_cell_sprite(i % 128, i / 128, 5, static_cast<std::uint8_t>(i & 0xFF)));
        REQUIRE(m.set_cell_sprite(i % 128, i / 128, 6, static_cast<std::uint8_t>(i >> 8)));
    }
    CHECK(m.extended());
    const auto blob = m.extension_bytes();
    tr::MapLayers back = m;
    back.reset_extension();
    CHECK_FALSE(back.extended());
    REQUIRE(back.load_extension(blob));
    CHECK(back.db == m.db);
    CHECK(back.mx == m.mx);
    CHECK(back.dcx == m.dcx);
    std::vector<std::uint8_t> bad = blob;
    bad[0] = 'X';
    CHECK_FALSE(back.load_extension(bad));
    CHECK_FALSE(back.load_extension(std::span(blob).first(blob.size() - 1)));

    // Too many stacks to compact; after freeing some it fits and keeps every stack.
    tr::MapLayers c = m;
    CHECK_FALSE(c.compact_catalogue());
    for (int i = 0; i < 20; ++i) {
        REQUIRE(c.set_cell_sprite(i, 0, 5, 0xFF));
        REQUIRE(c.set_cell_sprite(i, 0, 6, 0xFF));
    }
    std::vector<std::array<std::uint8_t, 16>> stacks;
    for (int i = 0; i < 520; ++i) {
        std::array<std::uint8_t, 16> s{};
        for (int l = 0; l < 16; ++l) {
            s[static_cast<std::size_t>(l)] = c.cell_sprite(i % 128, i / 128, l);
        }
        stacks.push_back(s);
    }
    REQUIRE(c.compact_catalogue());
    CHECK_FALSE(c.extended());
    for (int i = 0; i < 520; ++i) {
        for (int l = 0; l < 16; ++l) {
            REQUIRE(c.cell_sprite(i % 128, i / 128, l) ==
                    stacks[static_cast<std::size_t>(i)][static_cast<std::size_t>(l)]);
        }
    }
    tr::MapLayers r = c;
    r.recount();
    CHECK(r.dc == c.dc);

    // store/load through a set; a newer format and broken rows are refused with the reason.
    save::SaveSet set(save::SetKind::map);
    REQUIRE(save::store_map_layers(m, set));
    tr::MapLayers loaded;
    REQUIRE_FALSE(save::load_map_layers(set, loaded, true).has_value());
    CHECK(loaded.db == m.db);
    CHECK(loaded.mx == m.mx);
    save::Json ext = *set.sidecar().unknown.find(save::kCatalogueKey);
    ext.set("format", save::Json::number(2));
    save::SaveSet newer = set;
    newer.sidecar().unknown.set(std::string{save::kCatalogueKey}, ext);
    const auto why = save::load_map_layers(newer, loaded, true);
    REQUIRE(why.has_value());
    CHECK_THAT(*why, ContainsSubstring("newer release"));
    ext.set("format", save::Json::number(1));
    save::Json rows = save::Json::array();
    rows.push_back(save::Json::string("ZZ"));
    ext.set("db", rows);
    newer.sidecar().unknown.set(std::string{save::kCatalogueKey}, ext);
    CHECK(save::load_map_layers(newer, loaded, true).has_value());
}
