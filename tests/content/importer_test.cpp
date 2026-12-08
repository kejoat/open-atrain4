#include "oa4/content/importer.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <string>
#include <vector>

#include "fake_edition.hpp"
#include "oa4/content/flac.hpp"
#include "oa4/content/source.hpp"
#include "oa4/core/log.hpp"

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

TEST_CASE("probe reports each source and imports nothing", "[content][import][probe]") {
    const TempDir dir("probe-mixed");
    const fs::path cue = write_cd_image(dir.path() / "cd");
    write_file(dir.path() / "junk" / "x.txt", text_bytes("x"));
    std::vector<std::string> events;
    ImportOptions opt{.sources = {cue, dir.path() / "junk", dir.path() / "nope"}, .target = dir.path() / "data"};
    opt.event = [&](const std::string& line) { events.push_back(line); };
    const ProbeResult r = probe_sources(opt, fake_db());
    INFO(r.message);
    REQUIRE(r.status == ImportStatus::ok);
    REQUIRE(r.sources.size() == 3);
    CHECK(r.sources[0].edition == "test-cd");
    CHECK(r.sources[0].medium == "cd");
    CHECK(r.sources[0].language == "en");
    CHECK(r.sources[0].type == "image");
    CHECK(r.sources[0].exe_match);
    CHECK(r.sources[0].audio);
    CHECK(r.sources[0].usable);
    CHECK(r.sources[1].edition.empty());  // unknown: reported, not fatal
    CHECK(r.sources[1].error.empty());
    CHECK(!r.sources[1].usable);
    CHECK_THAT(r.sources[2].error, ContainsSubstring("does not exist"));
    CHECK(!r.sources[2].usable);
    REQUIRE(r.editions.size() == 1);
    CHECK(r.editions[0].complete);
    CHECK(r.editions[0].files == 14);
    CHECK(r.editions[0].maps == 2);
    CHECK(r.editions[0].audio_tracks == 2);
    CHECK(!r.editions[0].audio_unavailable);
    CHECK(r.usable_sources() == std::vector<std::string>{oa4::log::path_str(cue)});
    CHECK(!fs::exists(dir.path() / "data"));  // a probe never writes
    REQUIRE(events.size() == 8);              // 3 starts, 3 sources, 1 edition, the result
    CHECK_THAT(events[0], ContainsSubstring(R"("type":"probe_start","index":0)"));
    CHECK_THAT(events[3], ContainsSubstring(R"("type":"probe_source","index":0)"));
    CHECK_THAT(events[3], ContainsSubstring(R"("usable":true)"));
    CHECK_THAT(events[6], ContainsSubstring(R"("type":"probe_edition","edition":"test-cd")"));
    CHECK_THAT(events[7], ContainsSubstring(R"("type":"result","status":"ok")"));
    CHECK_THAT(r.to_json(false), ContainsSubstring(R"("audio_tracks":2)"));
}

TEST_CASE("probe puts an edition together from several sources like the import", "[content][import][probe]") {
    const TempDir dir("probe-combined");
    write_tree(dir.path() / "installed", cd_files(), "HD/");
    const EditionDb db = fake_db();

    const ProbeResult alone = probe_sources({.sources = {dir.path() / "installed"}}, db);
    CHECK(alone.status == ImportStatus::source_problem);
    CHECK_THAT(alone.message, ContainsSubstring("edition test-cd is incomplete: 11 needed file(s)"));
    REQUIRE(alone.sources.size() == 1);
    CHECK(alone.sources[0].installed_layout);
    CHECK(!alone.sources[0].usable);
    REQUIRE(alone.editions.size() == 1);
    CHECK(alone.editions[0].missing_count == 11);
    CHECK(alone.editions[0].missing.size() == 10);  // the first ten only

    // The CD's files as a folder (a drive): complete, but the music cannot be read from it.
    write_tree(dir.path() / "drive", cd_files());
    const ProbeResult with_drive = probe_sources({.sources = {dir.path() / "installed", dir.path() / "drive"}}, db);
    REQUIRE(with_drive.status == ImportStatus::ok);
    CHECK(with_drive.sources[0].usable);
    CHECK(with_drive.sources[1].usable);
    REQUIRE(with_drive.editions.size() == 1);
    CHECK(with_drive.editions[0].sources == std::vector<std::size_t>{0, 1});
    CHECK(with_drive.editions[0].audio_unavailable);
    CHECK(with_drive.editions[0].audio_tracks == 0);

    // What the probe accepts, the import accepts.
    const ImportResult imported = run_import(
        {.sources = {dir.path() / "installed", dir.path() / "drive"}, .target = dir.path() / "data", .audio = false},
        db);
    CHECK(imported.status == ImportStatus::ok);
}

