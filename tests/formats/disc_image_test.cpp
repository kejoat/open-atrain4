#include "oa4/formats/disc_image.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <filesystem>
#include <fstream>
#include <map>

#include "../test_tmp.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/iso9660.hpp"
#include "synthetic_disc.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;
using namespace oa4::test;

namespace {

std::shared_ptr<const ByteSource> mem(const std::string& name, Bytes b) {
    return std::make_shared<MemorySource>(name, std::move(b));
}

SourceOpener memory_opener(std::map<std::string, Bytes> files) {
    return [files = std::move(files)](const std::filesystem::path& p) -> std::shared_ptr<const ByteSource> {
        const auto it = files.find(p.filename().string());
        if (it == files.end()) {
            throw FormatError("test opener: no file " + p.string());
        }
        return std::make_shared<MemorySource>(p.string(), it->second);
    };
}

void check_listing(const DiscImage& image) {
    const Iso9660 fs = Iso9660::open(image);
    CHECK(fs.volume_id() == "TESTDISC");
    CHECK(fs.list("/").size() == 3);
    CHECK(fs.read_file("sub/data.bin") == data_bin_content());
    CHECK(fs.read_file("README.TXT") == text_bytes("hello world"));
}

}  // namespace

TEST_CASE("ByteSource bounds and 64-bit offsets", "[formats][source]") {
    const MemorySource src("mem", {1, 2, 3, 4});
    CHECK(src.read_vector(1, 2) == Bytes{2, 3});
    CHECK(src.read_vector(4, 0).empty());
    CHECK_THROWS_WITH(src.read_vector(3, 2), ContainsSubstring("mem: read of 2 bytes at offset 0x3"));
    CHECK_THROWS_AS(src.read_vector(0xFFFFFFFFFFFFFFFFULL, 1), FormatError);
}

TEST_CASE("FileSource reads a file and reports a missing one", "[formats][source]") {
    const auto path = oa4::test::unique_root("oa4_formats_filesource_test") / "f.bin";
    std::filesystem::create_directories(path.parent_path());
    {
        std::ofstream f(path, std::ios::binary);
        f << "abcdef";
    }
    {
        const FileSource src(path);
        CHECK(src.size() == 6);
        CHECK(src.read_vector(2, 3) == text_bytes("cde"));
        CHECK_THROWS_AS(src.read_vector(5, 2), FormatError);
    }
    std::filesystem::remove(path);
    CHECK_THROWS_WITH(FileSource(path), ContainsSubstring("cannot get file size"));
}

TEST_CASE("plain ISO", "[formats][iso]") {
    const auto image = read_iso(mem("test.iso", build_iso()));
    REQUIRE(image.tracks().size() == 1);
    CHECK(image.tracks()[0].mode == TrackMode::Mode1Cooked);
    CHECK(image.total_sectors() == kIsoSectors);
    check_listing(image);
    CHECK_THROWS_WITH(read_iso(mem("odd.iso", Bytes(2049))), ContainsSubstring("not a multiple of the 2048"));
}

TEST_CASE("BIN/CUE with PREGAP and an audio track in the same file", "[formats][cue]") {
    const Bytes bin = concat(to_raw(build_iso()), audio_pattern(10, 5));
    const std::string cue =
        "REM comment\r\nFILE \"disc.bin\" BINARY\r\n  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\n"
        "  TRACK 02 AUDIO\r\n    PREGAP 00:02:00\r\n    INDEX 01 00:00:26\r\n";
    const auto image = read_cue(cue, "dir/disc.cue", memory_opener({{"disc.bin", bin}}));
    REQUIRE(image.tracks().size() == 2);
    const Track& data = image.tracks()[0];
    const Track& audio = image.tracks()[1];
    CHECK(data.length == kIsoSectors);
    CHECK(data.mode == TrackMode::Mode1Raw);
    CHECK(audio.start_lba == kIsoSectors + 150);
    CHECK(audio.length == 10);
    CHECK(audio.pregap == 150);
    CHECK(audio.file_offset == kIsoSectors * 2352ULL);
    CHECK(image.find_track_at(kIsoSectors + 10) == nullptr);  // virtual pregap belongs to no track
    const Bytes pcm = audio_pattern(10, 5);
    CHECK(image.read_audio(2, 3, 2) == Bytes(pcm.begin() + 3 * 2352, pcm.begin() + 5 * 2352));
    check_listing(image);
    CHECK_THROWS_WITH(image.read_data_sector(kIsoSectors + 150), ContainsSubstring("audio track 2"));
    CHECK_THROWS_WITH(image.read_audio(1, 0, 1), ContainsSubstring("not audio"));
    CHECK_THROWS_WITH(image.read_audio(2, 9, 2), ContainsSubstring("exceeds track 2"));
}

