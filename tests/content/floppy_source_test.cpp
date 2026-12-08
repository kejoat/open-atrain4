#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "../formats/fat12_writer.hpp"
#include "fake_edition.hpp"
#include "oa4/content/importer.hpp"
#include "oa4/content/source.hpp"
#include "oa4/core/log.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::content;
using namespace oa4::test;
namespace formats = oa4::formats;

namespace {

// The fake floppy edition split over two disks: disk 1 has the program, disk 2 the maps.
struct Disks {
    std::vector<FatEntry> first;
    std::vector<FatEntry> second;
};

Disks split_floppy() {
    Disks d;
    for (const FakeFile& f : floppy_files()) {
        (f.path.starts_with("MAP") ? d.second : d.first).push_back({f.path, f.data});
    }
    return d;
}

std::shared_ptr<const formats::ByteSource> mem(std::string name, Bytes b) {
    return std::make_shared<formats::MemorySource>(std::move(name), std::move(b));
}

}  // namespace

TEST_CASE("floppy source: one image reads like the folder", "[content][floppy]") {
    std::vector<FatEntry> all;
    for (const FakeFile& f : floppy_files()) {
        all.push_back({f.path, f.data});
    }
    const auto source = make_floppy_source({mem("a.ima", build_fat12(all, "A4DISK1"))});
    CHECK(source->type() == "floppy");
    REQUIRE(source->files().size() == floppy_files().size());
    for (const FakeFile& f : floppy_files()) {
        const SourceFile* sf = source->find(f.path);
        INFO(f.path);
        REQUIRE(sf != nullptr);
        Bytes got;
        source->read(*sf, [&](std::span<const std::uint8_t> c) { got.insert(got.end(), c.begin(), c.end()); });
        CHECK(got == f.data);
    }
}

TEST_CASE("floppy source: several disks merge in any order", "[content][floppy]") {
    const Disks d = split_floppy();
    const auto a = mem("z-first.ima", build_fat12(d.first, "DISK1", geometry_720k()));
    const auto b = mem("a-second.ima", build_fat12(d.second, "DISK2"));
    const auto source = make_floppy_source({b, a});
    CHECK(source->files().size() == floppy_files().size());
    CHECK_THAT(source->name(), ContainsSubstring("z-first.ima (+1 more disk)"));  // sorted by label, not by name
    CHECK(source->find("MAP03/MA.DAT") != nullptr);
    CHECK(source->find("_.EXE") != nullptr);
}

TEST_CASE("floppy source: a damaged image is reported with its name", "[content][floppy]") {
    Bytes bad = build_fat12({{"X.BIN", Bytes(100, 1)}});
    bad[21] = 0;
    CHECK_THROWS_WITH(make_floppy_source({mem("broken.ima", bad)}), ContainsSubstring("floppy image broken.ima"));
    CHECK_THROWS_WITH(make_floppy_source({}), ContainsSubstring("no floppy image"));
}

TEST_CASE("floppy images are told from CloneCD images by their extension", "[content][floppy]") {
    const TempDir dir("floppy-ext");
    CHECK(is_floppy_image_path("a.ima"));
    CHECK(is_floppy_image_path("A.VFD"));
    CHECK(!is_floppy_image_path("a.iso"));
    CHECK(is_floppy_image_path(dir.path() / "disk.img"));
    write_file(dir.path() / "cd.ccd", text_bytes("[CloneCD]"));
    CHECK(!is_floppy_image_path(dir.path() / "cd.img"));
}

