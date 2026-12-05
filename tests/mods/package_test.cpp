// Mod packages: zip safety rules, folders, original-file guard, package hash, catalog (design 8.1, M8.4). All zips are
// built in the test (mod_test_util.hpp).
#include "oa4/mods/package.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <string>
#include <vector>

#include "mod_test_util.hpp"
#include "oa4/content/edition.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/mods/zip_reader.hpp"
#include "oa4/mods/zip_writer.hpp"

namespace fs = std::filesystem;
using oa4::mods::Package;
using oa4::mods::PackageLimits;
using oa4::mods::PackageOptions;
using oa4::mods::PackageStatus;
using oa4::mods::read_zip_package;
using oa4::test::has_error;
using oa4::test::mod_json;
using oa4::test::ZipBuilder;

namespace {

Package read_zip(const ZipBuilder& zip, const PackageOptions& options = {}) {
    const auto bytes = zip.build();
    return read_zip_package(bytes, "test.zip", options);
}

// A zip with a valid manifest plus one extra entry; the package must be rejected for that entry.
Package with_entry(const std::string& name, const std::string& data = "{}") {
    return read_zip(ZipBuilder().add("mod.json", mod_json("bad_mod")).add(name, data));
}

}  // namespace

TEST_CASE("a valid zip package is read, hashed and named", "[mods][package]") {
    const auto p = read_zip(ZipBuilder()
                                .add("mod.json", mod_json("good_mod", "1.2.3"))
                                .folder("texts/")
                                .add("texts/de.json", R"({"a":"b"})")
                                .add("README", "hello", false));
    INFO(oa4::test::errors_text(p));
    REQUIRE(p.ok());
    CHECK(p.manifest->id == "good_mod");
    REQUIRE(p.files.size() == 3);
    CHECK(p.files[0].path == "README");
    CHECK(p.files[1].path == "mod.json");
    CHECK(p.files[2].path == "texts/de.json");
    CHECK(p.files[2].sha256 == oa4::sha256_hex(std::string_view(R"({"a":"b"})")));
    CHECK(p.hash.size() == 64);
    CHECK(p.hash == oa4::mods::package_hash(p.files));
    CHECK(p.label() == "'good_mod' 1.2.3 (test.zip)");
}

TEST_CASE("the package hash depends on paths and contents only", "[mods][package]") {
    const auto a = read_zip(ZipBuilder().add("mod.json", mod_json("hash_mod")).add("a.txt", "x", true));
    const auto b = read_zip(ZipBuilder().add("a.txt", "x", false).add("mod.json", mod_json("hash_mod")));
    const auto c = read_zip(ZipBuilder().add("mod.json", mod_json("hash_mod")).add("a.txt", "y"));
    const auto d = read_zip(ZipBuilder().add("mod.json", mod_json("hash_mod")).add("b.txt", "x"));
    REQUIRE(a.ok());
    CHECK(a.hash == b.hash);  // entry order and compression do not matter
    CHECK(a.hash != c.hash);
    CHECK(a.hash != d.hash);
}

TEST_CASE("zip entries with unsafe paths are rejected with a clear message", "[mods][package][zip]") {
    SECTION("path traversal") {
        const auto p = with_entry("../evil.json");
        CHECK(!p.ok());
        CHECK(has_error(p, "../evil.json", "path traversal"));
        CHECK(has_error(with_entry("texts/../../evil.json"), "texts/../../evil.json", "path traversal"));
    }
    SECTION("absolute path") {
        CHECK(has_error(with_entry("/etc/evil.json"), "/etc/evil.json", "absolute path"));
    }
    SECTION("drive letter") {
        CHECK(has_error(with_entry("C:/evil.json"), "C:/evil.json", "drive letter"));
    }
    SECTION("backslash") {
        CHECK(has_error(with_entry("texts\\de.json"), "texts\\x5cde.json", "backslash"));  // shown escaped
    }
    SECTION("device name, control and non-ASCII characters, '.' components") {
        CHECK(has_error(with_entry("nul.json"), "nul.json", "device name"));
        CHECK(has_error(with_entry("a\tb.json"), "a\\x09b.json", "control character"));
        CHECK(has_error(with_entry("\xC3\xA4.json"), "\\xc3\\xa4.json", "non-ASCII"));
        CHECK(has_error(with_entry("./a.json"), "./a.json", "'.' path component"));
        CHECK(has_error(with_entry("a//b.json"), "a//b.json", "empty path component"));
    }
    SECTION("the manifest is still read so the mod is named in messages (D5)") {
        const auto p = with_entry("../evil.json");
        REQUIRE(p.manifest.has_value());
        CHECK(p.label() == "'bad_mod' 1.0.0 (test.zip)");
    }
}

