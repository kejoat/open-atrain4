// FLI/FLC reader and decoder on synthetic files built from the format description (docs/spec/formats/flic.md); no
// game data.
#include "oa4/formats/flic.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "flic_builder.hpp"
#include "oa4/formats/error.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;

namespace {
using namespace oa4::formats::test;

Bytes pixels(const FlicDecoder& d) {
    return {d.pixels().begin(), d.pixels().end()};
}
}  // namespace

TEST_CASE("FLC header, prefix record and frame records are read", "[formats][flic]") {
    Bytes file = flic(true, 4, 2, {{{flic_chunk::black, {}}}, {}}, 1, true);
    const Flic f = read_flic(MemorySource("t.flc", file));
    CHECK(f.is_flc());
    CHECK(f.width == 4);
    CHECK(f.height == 2);
    CHECK(f.frame_count == 1);
    CHECK(f.first_frame == 144);  // oframe1 points past the 16-byte prefix record
    REQUIRE(f.frames.size() == 2);
    REQUIRE(f.frames[0].chunks.size() == 1);
    CHECK(f.frames[0].chunks[0].type == flic_chunk::black);
    CHECK(f.frames[0].chunks[0].size == 0);
    CHECK(f.frames[1].chunks.empty());
    put32(file, 0x50, 128);  // pointing at the prefix: it is kept as a record without chunks
    const Flic g = read_flic(file, "prefix.flc");
    REQUIRE(g.frames.size() == 3);
    CHECK(g.frames[0].magic == 0xF100);
    CHECK(g.frames[0].chunks.empty());
}

TEST_CASE("FLI frames start right after the 128-byte header", "[formats][flic]") {
    const Flic f = read_flic(flic(false, 2, 2, {{}, {}}), "t.fli");
    CHECK_FALSE(f.is_flc());
    CHECK(f.first_frame == 128);
    CHECK(f.frames.size() == 2);
}

TEST_CASE("BYTE_RUN decodes runs and literals line by line", "[formats][flic]") {
    // 5x2: line 0 = run 3 x 7, literal 9 8; line 1 = literal 1 2, run 3 x 0.
    const Bytes brun{2, 3, 7, 0xFE, 9, 8, 2, 0xFE, 1, 2, 3, 0};
    const Flic f = read_flic(flic(false, 5, 2, {{{flic_chunk::byte_run, brun}}}), "t.fli");
    for (const FlicChunkSet set : {FlicChunkSet::all, FlicChunkSet::artdink}) {
        FlicDecoder d(f, set);
        CHECK(d.apply(0).pixels);
        CHECK(pixels(d) == Bytes{7, 7, 7, 9, 8, 1, 2, 0, 0, 0});
    }
}

TEST_CASE("BYTE_RUN: the standard decoder fills the line, the original's follows the packet count", "[formats][flic]") {
    // Packet count 1 but the line needs two packets: the standard player ignores the count.
    const Bytes brun{1, 2, 5, 1, 6, 1, 3, 3};
    const Flic f = read_flic(flic(false, 3, 2, {{{flic_chunk::byte_run, brun}}}), "t.fli");
    FlicDecoder all(f);
    all.apply(0);
    CHECK(pixels(all) == Bytes{5, 5, 6, 3, 3, 3});
    // The original reads exactly the packet count: line 0 = run 2 x 5 (x 2 keeps the line buffer's 0), line 1 =
    // run 1 x 9 over the buffer left by line 0.
    const Bytes brun2{1, 2, 5, 1, 1, 9};
    const Flic g = read_flic(flic(false, 3, 2, {{{flic_chunk::byte_run, brun2}}}), "t.fli");
    FlicDecoder orig(g, FlicChunkSet::artdink);
    orig.apply(0);
    CHECK(pixels(orig) == Bytes{5, 5, 0, 9, 5, 0});  // line 1 keeps the buffer's 5 and 0 from line 0
}

TEST_CASE("BYTE_RUN pixels beyond the line are dropped, never written", "[formats][flic]") {
    const Bytes brun{1, 6, 4, 1, 6, 5};  // runs of 6 into a 3-wide frame
    const Flic f = read_flic(flic(false, 3, 2, {{{flic_chunk::byte_run, brun}}}), "t.fli");
    FlicDecoder orig(f, FlicChunkSet::artdink);
    orig.apply(0);
    CHECK(pixels(orig) == Bytes{4, 4, 4, 5, 5, 5});
    FlicDecoder all(f);
    all.apply(0);
    CHECK(pixels(all) == Bytes{4, 4, 4, 5, 5, 5});
}

TEST_CASE("Palette chunks: skip, count 0 = 256, 8-bit vs 6-bit values", "[formats][flic]") {
    Bytes big;
    add16(big, 1);
    big.push_back(0);
    big.push_back(0);  // 256 entries
    for (int i = 0; i < 256; ++i) {
        big.insert(big.end(), {static_cast<std::uint8_t>(i), 0, 255});
    }
    const Flic f = read_flic(flic(false, 1, 1,
                                  {{{flic_chunk::color_256, big}},
                                   {color(flic_chunk::color_64, 10, {63, 1, 2})},
                                   {color(flic_chunk::color_256, 255, {8, 8, 8, 4, 4, 4})}}),
                             "t.fli");
    FlicDecoder d(f);
    CHECK(d.apply(0).palette);
    CHECK(d.dac()[200 * 3] == 50);  // 200 >> 2
    CHECK(d.dac()[200 * 3 + 2] == 63);
    d.apply(1);
    CHECK(d.dac()[30] == 63);  // COLOR_64 values are 6-bit already
    CHECK(d.dac()[31] == 1);
    d.apply(2);
    CHECK(d.dac()[255 * 3] == 2);  // the second entry (256) is dropped
    FlicDecoder orig(f, FlicChunkSet::artdink);
    orig.apply(1);
    CHECK(orig.dac()[30] == 15);  // the original takes COLOR_64 as 8-bit values: 63 >> 2
}