TEST_CASE("BIN/CUE with several FILE entries, quoted names and INDEX 00", "[formats][cue]") {
    const std::string cue =
        "FILE \"my disc (1).bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n"
        "FILE \"track 2.bin\" BINARY\nTRACK 02 AUDIO\nINDEX 00 00:00:00\nINDEX 01 00:00:03\n";
    const auto opener = memory_opener({{"my disc (1).bin", to_raw(build_iso())}, {"track 2.bin", audio_pattern(8, 9)}});
    const auto image = read_cue(cue, "x.cue", opener);
    REQUIRE(image.tracks().size() == 2);
    CHECK(image.tracks()[1].start_lba == kIsoSectors + 3);
    CHECK(image.tracks()[1].length == 5);
    CHECK(image.tracks()[1].pregap == 3);
    CHECK(image.tracks()[1].file_offset == 3 * 2352);
    check_listing(image);
}

TEST_CASE("CUE errors name the line and the values", "[formats][cue]") {
    const auto opener = memory_opener({{"a.bin", to_raw(build_iso())}});
    CHECK_THROWS_WITH(read_cue("FILE \"a.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:61:00\n", "t.cue", opener),
                      ContainsSubstring("t.cue:3: time '00:61:00' out of range"));
    CHECK_THROWS_WITH(read_cue("FILE \"a.bin\" WAVE\n", "t.cue", opener),
                      ContainsSubstring("t.cue:1: FILE type 'WAVE'"));
    CHECK_THROWS_WITH(read_cue("FILE \"a.bin\" BINARY\nTRACK 01 MODE2/2336\n", "t.cue", opener),
                      ContainsSubstring("MODE2/2336"));
    CHECK_THROWS_WITH(read_cue("FILE \"a.bin\" BINARY\nTRACK 01 MODE1/2352\n", "t.cue", opener),
                      ContainsSubstring("no INDEX 01"));
    CHECK_THROWS_WITH(read_cue("FILE \"a.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\n", "t.cue",
                               memory_opener({{"a.bin", Bytes(2353)}})),
                      ContainsSubstring("not a multiple of the sector size 2352"));
    CHECK_THROWS_WITH(read_cue("FILE \"a.bin\" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:99\n", "t.cue", opener),
                      ContainsSubstring("out of range"));
    CHECK_THROWS_WITH(read_cue("FILE \"b.bin\" BINARY\n", "t.cue", opener), ContainsSubstring("no file b.bin"));
    CHECK_THROWS_WITH(read_cue("", "t.cue", opener), ContainsSubstring("no TRACK"));
}

TEST_CASE("Alcohol MDS/MDF with 2448-byte sectors", "[formats][mds]") {
    // Track 1 data (no pregap in the file), track 2 audio whose 150-sector pregap is not stored.
    const Bytes mdf = concat(to_raw(build_iso(), 2448), audio_with_stride(10, 3, 2448));
    const Bytes mds = build_mds({
        {0xA0, 0xA0, 0, 0, 0, 0, 0},
        {0xAA, 1, 2448, 0, 0, 150, kIsoSectors},
        {0xA9, 2, 2448, kIsoSectors + 150, kIsoSectors * 2448ULL, 150, 10},
    });
    const MemorySource mds_src("t.mds", mds);
    const auto image = read_mds(mds_src, mem("t.mdf", mdf));
    REQUIRE(image.tracks().size() == 2);
    CHECK(image.tracks()[0].sector_size == 2448);
    CHECK(image.tracks()[1].start_lba == kIsoSectors + 150);
    CHECK(image.tracks()[1].is_audio());
    CHECK(image.read_audio(2, 0, 10) == audio_pattern(10, 3));
    check_listing(image);
}