TEST_CASE("zip entries that differ only in letter case are rejected", "[mods][package][zip]") {
    const auto p = read_zip(
        ZipBuilder().add("mod.json", mod_json("case_mod")).add("texts/de.json", "{}").add("texts/DE.json", "{}"));
    CHECK(!p.ok());
    CHECK(has_error(p, "texts/DE.json", "case collision"));

    const auto q = read_zip(
        ZipBuilder().add("mod.json", mod_json("case_mod")).add("Texts/a.json", "{}").add("texts/b.json", "{}"));
    CHECK(has_error(q, "texts", "differs only in letter case from 'Texts'"));
}

TEST_CASE("zip bombs and oversized packages are rejected before unpacking", "[mods][package][zip]") {
    SECTION("compression ratio above 100:1") {
        const auto p = with_entry("zeros.txt", std::string(1024 * 1024, '\0'));
        CHECK(!p.ok());
        CHECK(has_error(p, "zeros.txt", "compression ratio"));
        CHECK(has_error(p, "zeros.txt", "zip bomb"));
    }
    SECTION("per-file and total size") {
        std::string noise(3000, ' ');
        for (std::size_t i = 0; i < noise.size(); ++i) {
            noise[i] = static_cast<char>('a' + (i * 7919 % 26));
        }
        const PackageOptions options{.limits = {.max_entries = 100,
                                                .max_total_size = 5000,
                                                .max_file_size = 2000,
                                                .max_ratio = 100,
                                                .ratio_min_size = 64 * 1024},
                                     .originals = nullptr};
        const auto big = read_zip(ZipBuilder().add("mod.json", mod_json("big_mod")).add("big.txt", noise), options);
        CHECK(has_error(big, "big.txt", "per-file limit of 2000 bytes"));

        const std::string part = noise.substr(0, 1900);
        const auto total = read_zip(ZipBuilder()
                                        .add("mod.json", mod_json("big_mod"))
                                        .add("a.txt", part, false)
                                        .add("b.txt", part, false)
                                        .add("c.txt", part, false),
                                    options);
        CHECK(has_error(total, "", "total uncompressed size"));
    }
    SECTION("more than 10,000 entries") {
        ZipBuilder zip;
        zip.add("mod.json", mod_json("many_mod"));
        for (int i = 0; i < 10'000; ++i) {
            zip.add(std::format("f/{}.txt", i), "", false);
        }
        const auto p = read_zip(zip);
        CHECK(!p.ok());
        CHECK(has_error(p, "", "10001 entries, more than the limit of 10000"));
    }
}

TEST_CASE("symlinks, disallowed file types and encrypted or odd entries are rejected", "[mods][package][zip]") {
    const auto link =
        read_zip(ZipBuilder().add("mod.json", mod_json("link_mod")).symlink("texts/de.json", "/etc/passwd"));
    CHECK(!link.ok());
    CHECK(has_error(link, "texts/de.json", "symbolic link"));

    CHECK(has_error(with_entry("run.exe", "MZ"), "run.exe", "file type not allowed"));
    CHECK(has_error(with_entry("AV.DAT", "x"), "AV.DAT", "file type not allowed"));  // map files only in maps/
    CHECK(with_entry("maps/city/AV.DAT", "x").ok());
    CHECK(with_entry("LICENSE", "MIT").ok());
}

