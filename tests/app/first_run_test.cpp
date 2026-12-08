// First-run import (ADR 0018): data-folder check, the background import job and the outcome texts, on the synthetic
// editions of the content tests (no game data).
#include "oa4/app/first_run.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <chrono>
#include <string>
#include <thread>

#include "../content/fake_edition.hpp"
#include "oa4/formats/exe_layout.hpp"
#include "oa4/world/exe_tables.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::test;
using oa4::app::ImportJob;
using oa4::app::Language;
using oa4::content::ImportStatus;

namespace {

void wait_for(const ImportJob& job) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (!job.finished() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(job.finished());
}

std::string joined(const oa4::app::ImportOutcome& o) {
    std::string s = o.headline + "\n";
    for (const auto& l : o.lines) {
        s += l + "\n";
    }
    return s;
}

}  // namespace

TEST_CASE("first run: a floppy folder is imported in the background", "[app][first-run]") {
    const TempDir dir("first-run-ok");
    write_tree(dir.path() / "floppy", floppy_files());
    const fs::path target = dir.path() / "data";
    CHECK(!oa4::app::has_imported_data(target));

    ImportJob job({.sources = {dir.path() / "floppy"}, .target = target}, fake_db());
    wait_for(job);
    INFO(job.result().message);
    REQUIRE(job.result().status == ImportStatus::ok);
    CHECK(!job.cancelled());
    CHECK(!job.progress().stage.empty());
    CHECK(job.progress().done == job.progress().total);
    CHECK(oa4::app::has_imported_data(target));

    const auto en = oa4::app::describe_import(job.result(), fake_db(), false, Language::en);
    CHECK(en.ok);
    CHECK(en.headline == "Import complete");
    CHECK_THAT(joined(en), ContainsSubstring("12 files"));
    CHECK_THAT(joined(en), ContainsSubstring("Maps: 2"));
    CHECK_THAT(joined(en), ContainsSubstring("synthesizer music"));
    const auto de = oa4::app::describe_import(job.result(), fake_db(), false, Language::de);
    CHECK(de.headline == "Import abgeschlossen");
}

TEST_CASE("first run: problems are explained", "[app][first-run]") {
    const TempDir dir("first-run-bad");
    write_tree(dir.path() / "installed", cd_files(), "HD/");
    write_file(dir.path() / "junk" / "x.txt", text_bytes("x"));
    const fs::path target = dir.path() / "data";

    ImportJob installed({.sources = {dir.path() / "installed"}, .target = target}, fake_db());
    wait_for(installed);
    CHECK(installed.result().status == ImportStatus::source_problem);
    const auto o = oa4::app::describe_import(installed.result(), fake_db(), false, Language::en);
    CHECK(!o.ok);
    CHECK(o.headline == "This source cannot be imported");
    CHECK_THAT(joined(o), ContainsSubstring("add the CD or its image as another source"));
    CHECK_THAT(joined(o), ContainsSubstring("Supported editions: "));
    CHECK(!o.details.empty());

    ImportJob junk({.sources = {dir.path() / "junk"}, .target = target}, fake_db());
    wait_for(junk);
    const auto j = oa4::app::describe_import(junk.result(), fake_db(), false, Language::de);
    CHECK_THAT(joined(j), ContainsSubstring("keine unterstützte Ausgabe"));
    CHECK(!oa4::app::has_imported_data(target));
}

TEST_CASE("first run: a cancelled import says so and keeps nothing half-written", "[app][first-run]") {
    const TempDir dir("first-run-cancel");
    write_tree(dir.path() / "floppy", floppy_files());
    const fs::path target = dir.path() / "data";
    oa4::content::ImportResult result;
    {
        ImportJob job({.sources = {dir.path() / "floppy"}, .target = target}, fake_db());
        job.cancel();
        wait_for(job);
        CHECK(job.cancelled());
        result = job.result();
    }
    // The job may have finished before it saw the flag; either way the outcome is consistent.
    const auto o = oa4::app::describe_import(result, fake_db(), true, Language::en);
    if (result.status != ImportStatus::ok) {
        CHECK(o.headline == "Import cancelled");
        CHECK(!oa4::app::has_imported_data(target));
    } else {
        CHECK(o.headline == "Import complete");
    }
}

TEST_CASE("first run: stage texts and importable editions", "[app][first-run]") {
    CHECK(oa4::app::import_stage_text("audio", Language::en) == "Converting the CD music to FLAC");
    CHECK(oa4::app::import_stage_text("hash", Language::de) == "Quelle wird erkannt und geprüft");
    const auto editions = oa4::app::importable_editions(oa4::content::EditionDb::builtin());
    REQUIRE(!editions.empty());
    CHECK_THAT(editions.front(), ContainsSubstring("(de-cd)"));
    // Every recognised build has a recorded file list now, also the US standalone install and floppy v1.122.
    const auto listed = [&](const std::string& id) {
        return std::ranges::any_of(editions,
                                   [&](const std::string& e) { return e.find("(" + id + ")") != std::string::npos; });
    };
    CHECK(listed("us-ceo-netplay"));
    CHECK(listed("en-floppy-v1122"));
}

TEST_CASE("first run: an import without a playable build says the game cannot be played with it yet (#164, #174)",
          "[app][first-run]") {
    oa4::content::EditionDb db;
    oa4::content::Edition french{.id = "fr-cd", .name = "French CD", .exe_sha256 = std::string(64, '0')};
    oa4::content::Edition cd{.id = "de-cd",
                             .name = "German CD",
                             .exe_size = oa4::world::kSupportedExeSize,
                             .exe_sha256 = std::string{oa4::world::kSupportedExeSha256}};
    db.add(french);
    db.add(cd);
    for (const oa4::formats::KnownExe& k : oa4::formats::known_exes()) {
        if (k.edition == "en-floppy-a") {
            db.add({.id = "en-floppy-a",
                    .name = "English floppy",
                    .exe_size = k.size,
                    .exe_sha256 = std::string{k.sha256}});
        }
    }
    oa4::content::ImportResult r;
    r.status = ImportStatus::ok;
    r.available = {"fr-cd"};
    CHECK_THAT(joined(oa4::app::describe_import(r, db, false, Language::en)),
               ContainsSubstring("cannot play with this edition alone yet"));
    CHECK_THAT(joined(oa4::app::describe_import(r, db, false, Language::de)), ContainsSubstring("deutsche CD"));
    r.available = {"de-cd", "fr-cd"};
    CHECK_THAT(joined(oa4::app::describe_import(r, db, false, Language::en)), !ContainsSubstring("cannot play"));
    r.available = {"en-floppy-a"};  // the English floppy alone drives the game (#174)
    CHECK_THAT(joined(oa4::app::describe_import(r, db, false, Language::en)), !ContainsSubstring("cannot play"));
}
