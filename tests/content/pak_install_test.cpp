// The floppy installer's disks (UNPAK.EXE + *.PAK) read as the installed game (issue #302): synthetic disks only.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <filesystem>
#include <fstream>

#include "../formats/fat12_writer.hpp"
#include "../formats/pak_writer.hpp"
#include "../test_tmp.hpp"
#include "oa4/content/edition.hpp"
#include "oa4/content/source.hpp"
#include "oa4/formats/byte_source.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::content;
using namespace oa4::test;
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes pattern(std::size_t n, std::uint8_t seed) {
    Bytes b(n);
    for (std::size_t i = 0; i < n; ++i) {
        b[i] = static_cast<std::uint8_t>((i * seed / 7) ^ (i % 5 == 0 ? seed : 0U));
    }
    return b;
}

struct Set {
    Bytes exe = pattern(30'000, 3);
    Bytes map = pattern(2'000, 5);
    Bytes voice0 = pattern(300, 7);
    Bytes voice1 = pattern(200, 9);
    Bytes unpak = pattern(100, 11);
    Bytes doth;  // split over both disks
    Bytes map1;
    Set() {
        doth = build_pak({{"_.EXE", exe, 0}, {"TOTO01.VO", voice1, 2}, {"TOTO00.VO", voice0, 1}});
        map1 = build_pak({{"AP.DAT", map, 1}});
    }
    [[nodiscard]] std::vector<FatEntry> disk1() const {
        return {{"UNPAK.EXE", unpak},
                {"PAKINST.BAT", Bytes(10, 'x')},
                {"MAP1.PAK", map1},
                {"DOTH.PAK", Bytes(doth.begin(), doth.begin() + 20'000)}};
    }
    [[nodiscard]] std::vector<FatEntry> disk2() const {
        return {{"DOTH.PAK", Bytes(doth.begin() + 20'000, doth.end())}};
    }
};

Bytes read_all(const Source& s, const std::string& path) {
    const SourceFile* f = s.find(path);
    REQUIRE(f != nullptr);
    Bytes out;
    s.read(*f, [&](std::span<const std::uint8_t> c) { out.insert(out.end(), c.begin(), c.end()); });
    CHECK(out.size() == f->size);
    return out;
}

void check_installed(const Source& s, const Set& set) {
    CHECK(s.find("DOTH.PAK") == nullptr);
    CHECK(s.find("MAP1.PAK") == nullptr);
    CHECK(s.find("TOTO00.VO") == nullptr);
    CHECK(read_all(s, "_.EXE") == set.exe);
    CHECK(read_all(s, "MAP01/AP.DAT") == set.map);
    Bytes voice = set.voice0;
    voice.insert(voice.end(), set.voice1.begin(), set.voice1.end());
    CHECK(read_all(s, "FINFO15.VOC") == voice);
    CHECK(read_all(s, "UNPAK.EXE") == set.unpak);
    CHECK(s.files().size() == 5);  // _.EXE, MAP01/AP.DAT, FINFO15.VOC, UNPAK.EXE, PAKINST.BAT
}

std::shared_ptr<const oa4::formats::ByteSource> mem(std::string name, Bytes b) {
    return std::make_shared<oa4::formats::MemorySource>(std::move(name), std::move(b));
}

void write(const fs::path& p, const Bytes& b) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): ofstream writes chars
    out.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}

}  // namespace

TEST_CASE("installer disks: the archives unpack like PAKINST.BAT", "[content][floppy][pak]") {
    const Set set;
    // Disk order comes from the volume labels, not from the order given.
    const auto source = make_floppy_source(
        {mem("b.ima", build_fat12(set.disk2(), "DISK2")), mem("a.ima", build_fat12(set.disk1(), "DISK1"))});
    CHECK(source->type() == "floppy");
    check_installed(*source, set);
}

TEST_CASE("installer disks: copied into sub folders of one folder", "[content][floppy][pak]") {
    const Set set;
    const fs::path root = unique_root("oa4-pak-install");
    for (const FatEntry& e : set.disk1()) {
        write(root / "DISK1" / e.path, e.data);
    }
    for (const FatEntry& e : set.disk2()) {
        write(root / "DISK2" / e.path, e.data);
    }
    const auto source = open_source(root);
    CHECK(source->type() == "folder");
    check_installed(*source, set);
    // A folder that already holds the game is an installed game, even with installer files left over.
    write(root / "_.EXE", set.exe);
    CHECK(open_source(root)->find("DISK1/DOTH.PAK") != nullptr);
}

TEST_CASE("installer disks: a missing part is reported", "[content][floppy][pak]") {
    const Set set;
    CHECK_THROWS_WITH(make_floppy_source({mem("a.ima", build_fat12(set.disk1(), "DISK1"))}),
                      ContainsSubstring("DOTH.PAK") && ContainsSubstring("bad"));
}
