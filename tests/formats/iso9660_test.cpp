#include "oa4/formats/iso9660.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "oa4/formats/error.hpp"
#include "synthetic_disc.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;
using namespace oa4::test;

namespace {

Iso9660 open_iso(Bytes iso) {
    return Iso9660::open(read_iso(std::make_shared<MemorySource>("t.iso", std::move(iso))));
}

}  // namespace

TEST_CASE("ISO9660 listing, lookup and reading", "[formats][iso]") {
    const Iso9660 fs = open_iso(build_iso());
    const auto root = fs.list();
    REQUIRE(root.size() == 3);
    CHECK(root[0].name == "README.TXT");  // ";1" stripped
    CHECK(root[0].size == 11);
    CHECK(root[0].lba == 21);
    CHECK(root[0].date.year == 1995);
    CHECK(root[0].date.month == 12);
    CHECK(root[0].date.second == 30);
    CHECK(root[0].date.utc_offset_quarters == 4);
    CHECK(root[1].name == "SUB");
    CHECK(root[1].is_directory);
    CHECK(root[2].name == "NOEXT");  // trailing '.' stripped

    CHECK(fs.find("/").value_or(IsoEntry{}).is_directory);
    CHECK(fs.find("\\sub\\Deep\\deep.txt").value_or(IsoEntry{}).size == 4);
    CHECK(fs.find("sub/missing") == std::nullopt);
    CHECK(fs.find("readme.txt/inside") == std::nullopt);
    CHECK(fs.read_file("sub/deep/deep.txt") == text_bytes("deep"));
    CHECK(fs.read_file("SUB/DATA.BIN") == data_bin_content());
    CHECK(fs.list("sub").size() == 2);
}

TEST_CASE("ISO9660 errors", "[formats][iso]") {
    const Iso9660 fs = open_iso(build_iso());
    CHECK_THROWS_WITH(fs.list("nope"), ContainsSubstring("path 'nope' not found"));
    CHECK_THROWS_WITH(fs.list("readme.txt"), ContainsSubstring("is a file, not a directory"));
    CHECK_THROWS_WITH(fs.read_file("sub"), ContainsSubstring("is a directory"));
    CHECK_THROWS_WITH(fs.read_file("nope.txt"), ContainsSubstring("file 'nope.txt' not found"));

    Bytes bad_magic = build_iso();
    bad_magic[16 * 2048 + 3] = 'X';
    CHECK_THROWS_WITH(open_iso(bad_magic), ContainsSubstring("not a primary volume descriptor"));

    Bytes bad_both = build_iso();
    bad_both[16 * 2048 + 84] ^= 0xFF;  // big-endian half of the volume size
    CHECK_THROWS_WITH(open_iso(bad_both), ContainsSubstring("volume space size"));

    Bytes bad_block = build_iso();
    bad_block[16 * 2048 + 129] = 0x04;
    bad_block[16 * 2048 + 130] = 0x04;
    CHECK_THROWS_WITH(open_iso(bad_block), ContainsSubstring("logical block size 1024"));

    Bytes bad_rec = build_iso();
    bad_rec[18 * 2048 + 34 + 34] = 20;  // third record: length below the 34-byte minimum
    CHECK_THROWS_WITH(open_iso(bad_rec).list(), ContainsSubstring("record at offset 0x44"));

    Bytes outside = build_iso();
    outside[18 * 2048 + 68 + 4] = 0xF0;  // README extent location (LE) far beyond the track
    outside[18 * 2048 + 68 + 7] = 0xF0;  // (BE half; keeps both halves equal)
    CHECK_THROWS_WITH(open_iso(outside).read_file("readme.txt"), ContainsSubstring("lies beyond the data track"));

    CHECK_THROWS_WITH(open_iso(Bytes(std::size_t{2048} * 4)), ContainsSubstring("track has only 4 sectors"));
    const auto audio_only = DiscImage("a", {[] {
                                          Track t;
                                          t.number = 1;
                                          t.length = 2;
                                          t.sector_size = 2352;
                                          t.source = std::make_shared<MemorySource>("a", Bytes(std::size_t{2352} * 2));
                                          return t;
                                      }()});
    CHECK_THROWS_WITH(Iso9660::open(audio_only), ContainsSubstring("no data track"));
}

TEST_CASE("ISO9660 ranged reads stream a file", "[formats][iso]") {
    const Iso9660 fs = open_iso(build_iso());
    const IsoEntry entry = fs.find("sub/data.bin").value_or(IsoEntry{});
    const Bytes all = data_bin_content();
    Bytes part(1500);
    fs.read_file_range(entry, 1000, part);  // crosses the sector boundary at 2048
    CHECK(part == Bytes(all.begin() + 1000, all.begin() + 2500));
    Bytes none;
    fs.read_file_range(entry, 3000, none);
    CHECK_THROWS_WITH(fs.read_file_range(entry, 2000, part), ContainsSubstring("lies outside file"));
    CHECK_THROWS_WITH(fs.read_file_range(fs.find("sub").value_or(IsoEntry{}), 0, none),
                      ContainsSubstring("is a directory"));
}
