#include "oa4/content/importer.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <string>
#include <vector>

#include "fake_edition.hpp"
#include "oa4/content/flac.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::content;
using namespace oa4::test;
namespace formats = oa4::formats;

namespace {

// Writes the fake CD as BIN/CUE files so the importer can open it by path like a real image.
fs::path write_cd_image(const fs::path& dir) {
    const formats::DiscImage image = fake_cd_image(cd_files());
    const auto& source = *image.tracks()[0].source;  // one BIN with all tracks
    Bytes bin(static_cast<std::size_t>(source.size()));
    source.read(0, bin);
    write_file(dir / "fake.bin", bin);
    std::string cue = "FILE \"fake.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n";
    for (const formats::Track& t : image.tracks()) {
        if (t.is_audio()) {
            cue += std::format("  TRACK {:02} AUDIO\n    INDEX 01 {}\n", t.number, msf(t.start_lba));
        }
    }
    write_file(dir / "fake.cue", text_bytes(cue));
    return dir / "fake.cue";
}

std::string read_text(const fs::path& p) {
    const Bytes b = read_file(p);
    return {b.begin(), b.end()};
}

}  // namespace

TEST_CASE("import a CD image: copy, verify, FLAC, re-run, repair", "[content][import]") {
    const TempDir dir("import-cd");
    const fs::path cue = write_cd_image(dir.path() / "src");
    const fs::path target = dir.path() / "data";
    const EditionDb db = fake_db();
    std::vector<std::string> events;
    ImportOptions opt{.sources = {cue}, .target = target, .flac_level = 5};
    opt.event = [&](const std::string& line) { events.push_back(line); };

    const ImportResult first = run_import(opt, db);
    INFO(first.message);
    REQUIRE(first.status == ImportStatus::ok);
    REQUIRE(first.editions.size() == 1);
    const EditionReport& rep = first.editions[0];
    CHECK(rep.files_total == 14);  // all but the extra INSTALL.EXE
    CHECK(rep.files_copied == 14);
    const fs::path files = target / "editions" / "test-cd" / "files";
    for (const FakeFile& f : cd_files()) {
        INFO(f.path);
        CHECK(fs::exists(files / f.path) == is_imported(f.kind));
        if (is_imported(f.kind)) {
            CHECK(read_file(files / f.path) == f.data);
        }
    }
    REQUIRE(rep.audio.size() == 2);
    CHECK(rep.audio[0].matches_reference);
    const Bytes flac = read_file(target / "editions" / "test-cd" / "audio" / "track02.flac");
    CHECK(flac.size() == rep.audio[0].flac_bytes);
    CHECK(decode_flac(flac) == audio_pattern(kAudioSectors2, 40));
    CHECK(fs::exists(target / "editions" / "test-cd" / "manifest.tsv"));
    CHECK_THAT(read_text(target / "editions" / "test-cd" / "imported.tsv"), ContainsSubstring("status\tcomplete"));
    const std::string summary = read_text(target / "import.json");
    CHECK_THAT(summary, ContainsSubstring("\"primary\": \"test-cd\""));
    CHECK_THAT(summary, ContainsSubstring("\"music\": \"cd-audio:test-cd\""));
    CHECK_THAT(summary, ContainsSubstring("\"name\": \"BERLIN\""));
    CHECK(first.maps.size() == 2);
    CHECK_THAT(events.front(), ContainsSubstring("\"type\":\"source\""));
    CHECK_THAT(events.back(), ContainsSubstring("\"type\":\"result\""));
    CHECK_THAT(first.to_json(), ContainsSubstring("\"status\": \"ok\""));

    // Second run: everything is verified in place, nothing copied or encoded.
    const ImportResult second = run_import(opt, db);
    REQUIRE(second.status == ImportStatus::ok);
    CHECK(second.editions[0].files_copied == 0);
    CHECK(second.editions[0].files_skipped == 14);
    CHECK(second.editions[0].audio[0].skipped);
    CHECK(second.editions[0].audio[1].skipped);

    // A damaged copy, a deleted FLAC and a leftover part file: only those are redone.
    write_file(files / "HD" / "GAME.DAT", pattern(3000, 99));
    fs::remove(target / "editions" / "test-cd" / "audio" / "track03.flac");
    write_file(files / "NEWS.256.part", pattern(10, 1));
    const ImportResult third = run_import(opt, db);
    REQUIRE(third.status == ImportStatus::ok);
    CHECK(third.editions[0].files_copied == 1);
    CHECK(third.editions[0].audio[0].skipped);
    CHECK(!third.editions[0].audio[1].skipped);
    CHECK(read_file(files / "HD" / "GAME.DAT") == pattern(3000, 2));

    // --force redoes everything.
    opt.force = true;
    const ImportResult forced = run_import(opt, db);
    CHECK(forced.editions[0].files_copied == 14);
    CHECK(!forced.editions[0].audio[0].skipped);
}

