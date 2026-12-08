#include "oa4/formats/fat12.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <memory>

#include "fat12_writer.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;
using namespace oa4::test;

namespace {

std::vector<std::uint8_t> blob(std::size_t n, std::uint8_t seed) {
    std::vector<std::uint8_t> b(n);
    for (std::size_t i = 0; i < n; ++i) {
        b[i] = static_cast<std::uint8_t>(seed + i * 7U);
    }
    return b;
}

Fat12 open_image(std::vector<std::uint8_t> bytes) {
    return Fat12::open(std::make_shared<MemorySource>("t.ima", std::move(bytes)));
}

std::vector<std::uint8_t> read_all(const Fat12& fs, const FatFile& f) {
    std::vector<std::uint8_t> out(f.size);
    fs.read_file_range(f, 0, out);
    return out;
}

const std::vector<FatEntry> kFiles = {
    {"A.TXT", blob(100, 1)},
    {"BIG.DAT", blob(5000, 2)},  // several clusters
    {"MAP01/AV.DAT", blob(700, 3)},
    {"MAP01/SUB/DEEP.BIN", blob(1200, 4)},
    {"EMPTY.TMP", {}},
};

}  // namespace

TEST_CASE("FAT12 lists and reads a 1.44 MB image", "[formats][fat12]") {
    const Fat12 fs = open_image(build_fat12(kFiles, "DISK1"));
    CHECK(fs.volume_label() == "DISK1");
    REQUIRE(fs.files().size() == 5);
    for (const FatEntry& e : kFiles) {
        const auto it = std::ranges::find(fs.files(), e.path, &FatFile::path);
        INFO(e.path);
        REQUIRE(it != fs.files().end());
        CHECK(read_all(fs, *it) == e.data);
    }
    const auto big = std::ranges::find(fs.files(), "BIG.DAT", &FatFile::path);
    std::vector<std::uint8_t> part(1000);
    fs.read_file_range(*big, 700, part);  // across cluster borders
    CHECK(part == std::vector<std::uint8_t>(kFiles[1].data.begin() + 700, kFiles[1].data.begin() + 1700));
    std::vector<std::uint8_t> over(10);
    CHECK_THROWS_WITH(fs.read_file_range(*big, 4995, over), ContainsSubstring("outside 'BIG.DAT'"));
}

TEST_CASE("FAT12 reads a 720 KB image with two sectors per cluster", "[formats][fat12]") {
    const Fat12 fs = open_image(build_fat12(kFiles, "", geometry_720k()));
    CHECK(fs.volume_label().empty());
    REQUIRE(fs.files().size() == 5);
    const auto deep = std::ranges::find(fs.files(), "MAP01/SUB/DEEP.BIN", &FatFile::path);
    REQUIRE(deep != fs.files().end());
    CHECK(read_all(fs, *deep) == kFiles[3].data);
}

TEST_CASE("FAT12 rejects damaged and unsupported images with a clear message", "[formats][fat12]") {
    const std::vector<std::uint8_t> good = build_fat12(kFiles);
    SECTION("too small") {
        CHECK_THROWS_WITH(open_image(std::vector<std::uint8_t>(100)), ContainsSubstring("too small"));
    }
    SECTION("all zero") {
        CHECK_THROWS_WITH(open_image(std::vector<std::uint8_t>(1440 * 1024)), ContainsSubstring("bytes per sector"));
    }
    SECTION("truncated") {
        auto cut = good;
        cut.resize(cut.size() / 2);
        CHECK_THROWS_WITH(open_image(cut), ContainsSubstring("truncated"));
    }
    SECTION("bad media descriptor") {
        auto bad = good;
        bad[21] = 0x10;
        CHECK_THROWS_WITH(open_image(bad), ContainsSubstring("media descriptor"));
    }
    SECTION("FAT does not match the boot sector") {
        auto bad = good;
        bad[512] = 0xF8;
        CHECK_THROWS_WITH(open_image(bad), ContainsSubstring("damaged FAT"));
    }
    SECTION("not FAT12 (too many clusters)") {
        auto big = good;
        big[19] = 0xFF;
        big[20] = 0xFF;
        big.resize(65535U * 512U);
        CHECK_THROWS_WITH(open_image(big), ContainsSubstring("not FAT12"));
    }
    SECTION("cluster chain loops") {
        auto bad = build_fat12({{"LOOP.BIN", blob(2000, 5)}});
        // File starts at cluster 2; make cluster 3 point back to 2 (entries 2 and 3 share bytes 3..5).
        bad[512 + 3] = 0x03;
        bad[512 + 4] = 0x20;
        bad[512 + 5] = 0x00;
        CHECK_THROWS_WITH(open_image(bad), ContainsSubstring("loops"));
    }
    SECTION("file longer than its chain") {
        auto bad = build_fat12({{"SHORT.BIN", blob(600, 6)}});
        // Root directory entry size field (offset 28 of the first entry) -> 10000 bytes.
        const std::size_t root = (1 + 2 * 9) * 512;
        bad[root + 28] = 0x10;
        bad[root + 29] = 0x27;
        CHECK_THROWS_WITH(open_image(bad), ContainsSubstring("cluster chain holds only"));
    }
}