TEST_CASE("import and probe: floppy images equal the folder form", "[content][floppy][import]") {
    const TempDir dir("import-floppy");
    const EditionDb db = fake_db();
    const Disks d = split_floppy();
    write_file(dir.path() / "src" / "disk1.ima", build_fat12(d.first, "DISK1"));
    write_file(dir.path() / "src" / "disk2.vfd", build_fat12(d.second, "DISK2", geometry_720k()));
    write_tree(dir.path() / "folder", floppy_files(), "", true);

    const ProbeResult probe =
        probe_sources({.sources = {dir.path() / "src" / "disk1.ima", dir.path() / "src" / "disk2.vfd"}}, db);
    INFO(probe.message);
    REQUIRE(probe.status == ImportStatus::ok);
    REQUIRE(probe.sources.size() == 2);  // indices stay those of the caller's list
    CHECK(probe.sources[0].type == "floppy");
    CHECK(probe.sources[0].edition == "test-floppy");
    CHECK(probe.sources[1].edition == "test-floppy");
    CHECK(probe.sources[1].source == oa4::log::path_str(dir.path() / "src" / "disk2.vfd"));
    CHECK(probe.sources[0].usable);
    CHECK(probe.sources[1].usable);
    REQUIRE(probe.editions.size() == 1);
    CHECK(probe.editions[0].complete);
    CHECK(probe.editions[0].maps == 2);

    const ImportResult from_images = run_import(
        {.sources = {dir.path() / "src" / "disk2.vfd", dir.path() / "src" / "disk1.ima"}, .target = dir.path() / "t1"},
        db);
    INFO(from_images.message);
    REQUIRE(from_images.status == ImportStatus::ok);
    const ImportResult from_folder = run_import({.sources = {dir.path() / "folder"}, .target = dir.path() / "t2"}, db);
    REQUIRE(from_folder.status == ImportStatus::ok);
    for (const FakeFile& f : floppy_files()) {
        INFO(f.path);
        const fs::path rel = fs::path("editions") / "test-floppy" / "files" / f.path;
        CHECK(read_file(dir.path() / "t1" / rel) == read_file(dir.path() / "t2" / rel));
    }
    CHECK(read_file(dir.path() / "t1" / "editions" / "test-floppy" / "manifest.tsv") ==
          read_file(dir.path() / "t2" / "editions" / "test-floppy" / "manifest.tsv"));
}

TEST_CASE("import: a damaged floppy image fails before anything is copied", "[content][floppy][import]") {
    const TempDir dir("import-floppy-bad");
    Bytes bad = build_fat12({{"X.BIN", Bytes(100, 1)}});
    bad[19] = 0xFF;  // more sectors than the file holds
    bad[20] = 0xFF;
    write_file(dir.path() / "bad.ima", bad);
    const ImportResult r = run_import({.sources = {dir.path() / "bad.ima"}, .target = dir.path() / "data"}, fake_db());
    CHECK(r.status == ImportStatus::source_problem);
    CHECK_THAT(r.message, ContainsSubstring("truncated"));
    CHECK(!fs::exists(dir.path() / "data" / "editions"));
}

TEST_CASE("a folder of floppy images is one disk set", "[content][floppy][probe]") {
    const TempDir dir("floppy-folder-set");
    const EditionDb db = fake_db();
    const Disks d = split_floppy();
    write_file(dir.path() / "set" / "disk1.ima", build_fat12(d.first, "DISK1"));
    write_file(dir.path() / "set" / "disk2.ima", build_fat12(d.second, "DISK2", geometry_720k()));
    write_file(dir.path() / "set" / "readme.txt", text_bytes("notes"));
    write_file(dir.path() / "mixed" / "disk1.ima", build_fat12(d.first, "DISK1"));
    write_file(dir.path() / "mixed" / "A4.EXE", text_bytes("x"));

    CHECK(floppy_images_of(dir.path() / "set").size() == 2);
    CHECK(floppy_images_of(dir.path() / "mixed").empty());
    CHECK(floppy_images_of(dir.path() / "set" / "disk1.ima").size() == 1);
    CHECK(floppy_images_of(dir.path() / "set" / "readme.txt").empty());

    const ProbeResult one = probe_sources({.sources = {dir.path() / "set"}}, db);
    INFO(one.message);
    REQUIRE(one.status == ImportStatus::ok);
    REQUIRE(one.sources.size() == 1);
    CHECK(one.sources[0].type == "floppy");
    CHECK(one.sources[0].disks == 2);
    CHECK(one.sources[0].usable);

    // A folder plus a single extra image: one set of three disks, reported on every member.
    write_file(dir.path() / "extra" / "disk3.ima", build_fat12({{"X.BIN", Bytes(10, 1)}}, "DISK3"));
    const ProbeResult two = probe_sources({.sources = {dir.path() / "set", dir.path() / "extra" / "disk3.ima"}}, db);
    REQUIRE(two.sources.size() == 2);
    CHECK(two.sources[0].disks == 3);
    CHECK(two.sources[1].disks == 3);
    CHECK(two.sources[1].edition == two.sources[0].edition);

    const ImportResult imp = run_import({.sources = {dir.path() / "set"}, .target = dir.path() / "t"}, db);
    INFO(imp.message);
    CHECK(imp.status == ImportStatus::ok);
}
