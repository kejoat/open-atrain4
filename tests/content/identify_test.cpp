#include "oa4/content/identify.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "fake_edition.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::content;
using namespace oa4::test;

namespace {

const FileCheck& check_of(const Identification& id, std::string_view path) {
    const auto it = std::ranges::find_if(id.files, [&](const FileCheck& c) { return c.file->path == path; });
    REQUIRE(it != id.files.end());
    return *it;
}

}  // namespace

TEST_CASE("identify a complete CD image", "[content][identify]") {
    const EditionDb db = fake_db();
    const auto source = make_image_source(fake_cd_image(cd_files()));
    CHECK(source->type() == "image");
    CHECK(source->find("HD/SAV01/SAV") != nullptr);
    const Identification id = identify(*source, db);
    REQUIRE(id.edition != nullptr);
    CHECK(id.edition->id == "test-cd");
    CHECK(id.exe_match);
    CHECK(!id.installed_layout);
    CHECK(id.exe_found == "HD/_.EXE");
    CHECK(id.complete());
    CHECK(id.count(CheckStatus::ok) == cd_files().size());
    CHECK(id.unknown.empty());
    REQUIRE(id.audio.size() == 2);
    CHECK(id.audio[0].status == CheckStatus::ok);
    CHECK(id.audio[1].status == CheckStatus::ok);
    CHECK_THAT(describe(id), ContainsSubstring("complete, can be imported"));
    CHECK_THAT(describe(id), ContainsSubstring("2 of 2 tracks match"));
}

TEST_CASE("identify reports a different rip's audio without failing", "[content][identify]") {
    const auto source = make_image_source(fake_cd_image(cd_files(), 99));
    const EditionDb db = fake_db();
    const Identification id = identify(*source, db);
    CHECK(id.complete());  // audio never blocks (rips differ in gaps/offsets)
    CHECK(id.audio[0].status == CheckStatus::mismatch);
    CHECK(id.audio[1].status == CheckStatus::ok);
    CHECK_THAT(describe(id), ContainsSubstring("track 2 differs from the reference rip"));
}

TEST_CASE("identify an installed copy (case-insensitive, extra files, lacks the CD files)", "[content][identify]") {
    const TempDir dir("installed");
    write_tree(dir.path() / "INFOGRAM" / "A4", cd_files(), "HD/", true);
    write_file(dir.path() / "INFOGRAM" / "A4" / "name.dat", text_bytes("player"));
    write_file(dir.path() / "OTHER.TXT", text_bytes("outside the game folder"));
    const auto source = open_source(dir.path());
    CHECK(source->type() == "folder");
    CHECK(source->disc() == nullptr);
    const EditionDb db = fake_db();
    const Identification id = identify(*source, db);
    REQUIRE(id.edition != nullptr);
    CHECK(id.edition->id == "test-cd");
    CHECK(id.exe_match);
    CHECK(id.installed_layout);
    CHECK(id.root == "INFOGRAM/A4/");
    CHECK(id.source_path("HD/GAME.DAT") == "INFOGRAM/A4/GAME.DAT");
    CHECK(id.source_path("MAP01/AV.DAT").empty());
    CHECK(check_of(id, "HD/GAME.DAT").status == CheckStatus::ok);
    CHECK(check_of(id, "MAP01/AV.DAT").status == CheckStatus::missing);
    CHECK(check_of(id, "INSTALL.EXE").status == CheckStatus::missing);
    CHECK(!id.complete());
    REQUIRE(id.unknown.size() == 1);
    CHECK(id.unknown[0] == "INFOGRAM/A4/NAME.DAT");
    const std::string text = describe(id);
    CHECK_THAT(text, ContainsSubstring("installed copy"));
    CHECK_THAT(text, ContainsSubstring("missing (needed) (11)"));  // 10 map files + NEWS.256
    CHECK_THAT(text, ContainsSubstring("missing (not needed, ignored): 1"));
    CHECK_THAT(text, ContainsSubstring("add the CD or a CD image"));
}

TEST_CASE("identify detects modified files and unknown EXEs", "[content][identify]") {
    const TempDir dir("modified");
    write_tree(dir.path(), floppy_files());
    write_file(dir.path() / "MAP01" / "MB.DAT", pattern(2048, 99));  // same size, other content
    write_file(dir.path() / "README.TXT", text_bytes("longer readme"));
    const EditionDb db = fake_db();
    {
        const auto source = open_source(dir.path());
        const Identification id = identify(*source, db);
        REQUIRE(id.edition != nullptr);
        CHECK(id.exe_match);
        CHECK(check_of(id, "MAP01/MB.DAT").status == CheckStatus::mismatch);
        CHECK(check_of(id, "MAP01/MB.DAT").actual_sha256 == oa4::sha256_hex(pattern(2048, 99)));
        CHECK(check_of(id, "README.TXT").status == CheckStatus::mismatch);
        CHECK(!id.complete());
        CHECK_THAT(describe(id), ContainsSubstring("README.TXT: size 13, expected 6"));
    }
    // A patched EXE of the same size: no EXE match, but the closest edition by file names is named.
    write_file(dir.path() / "_.EXE", pattern(4500, 12));
    const auto source = open_source(dir.path());
    const Identification id = identify(*source, db);
    REQUIRE(id.edition != nullptr);
    CHECK(id.edition->id == "test-floppy");
    CHECK(!id.exe_match);
    CHECK(id.exe_found == "_.EXE");
    CHECK(id.exe_sha256 == oa4::sha256_hex(pattern(4500, 12)));
    CHECK(check_of(id, "_.EXE").status == CheckStatus::mismatch);
    CHECK_THAT(describe(id), ContainsSubstring("CLOSEST MATCH"));
}

TEST_CASE("identify rejects unrelated folders and missing paths", "[content][identify]") {
    const TempDir dir("unrelated");
    write_file(dir.path() / "photo.jpg", pattern(100, 1));
    const auto source = open_source(dir.path());
    const EditionDb db = fake_db();
    const Identification id = identify(*source, db);
    CHECK(id.edition == nullptr);
    CHECK(!id.complete());
    CHECK_THAT(describe(id), ContainsSubstring("not recognised"));
    CHECK_THROWS_AS(open_source(dir.path() / "missing"), ContentError);
    CHECK_THROWS_WITH(open_source(dir.path() / "photo.jpg"), ContainsSubstring("not a readable CD image"));
}

TEST_CASE("exe-only editions are recognised but not importable", "[content][identify]") {
    EditionDb db;
    Edition known = fake_floppy_edition();
    known.files.clear();
    known.exe_only = true;
    db.add(known);
    const TempDir dir("exe-only");
    write_tree(dir.path(), floppy_files());
    const auto source = open_source(dir.path());
    const Identification id = identify(*source, db);
    REQUIRE(id.edition != nullptr);
    CHECK(id.exe_match);
    CHECK(!id.complete());
    CHECK_THAT(describe(id), ContainsSubstring("known by its EXE only"));
}