TEST_CASE("a lying size in the zip header stops the streaming read", "[mods][package][zip]") {
    std::string text;
    for (int i = 0; i < 200; ++i) {
        text += std::format("line {} of a text that is longer than its header claims\n", i);
    }
    auto bytes = ZipBuilder().add("a.txt", text).build();
    // Patch the uncompressed size (local header +22, central directory +24) of the only entry down to 10 bytes.
    auto patch = [&](const std::array<std::uint8_t, 4>& signature, std::size_t offset) {
        const auto it = std::search(bytes.begin(), bytes.end(), signature.begin(), signature.end());
        REQUIRE(it != bytes.end());
        const auto at = static_cast<std::size_t>(it - bytes.begin()) + offset;
        bytes[at] = 10;
        bytes[at + 1] = 0;
        bytes[at + 2] = 0;
        bytes[at + 3] = 0;
    };
    patch({0x50, 0x4b, 0x03, 0x04}, 22);
    patch({0x50, 0x4b, 0x01, 0x02}, 24);

    std::vector<oa4::mods::PackageError> errors;
    const auto archive = oa4::mods::ZipArchive::open_memory(bytes, {}, errors);
    if (!archive.is_open() || !errors.empty()) {
        SUCCEED("libzip already refused the inconsistent header");
        return;
    }
    REQUIRE(archive.entries().size() == 1);
    CHECK(archive.entries()[0].size == 10);
    std::size_t produced = 0;
    const auto error = archive.read(archive.entries()[0], [&](auto chunk) { produced += chunk.size(); });
    REQUIRE(error.has_value());
    CHECK(produced <= 10);
}

TEST_CASE("garbage and empty data are not a zip", "[mods][package][zip]") {
    const std::vector<std::uint8_t> garbage(100, 0x42);
    const auto p = read_zip_package(garbage, "garbage.zip", {});
    CHECK(!p.ok());
    CHECK(has_error(p, "", "not a valid zip file"));
    CHECK(!read_zip_package({}, "empty.zip", {}).ok());
}

TEST_CASE("missing or misplaced mod.json and manifest errors are reported", "[mods][package]") {
    const auto none = read_zip(ZipBuilder().add("texts/de.json", "{}"));
    CHECK(has_error(none, "", "no mod.json at the package root"));

    const auto nested = read_zip(ZipBuilder().add("my_mod/mod.json", mod_json("my_mod")));
    CHECK(has_error(nested, "", "found 'my_mod/mod.json'"));

    const auto bad = read_zip(ZipBuilder().add("mod.json", R"({"manifest":1,"id":"X"})"));
    CHECK(!bad.ok());
    CHECK(has_error(bad, "mod.json", "/id"));
}

TEST_CASE("a copy of an original game file is rejected whatever its name", "[mods][package][guard]") {
    // A made-up "original" file: the guard only knows names, sizes and hashes (data/editions/*.tsv).
    const std::string original = "pretend this is AV.DAT from the original game";
    oa4::content::Edition edition;
    edition.id = "test-edition";
    edition.files.push_back({.path = "HD/MAP01/AV.DAT",
                             .kind = oa4::content::FileKind::map,
                             .size = original.size(),
                             .sha256 = oa4::sha256_hex(std::string_view(original))});
    oa4::content::EditionDb db;
    db.add(edition);
    const auto originals = oa4::mods::OriginalFiles::from(db);
    REQUIRE(originals.size() == 1);
    const PackageOptions options{.limits = {}, .originals = &originals};

    const auto p = read_zip(ZipBuilder().add("mod.json", mod_json("copy_mod")).add("maps/x/AV.DAT", original), options);
    CHECK(!p.ok());
    CHECK(has_error(p, "maps/x/AV.DAT", "is a copy of the original game file HD/MAP01/AV.DAT (edition test-edition"));

    const auto renamed =
        read_zip(ZipBuilder().add("mod.json", mod_json("copy_mod")).add("notes.txt", original), options);
    CHECK(has_error(renamed, "notes.txt", "original game file"));

    const auto own = read_zip(ZipBuilder().add("mod.json", mod_json("copy_mod")).add("notes.txt", "own text"), options);
    CHECK(own.ok());
}

TEST_CASE("the built-in editions feed the original-file guard", "[mods][package][guard]") {
    const auto originals = oa4::mods::OriginalFiles::from(oa4::content::EditionDb::builtin());
    CHECK(originals.size() > 100);
}