TEST_CASE("MDS with several audio tracks, contiguous in the MDF (#300)", "[formats][mds]") {
    // Real layout: lead-in entries, data track, then audio tracks back to back; only the first audio track
    // carries the 150-sector pregap. Both strides (2448 with subchannel, 2352 without) must give the same PCM.
    for (const std::uint16_t stride : {std::uint16_t{2448}, std::uint16_t{2352}}) {
        const Bytes mdf = concat(concat(to_raw(build_iso(), stride), audio_with_stride(6, 1, stride)),
                                 concat(audio_with_stride(4, 2, stride), audio_with_stride(5, 3, stride)));
        const std::uint64_t base = kIsoSectors * std::uint64_t{stride};
        const Bytes mds = build_mds({
            {0xA0, 0xA0, 0, 0, 0, 0, 0},
            {0xA1, 0xA1, 0, 0, 0, 0, 0},
            {0xAA, 1, stride, 0, 0, 150, kIsoSectors},
            {0xA9, 2, stride, kIsoSectors + 150, base, 150, 6},
            {0xA9, 3, stride, kIsoSectors + 156, base + 6 * stride, 0, 4},
            {0xA9, 4, stride, kIsoSectors + 160, base + 10 * stride, 0, 5},
        });
        const auto image = read_mds(MemorySource("t.mds", mds), mem("t.mdf", mdf));
        REQUIRE(image.tracks().size() == 4);
        CHECK(image.read_audio(2, 0, 6) == audio_pattern(6, 1));
        CHECK(image.read_audio(3, 0, 4) == audio_pattern(4, 2));
        const Bytes last = audio_pattern(5, 3);
        CHECK(image.read_audio(4, 1, 4) == Bytes(last.begin() + 2352, last.end()));
        check_listing(image);
    }
}

TEST_CASE("MDS errors", "[formats][mds]") {
    const Bytes mdf = to_raw(build_iso(), 2448);
    Bytes good = build_mds({{0xAA, 1, 2448, 0, 0, 150, kIsoSectors}});
    CHECK_NOTHROW(read_mds(MemorySource("g.mds", good), mem("g.mdf", mdf)));

    Bytes bad_sig = good;
    bad_sig[3] = 'X';
    CHECK_THROWS_WITH(read_mds(MemorySource("s.mds", bad_sig), mem("s.mdf", mdf)),
                      ContainsSubstring("s.mds: offset 0x0: signature"));

    Bytes bad_ver = good;
    bad_ver[0x10] = 2;
    CHECK_THROWS_WITH(read_mds(MemorySource("v.mds", bad_ver), mem("v.mdf", mdf)),
                      ContainsSubstring("unsupported MDS version 2.5"));

    Bytes bad_mode = good;
    bad_mode[0x70] = 0x55;
    CHECK_THROWS_WITH(read_mds(MemorySource("m.mds", bad_mode), mem("m.mdf", mdf)),
                      ContainsSubstring("unknown mode 0x55"));

    // length claims more sectors than the .mdf holds
    const Bytes too_long = build_mds({{0xAA, 1, 2448, 0, 0, 150, kIsoSectors + 5}});
    CHECK_THROWS_WITH(read_mds(MemorySource("l.mds", too_long), mem("l.mdf", mdf)), ContainsSubstring("has only"));

    Bytes bad_off = good;
    bad_off[0x50] = 0xFF;
    bad_off[0x51] = 0xFF;
    CHECK_THROWS_WITH(read_mds(MemorySource("o.mds", bad_off), mem("o.mdf", mdf)),
                      ContainsSubstring("outside the file"));
    CHECK_THROWS_WITH(read_mds(MemorySource("t.mds", Bytes(10)), mem("t.mdf", mdf)), ContainsSubstring("too short"));
}