TEST_CASE("DELTA_FLC skips lines, sets the last pixel and copies word packets", "[formats][flic]") {
    Bytes delta;
    add16(delta, 2);                             // two lines with packets
    add16(delta, 0xFFFF);                        // skip 1 line
    add16(delta, 0x8000 | 9);                    // last pixel of line 1 = 9
    add16(delta, 1);                             // one packet
    delta.insert(delta.end(), {1, 1, 4, 5});     // skip 1, one word: 4 5
    add16(delta, 1);                             // line 2: one packet
    delta.insert(delta.end(), {0, 0xFE, 7, 8});  // repeat the word 7 8 twice
    const Flic f = read_flic(flic(true, 4, 3, {{{flic_chunk::delta_flc, delta}}}), "t.flc");
    FlicDecoder d(f);
    CHECK(d.apply(0).pixels);
    CHECK(pixels(d) == Bytes{0, 0, 0, 0, 0, 4, 5, 9, 7, 8, 7, 8});
    FlicDecoder orig(f, FlicChunkSet::artdink);
    CHECK_FALSE(orig.apply(0).pixels);  // the original ignores DELTA_FLC
    CHECK(pixels(orig) == Bytes(12, 0));
}

TEST_CASE("DELTA_FLI, COPY and BLACK", "[formats][flic]") {
    Bytes lc;
    add16(lc, 1);                                   // first line 1
    add16(lc, 1);                                   // one line
    lc.insert(lc.end(), {2, 0, 1, 6, 0, 0xFE, 3});  // packet: literal 6; packet: run 3 x 2
    const Bytes raw{1, 2, 3, 4, 5, 6};
    const Flic f = read_flic(
        flic(false, 3, 2, {{{flic_chunk::copy, raw}}, {{flic_chunk::delta_fli, lc}}, {{flic_chunk::black, {}}}}),
        "t.fli");
    FlicDecoder d(f);
    d.apply(0);
    CHECK(pixels(d) == raw);
    d.apply(1);
    CHECK(pixels(d) == Bytes{1, 2, 3, 6, 3, 3});
    d.apply(2);
    CHECK(pixels(d) == Bytes(6, 0));
    FlicDecoder orig(f, FlicChunkSet::artdink);
    CHECK_FALSE(orig.apply(0).pixels);  // COPY ignored by the original
}

TEST_CASE("Malformed FLIC files are rejected with offsets", "[formats][flic]") {
    CHECK_THROWS_WITH(read_flic(Bytes(100, 0), "short.flc"), ContainsSubstring("too short"));
    Bytes bad = flic(false, 2, 2, {{}});
    put16(bad, 4, 0x1234);
    CHECK_THROWS_WITH(read_flic(bad, "magic.fli"), ContainsSubstring("magic 0x1234"));
    Bytes big = flic(false, 2, 2, {{}});
    put32(big, 128, 0x10000);  // frame size past the end
    CHECK_THROWS_WITH(read_flic(big, "frame.fli"), ContainsSubstring("frame record 0"));
    Bytes chunk = flic(false, 2, 2, {{{flic_chunk::black, {}}}});
    put32(chunk, 128 + 16, 1000);  // chunk size past the frame
    CHECK_THROWS_WITH(read_flic(chunk, "chunk.fli"), ContainsSubstring("chunk 0"));
    Bytes zero = flic(true, 2, 2, {{}});
    put32(zero, 0x50, 0);
    CHECK_THROWS_WITH(read_flic(zero, "oframe.flc"), ContainsSubstring("first frame offset 0"));
    Bytes size = flic(false, 2, 2, {{}});
    put16(size, 8, 0);
    CHECK_THROWS_WITH(read_flic(size, "size.fli"), ContainsSubstring("frame size 0x2"));
}

TEST_CASE("Chunk data that runs short throws when the frame is applied", "[formats][flic]") {
    const Flic f = read_flic(flic(false, 4, 2, {{{flic_chunk::byte_run, {1, 0xFC, 1}}}}), "brun.fli");
    FlicDecoder d(f);
    CHECK_THROWS_WITH(d.apply(0), ContainsSubstring("more bytes are needed"));
    FlicDecoder orig(f, FlicChunkSet::artdink);
    CHECK_THROWS_AS(orig.apply(0), FormatError);
    CHECK_THROWS_WITH(d.apply(5), ContainsSubstring("frame 5 requested"));
    const Flic z = read_flic(flic(false, 2, 1, {{{flic_chunk::byte_run, {1, 0, 7}}}}), "zero.fli");
    FlicDecoder dz(z);
    CHECK_THROWS_WITH(dz.apply(0), ContainsSubstring("zero-length run"));
}