TEST_CASE("folder packages follow the same rules and hash like zips", "[mods][package][folder]") {
    const oa4::test::ModTempDir dir("folder");
    const fs::path mod = dir.path() / "folder_mod";
    oa4::test::write_text(mod / "mod.json", mod_json("folder_mod"));
    oa4::test::write_text(mod / "texts" / "de.json", "{}");
    const auto p = oa4::mods::read_package(mod, {});
    INFO(oa4::test::errors_text(p));
    REQUIRE(p.ok());
    CHECK(p.kind == oa4::mods::PackageKind::folder);
    const auto z = read_zip(ZipBuilder().add("texts/de.json", "{}").add("mod.json", mod_json("folder_mod")));
    CHECK(p.hash == z.hash);

    std::vector<std::uint8_t> data;
    REQUIRE(!oa4::mods::read_package_file(p, "texts/de.json", data));
    CHECK(std::string(data.begin(), data.end()) == "{}");
    CHECK(oa4::mods::read_package_file(p, "nope.json", data).has_value());

    oa4::test::write_text(mod / "texts" / "de.json", "{\"changed\":1}");
    const auto changed = oa4::mods::read_package_file(p, "texts/de.json", data);
    REQUIRE(changed.has_value());
    CHECK(changed->find("changed since") != std::string::npos);

    oa4::test::write_text(mod / "tool.exe", "MZ");
    const auto bad = oa4::mods::read_package(mod, {});
    CHECK(has_error(bad, "tool.exe", "file type not allowed"));
    CHECK(bad.label() == std::format("'folder_mod' 1.0.0 ({})", oa4::log::path_str(mod)));
}

TEST_CASE("a symlink inside a folder package is rejected", "[mods][package][folder]") {
    const oa4::test::ModTempDir dir("symlink");
    const fs::path mod = dir.path() / "link_mod";
    oa4::test::write_text(mod / "mod.json", mod_json("link_mod"));
    oa4::test::write_text(dir.path() / "outside.txt", "secret");
    std::error_code ec;
    fs::create_symlink(dir.path() / "outside.txt", mod / "notes.txt", ec);
    if (ec) {
        SKIP("cannot create symlinks here (Windows without developer mode): " << ec.message());
    }
    const auto p = oa4::mods::read_package(mod, {});
    CHECK(has_error(p, "notes.txt", "symbolic link"));
}

TEST_CASE("zip packages from disk can be read back file by file", "[mods][package][zip]") {
    const oa4::test::ModTempDir dir("zipfile");
    const fs::path file = dir.path() / "zip_mod.zip";
    ZipBuilder().add("mod.json", mod_json("zip_mod")).add("texts/en.json", R"({"k":"v"})").write(file);
    const auto p = oa4::mods::read_package(file, {});
    REQUIRE(p.ok());
    CHECK(p.kind == oa4::mods::PackageKind::zip);
    std::vector<std::uint8_t> data;
    REQUIRE(!oa4::mods::read_package_file(p, "texts/en.json", data));
    CHECK(std::string(data.begin(), data.end()) == R"({"k":"v"})");
}