TEST_CASE("CloneCD CCD/IMG", "[formats][ccd]") {
    const Bytes img = concat(to_raw(build_iso()), audio_pattern(10, 1));
    const std::string ccd =
        "[CloneCD]\r\nVersion=3\r\n[Disc]\r\nTocEntries=3\r\n[Entry 0]\r\nPoint=0x01\r\nPLBA=0\r\n"
        "[TRACK 1]\r\nMODE=1\r\nINDEX 1=0\r\n[TRACK 2]\r\nMODE=0\r\nINDEX 0=24\r\nINDEX 1=26\r\n";
    const auto image = read_ccd(ccd, "t.ccd", mem("t.img", img));
    REQUIRE(image.tracks().size() == 2);
    CHECK(image.tracks()[0].length == 24);  // ends at the next track's INDEX 0 (its pregap)
    CHECK(image.tracks()[1].start_lba == 26);
    CHECK(image.tracks()[1].pregap == 2);
    CHECK(image.tracks()[1].length == 10);
    CHECK(image.read_audio(2, 0, 10) == audio_pattern(10, 1));
    CHECK(Iso9660::open(image).list("/").size() ==
          3);  // data track is shorter than the file system: only used parts read

    CHECK_THROWS_WITH(read_ccd("[TRACK 1]\nMODE=7\nINDEX 1=0\n", "b.ccd", mem("b.img", img)),
                      ContainsSubstring("MODE=7"));
    CHECK_THROWS_WITH(read_ccd("[TRACK 1]\nMODE=1\nINDEX 1=99999\n", "b.ccd", mem("b.img", img)),
                      ContainsSubstring("INDEX 1=99999"));
    CHECK_THROWS_WITH(read_ccd("[TRACK 1]\nMODE=1\nINDEX 1=x\n", "b.ccd", mem("b.img", img)),
                      ContainsSubstring("b.ccd:3"));
    CHECK_THROWS_WITH(read_ccd("[Disc]\n", "b.ccd", mem("b.img", img)), ContainsSubstring("no [TRACK n]"));
    CHECK_THROWS_WITH(read_ccd("[TRACK 1]\nMODE=1\nINDEX 1=0\n", "b.ccd", mem("b.img", Bytes(100))),
                      ContainsSubstring("multiple of 2352"));
}

TEST_CASE("raw sector validation", "[formats][sector]") {
    Bytes raw = to_raw(build_iso());
    const auto make = [&](const Bytes& b, TrackMode mode) {
        Track t;
        t.number = 1;
        t.mode = mode;
        t.length = kIsoSectors;
        t.source = mem("raw.bin", b);
        t.sector_size = 2352;
        return DiscImage("raw", {t});
    };
    CHECK(make(raw, TrackMode::Mode1Raw).read_data_sector(16)[1] == 'C');

    Bytes no_sync = raw;
    no_sync[5 * 2352 + 3] = 0;
    CHECK_THROWS_WITH(make(no_sync, TrackMode::Mode1Raw).read_data_sector(5),
                      ContainsSubstring("sector LBA 5 (offset 0x2df0"));

    CHECK_THROWS_WITH(make(raw, TrackMode::Mode2Raw).read_data_sector(0), ContainsSubstring("header mode byte is 1"));
    CHECK_THROWS_WITH(make(raw, TrackMode::Mode1Raw).read_data_sector(kIsoSectors),
                      ContainsSubstring("not inside any track"));

    const Bytes xa = to_raw(build_iso(), 2352, 2);
    CHECK(make(xa, TrackMode::Mode2Raw).read_data_sector(16)[1] == 'C');
    Bytes form2 = xa;
    form2[2 * 2352 + 18] = 0x20;
    CHECK_THROWS_WITH(make(form2, TrackMode::Mode2Raw).read_data_sector(2), ContainsSubstring("Form 2"));
}

TEST_CASE("DiscImage rejects inconsistent track lists", "[formats][image]") {
    const auto src = mem("s", Bytes(2352 * 10));
    Track a;
    a.number = 1;
    a.mode = TrackMode::Audio;
    a.length = 6;
    a.source = src;
    a.sector_size = 2352;
    Track b = a;
    b.number = 2;
    b.start_lba = 4;  // overlaps a
    CHECK_THROWS_WITH(DiscImage("x", {a, b}),
                      ContainsSubstring("track 2: starts at LBA 4 but the previous track ends at LBA 6"));
    b.start_lba = 6;
    b.file_offset = 6 * 2352;
    CHECK_THROWS_WITH(DiscImage("x", {a, b}), ContainsSubstring("has only 23520 bytes"));
    b.length = 4;
    CHECK_NOTHROW(DiscImage("x", {a, b}));
    b.sector_size = 2000;
    CHECK_THROWS_WITH(DiscImage("x", {a, b}), ContainsSubstring("sector size 2000"));
    CHECK_THROWS_WITH(DiscImage("x", {}), ContainsSubstring("no tracks"));
}