TEST_CASE("import refuses incomplete or unknown sources before copying", "[content][import]") {
    const TempDir dir("import-bad");
    write_tree(dir.path() / "installed", cd_files(), "HD/");
    write_file(dir.path() / "junk" / "x.txt", text_bytes("x"));
    const fs::path target = dir.path() / "data";
    const EditionDb db = fake_db();

    const ImportResult incomplete = run_import({.sources = {dir.path() / "installed"}, .target = target}, db);
    CHECK(incomplete.status == ImportStatus::source_problem);
    CHECK_THAT(incomplete.message, ContainsSubstring("edition test-cd is incomplete: 11 needed file(s)"));
    CHECK(!fs::exists(target));  // nothing written

    const ImportResult unknown = run_import({.sources = {dir.path() / "junk"}, .target = target}, db);
    CHECK(unknown.status == ImportStatus::source_problem);
    CHECK_THAT(unknown.message, ContainsSubstring("not a known edition"));

    const ImportResult missing = run_import({.sources = {dir.path() / "nope"}, .target = target}, db);
    CHECK(missing.status == ImportStatus::source_problem);
    CHECK_THAT(missing.message, ContainsSubstring("does not exist"));

    const ImportResult inside =
        run_import({.sources = {dir.path() / "installed"}, .target = dir.path() / "installed" / "data"}, db);
    CHECK(inside.status == ImportStatus::invalid_arguments);
    CHECK(run_import({.target = target}, db).status == ImportStatus::invalid_arguments);
}

TEST_CASE("import combines an installed copy with a patched EXE and the CD", "[content][import]") {
    const TempDir dir("import-combined");
    write_tree(dir.path() / "installed", cd_files(), "HD/");
    write_file(dir.path() / "installed" / "_.EXE", pattern(5000, 77));  // patched EXE
    const fs::path cue = write_cd_image(dir.path() / "cd");
    const ImportResult r = run_import(
        {.sources = {dir.path() / "installed", cue}, .target = dir.path() / "data", .audio = false}, fake_db());
    INFO(r.message);
    REQUIRE(r.status == ImportStatus::ok);
    REQUIRE(r.sources.size() == 2);
    CHECK(!r.sources[0].exe_match);  // patched: closest match only
    CHECK(r.sources[0].different == 1);
    CHECK(read_file(dir.path() / "data" / "editions" / "test-cd" / "files" / "HD" / "_.EXE") == pattern(5000, 1));
    CHECK(r.editions[0].audio.empty());
}

TEST_CASE("import merges a floppy edition: extra maps, CD music wins", "[content][import]") {
    const TempDir dir("import-merge");
    const fs::path cue = write_cd_image(dir.path() / "cd");
    write_tree(dir.path() / "floppy", floppy_files(), "", true);
    const fs::path target = dir.path() / "data";
    const EditionDb db = fake_db();
    // Floppy first, CD in a second run: the summary still orders by priority.
    REQUIRE(run_import({.sources = {dir.path() / "floppy"}, .target = target}, db).status == ImportStatus::ok);
    const ImportResult floppy_only = run_import({.sources = {dir.path() / "floppy"}, .target = target}, db);
    CHECK(floppy_only.music == "opl:test-floppy");
    const ImportResult r = run_import({.sources = {cue}, .target = target}, db);
    REQUIRE(r.status == ImportStatus::ok);
    CHECK(r.available == std::vector<std::string>{"test-cd", "test-floppy"});
    CHECK(r.primary == "test-cd");
    CHECK(r.music == "cd-audio:test-cd");
    REQUIRE(r.maps.size() == 4);
    CHECK(r.maps[2].edition == "test-floppy");
    CHECK(r.maps[2].name == "COME");
    CHECK(r.maps[2].duplicate_of.empty());  // floppy-only map becomes available
    CHECK(r.maps[3].folder == "MAP03");
    CHECK(r.maps[3].duplicate_of == "test-cd/MAP02");  // same terrain as the CD's map
    CHECK(fs::exists(target / "editions" / "test-floppy" / "files" / "MAP01" / "AV.DAT"));
}