TEST_CASE("the catalog scans the mods folder; a folder wins over a zip of the same mod", "[mods][catalog]") {
    const oa4::test::ModTempDir dir("catalog");
    const fs::path& mods = dir.path();
    oa4::test::write_text(mods / "dev_copy" / "mod.json", mod_json("same_mod", "1.1.0"));
    ZipBuilder().add("mod.json", mod_json("same_mod", "1.0.0")).write(mods / "same_mod.zip");
    ZipBuilder().add("mod.json", mod_json("other_mod")).write(mods / "other.ZIP");
    ZipBuilder().add("mod.json", mod_json("evil_mod")).add("../x.json", "{}").write(mods / "evil.zip");
    oa4::test::write_text(mods / "broken.zip", "not a zip");
    oa4::test::write_text(mods / "notes.txt", "ignored");
    oa4::test::write_text(mods / ".hidden" / "mod.json", mod_json("hidden_mod"));

    const auto catalog = oa4::mods::scan_mods_dir(mods, {});
    REQUIRE(catalog.entries.size() == 5);  // broken, dev_copy, evil, other, same_mod (by file name)
    auto status_of = [&](const std::string& name) -> const oa4::mods::CatalogEntry& {
        const auto it =
            std::ranges::find_if(catalog.entries, [&](const auto& e) { return e.package.location.filename() == name; });
        REQUIRE(it != catalog.entries.end());
        return *it;
    };
    CHECK(status_of("dev_copy").status == PackageStatus::ok);
    const auto& zip = status_of("same_mod.zip");
    CHECK(zip.status == PackageStatus::shadowed);
    CHECK(zip.reason.find("a folder wins over a zip") != std::string::npos);
    CHECK(status_of("other.ZIP").status == PackageStatus::ok);
    const auto& evil = status_of("evil.zip");
    CHECK(evil.status == PackageStatus::rejected);
    CHECK(evil.reason.find("path traversal") != std::string::npos);
    CHECK(status_of("broken.zip").status == PackageStatus::rejected);

    const auto available = catalog.available();
    REQUIRE(available.size() == 2);
    CHECK(available[0]->manifest->id == "other_mod");
    CHECK(available[1]->manifest->id == "same_mod");
    CHECK(available[1]->kind == oa4::mods::PackageKind::folder);

    CHECK(oa4::mods::scan_mods_dir(mods / "missing", {}).entries.empty());
}

TEST_CASE("a rejected package is logged at WARN with id, version, file and reason (D5)", "[mods][catalog]") {
    const oa4::test::ModTempDir dir("catalog-log");
    ZipBuilder().add("mod.json", mod_json("evil_mod", "2.0.1")).add("../x.json", "{}").write(dir.path() / "evil.zip");
    const auto catalog = oa4::mods::scan_mods_dir(dir.path(), {});
    REQUIRE(catalog.entries.size() == 1);
    bool logged = false;
    for (const auto& line : oa4::log::recent_lines()) {
        logged =
            logged || (line.find("WARN") != std::string::npos && line.find("'evil_mod' 2.0.1 (") != std::string::npos &&
                       line.find("evil.zip) rejected: ../x.json: path traversal") != std::string::npos);
    }
    CHECK(logged);
}

TEST_CASE("package path rules", "[mods][package]") {
    using oa4::mods::check_package_path;
    CHECK(!check_package_path("texts/de.json"));
    CHECK(!check_package_path("maps/my map/AV.DAT"));
    CHECK(check_package_path("a/").has_value());
    CHECK(check_package_path("a ").has_value());
    CHECK(check_package_path("a.").has_value());
    CHECK(check_package_path("COM1.txt").has_value());
    CHECK(check_package_path("a:b").has_value());
    CHECK(check_package_path(std::string(256, 'a')).has_value());
    CHECK(!check_package_path(std::string(255, 'a')));
}

TEST_CASE("original-file guard ignores files of zero bytes only", "[mods][package]") {
    oa4::mods::OriginalFiles originals;
    const std::vector<std::uint8_t> zeros(16384, 0);
    std::vector<std::uint8_t> data(16384, 0);
    data[7] = 1;
    originals.add(zeros.size(), oa4::sha256_hex(zeros), {.edition = "test", .path = "MAP02/MA.DAT"});
    originals.add(data.size(), oa4::sha256_hex(data), {.edition = "test", .path = "MAP02/MH.DAT"});
    CHECK(originals.size() == 1);
    CHECK(originals.find(zeros.size(), oa4::sha256_hex(zeros)) == nullptr);
    CHECK(originals.find(data.size(), oa4::sha256_hex(data)) != nullptr);
}

TEST_CASE("zip writer output reads back as a package", "[mods][package]") {
    const std::vector<oa4::mods::ZipFile> files{{.path = "mod.json",
                                                 .data =
                                                     [] {
                                                         const std::string j = mod_json("zipped");
                                                         return std::vector<std::uint8_t>(j.begin(), j.end());
                                                     }()},
                                                {.path = "README", .data = {'h', 'i'}}};
    std::string error;
    const auto bytes = oa4::mods::build_zip(files, error);
    INFO(error);
    REQUIRE(bytes.has_value());
    const Package p = read_zip_package(*bytes, "zipped.zip", {});
    CHECK(p.ok());
    CHECK(p.files.size() == 2);
}