// Issue #301: a CD edition imported from folders only has no music; the import says so once, in one warning.
TEST_CASE("import without a CD image warns once that there is no CD music", "[content][import]") {
    const TempDir dir("import-no-music");
    write_tree(dir.path() / "installed", cd_files(), "HD/");
    write_tree(dir.path() / "drive", cd_files());
    const ImportResult imported = run_import(
        {.sources = {dir.path() / "installed", dir.path() / "drive"}, .target = dir.path() / "data"}, fake_db());
    REQUIRE(imported.status == ImportStatus::ok);
    REQUIRE(imported.warnings.size() == 1);
    CHECK_THAT(imported.warnings[0], ContainsSubstring("no CD music"));
    CHECK_THAT(imported.warnings[0], ContainsSubstring("test-cd"));
}

TEST_CASE("probe: a floppy folder, an edition known by its EXE only, no sources", "[content][import][probe]") {
    const TempDir dir("probe-floppy");
    write_tree(dir.path() / "floppy", floppy_files(), "", true);
    EditionDb db = fake_db();
    const ProbeResult floppy = probe_sources({.sources = {dir.path() / "floppy"}}, db);
    REQUIRE(floppy.status == ImportStatus::ok);
    REQUIRE(floppy.editions.size() == 1);
    CHECK(floppy.sources[0].medium == "floppy");
    CHECK(!floppy.sources[0].audio);
    CHECK(floppy.editions[0].maps == 2);
    CHECK(!floppy.editions[0].audio_unavailable);  // floppy music is synthesised, nothing to convert

    Edition exe_only = fake_floppy_edition();
    exe_only.exe_only = true;
    db.add(std::move(exe_only));
    const ProbeResult known = probe_sources({.sources = {dir.path() / "floppy"}}, db);
    CHECK(known.status == ImportStatus::source_problem);
    CHECK(known.sources[0].exe_only);
    CHECK(!known.sources[0].usable);
    CHECK(known.editions.empty());
    CHECK_THAT(known.message, ContainsSubstring("file list has not been recorded yet"));

    CHECK(probe_sources({}, db).status == ImportStatus::invalid_arguments);
}

TEST_CASE("import accepts a settings file the game rewrote (DIP.DAT is user data, #304)", "[content][import]") {
    const TempDir dir("import-dip");
    auto files = floppy_files();
    files.push_back({"DIP.DAT", FileKind::game, pattern(16, 90)});
    EditionDb db;
    db.add(make_edition("test-floppy", "floppy", 40, "", "_.EXE", files));
    // The original ran and rewrote its settings: same size, other content.
    files.back().data = pattern(16, 91);
    write_tree(dir.path() / "installed", files);
    const fs::path target = dir.path() / "data";
    const ImportResult r = run_import({.sources = {dir.path() / "installed"}, .target = target, .audio = false}, db);
    INFO(r.message);
    REQUIRE(r.status == ImportStatus::ok);
    CHECK(r.sources[0].exe_match);
    CHECK(r.sources[0].different == 0);
    // The user's file is imported as it is; a second run copies it again without failing.
    const fs::path dest = target / "editions" / "test-floppy" / "files" / "DIP.DAT";
    CHECK(read_file(dest) == pattern(16, 91));
    CHECK(run_import({.sources = {dir.path() / "installed"}, .target = target, .audio = false}, db).status ==
          ImportStatus::ok);

    // Another size is still damage.
    write_file(dir.path() / "installed" / "DIP.DAT", pattern(15, 91));
    CHECK(run_import({.sources = {dir.path() / "installed"}, .target = dir.path() / "data2", .audio = false}, db)
              .status != ImportStatus::ok);
    // Other files with a changed content stay a mismatch.
    ManifestFile m;
    m.path = "A4/dip.dat";
    CHECK(is_user_data(m));
    m.path = "A4/DIP.DAT.BAK";
    CHECK_FALSE(is_user_data(m));
}

TEST_CASE("a folder holding one CD image is that image", "[content][import][probe]") {
    const TempDir dir("cd-folder");
    write_cd_image(dir.path() / "disc");
    write_file(dir.path() / "disc" / "notes.txt", text_bytes("notes"));
    write_file(dir.path() / "game" / "A4.EXE", text_bytes("x"));
    write_file(dir.path() / "game" / "fake.cue", text_bytes("x"));  // a game folder, not a dump
    const EditionDb db = fake_db();

    const ProbeResult probe = probe_sources({.sources = {dir.path() / "disc"}}, db);
    INFO(probe.message);
    REQUIRE(probe.sources.size() == 1);
    CHECK(probe.sources[0].edition == "test-cd");
    CHECK(probe.sources[0].audio);

    const ImportResult r = run_import({.sources = {dir.path() / "disc"}, .target = dir.path() / "data"}, db);
    CHECK(r.status == ImportStatus::ok);

    CHECK(open_source(dir.path() / "game")->type() == "folder");
}
