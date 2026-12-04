#include "oa4/content/edition.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <string>

#include "fake_edition.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::content;

namespace {

const std::string kSha(64, 'a');

std::string minimal_manifest(const std::string& extra = "") {
    return "# comment\nformat\t1\nid\tx-cd\nname\tX\nlanguage\ten\nmedium\tcd\npriority\t5\nstatus\tfull\n"
           "exe\tHD/_.EXE\nexe-size\t10\nexe-sha256\t" +
           kSha + "\ninstall-prefix\tHD/\nfile\tgame\t10\t" + kSha + "\tHD/_.EXE\n" + extra;
}

}  // namespace

TEST_CASE("normalize_path", "[content][edition]") {
    CHECK(normalize_path("hd\\Map01/av.dat") == "HD/MAP01/AV.DAT");
    CHECK(normalize_path("/a//b/") == "A/B");
    CHECK(normalize_path("").empty());
    CHECK(normalize_path("Ä.txt") == "Ä.TXT");  // only ASCII is upper-cased
}

TEST_CASE("manifest parse and format round trip", "[content][edition]") {
    const Edition ed = parse_manifest(
        minimal_manifest("audio\t2\t100\t" + kSha + "\r\nfile\tmap\t3\t" + kSha + "\tMAP01/AV.DAT\n"), "test");
    CHECK(ed.id == "x-cd");
    CHECK(ed.priority == 5);
    CHECK(ed.install_prefix == "HD/");
    REQUIRE(ed.files.size() == 2);
    CHECK(ed.files[0].path == "HD/_.EXE");  // sorted
    CHECK(ed.find_file("MAP01/AV.DAT")->kind == FileKind::map);
    CHECK(ed.find_file("MAP01/XX.DAT") == nullptr);
    REQUIRE(ed.audio.size() == 1);
    CHECK(ed.audio[0].sectors == 100);
    const Edition again = parse_manifest(format_manifest(ed), "again");
    CHECK(format_manifest(again) == format_manifest(ed));

    const Edition fake = oa4::test::fake_cd_edition();
    CHECK(format_manifest(parse_manifest(format_manifest(fake), "fake")) == format_manifest(fake));
}

TEST_CASE("manifest errors name the line and value", "[content][edition]") {
    CHECK_THROWS_WITH(parse_manifest("id\tx\n", "m.tsv"), ContainsSubstring("missing 'format' line"));
    CHECK_THROWS_WITH(parse_manifest("format\t2\n", "m.tsv"),
                      ContainsSubstring("m.tsv:1: unsupported manifest format"));
    CHECK_THROWS_WITH(parse_manifest(minimal_manifest("bogus\t1\n"), "m.tsv"),
                      ContainsSubstring("m.tsv:14: unknown key 'bogus'"));
    CHECK_THROWS_WITH(parse_manifest(minimal_manifest("file\tgame\t1\tABC\tX\n"), "m"),
                      ContainsSubstring("file sha256 'ABC'"));
    CHECK_THROWS_WITH(parse_manifest(minimal_manifest("file\tgame\t1\t" + kSha + "\tlower.dat\n"), "m"),
                      ContainsSubstring("not normalized (expected 'LOWER.DAT')"));
    CHECK_THROWS_WITH(parse_manifest(minimal_manifest("file\tvideo\t1\t" + kSha + "\tA\n"), "m"),
                      ContainsSubstring("file kind 'video'"));
    CHECK_THROWS_WITH(parse_manifest(minimal_manifest("file\tgame\t10\t" + kSha + "\tHD/_.EXE\n"), "m"),
                      ContainsSubstring("listed twice"));
    CHECK_THROWS_WITH(parse_manifest(minimal_manifest("file\tgame\t1\t" + kSha + "\n"), "m"),
                      ContainsSubstring("needs 4 tab-separated value(s), found 3"));
    std::string wrong_exe = minimal_manifest();
    wrong_exe.replace(wrong_exe.find("exe-size\t10"), 11, "exe-size\t11");
    CHECK_THROWS_WITH(parse_manifest(wrong_exe, "m"), ContainsSubstring("differ from the file line"));
    CHECK_THROWS_WITH(parse_manifest("format\t1\nid\tBad Id\n", "m"), ContainsSubstring("edition id 'Bad Id'"));
}

TEST_CASE("edition database order, replace and EXE lookup", "[content][edition]") {
    EditionDb db = oa4::test::fake_db();
    REQUIRE(db.editions().size() == 2);
    CHECK(db.editions()[0].id == "test-cd");  // priority 10 before 40
    Edition replacement = oa4::test::fake_floppy_edition();
    replacement.priority = 1;
    db.add(replacement);
    REQUIRE(db.editions().size() == 2);
    CHECK(db.editions()[0].id == "test-floppy");
    const Edition& cd = *db.find("test-cd");
    CHECK(db.find_by_exe(cd.exe_size, cd.exe_sha256).size() == 1);
    CHECK(db.find_by_exe(cd.exe_size + 1, cd.exe_sha256).empty());
    CHECK(db.find("nope") == nullptr);
}

TEST_CASE("built-in manifests parse", "[content][edition]") {
    const EditionDb db = EditionDb::builtin();
    // The reference edition must always be compiled in (ADR 0011).
    const Edition* de = db.find("de-cd");
    REQUIRE(de != nullptr);
    CHECK(!de->exe_only);
    CHECK(de->exe_size == 463185);
    CHECK(de->find_file(de->exe_path) != nullptr);
    for (const Edition& e : db.editions()) {
        INFO(e.id);
        CHECK(!e.exe_sha256.empty());
        CHECK((e.medium == "cd" || e.medium == "floppy"));
    }
}

TEST_CASE("edition folder overrides built-in data", "[content][edition]") {
    const oa4::test::TempDir dir("editions");
    oa4::test::write_file(dir.path() / "test-cd.tsv",
                          oa4::test::text_bytes(format_manifest(oa4::test::fake_cd_edition())));
    oa4::test::write_file(dir.path() / "ignored.txt", oa4::test::text_bytes("not a manifest"));
    EditionDb db = EditionDb::builtin();
    const std::size_t before = db.editions().size();
    db.load_dir(dir.path());
    CHECK(db.editions().size() == before + 1);
    CHECK(db.find("test-cd") != nullptr);
    oa4::test::write_file(dir.path() / "broken.tsv", oa4::test::text_bytes("format\t1\nid\tx\n"));
    CHECK_THROWS_WITH(db.load_dir(dir.path()), ContainsSubstring("broken.tsv"));
}
