// MUX video reader and codec (docs/spec/formats/mux-video.md) on synthetic files built here from the spec: a small
// encoder for the control/pixel streams and the LZ packing, no game data. The optional real-data check runs when
// A4_TEST_MUX lists MUX files separated by ';'.
#include "oa4/formats/mux.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "mux_writer.hpp"
#include "oa4/formats/error.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;

namespace {
using namespace oa4::test::mux;

// Deterministic picture with flat areas (runs), noise (literals) and a moving square (delta changes).
Bytes picture(std::uint16_t w, std::uint16_t h, int t) {
    Bytes p(std::size_t{w} * h);
    std::uint32_t seed = 12345U + static_cast<std::uint32_t>(t);
    for (std::size_t y = 0; y < h; ++y) {
        for (std::size_t x = 0; x < w; ++x) {
            seed = seed * 1103515245U + 12345U;
            std::uint8_t v = static_cast<std::uint8_t>(y / 7 * 16 + x / 9);
            if (y % 11 == 3) {
                v = static_cast<std::uint8_t>(seed >> 24U);
            }
            const int sx = static_cast<int>(x) - 5 * t;
            if (sx >= 10 && sx < 30 && y >= 8 && y < 28) {
                v = 200;
            }
            p[y * w + x] = v;
        }
    }
    return p;
}

Bytes palette_bytes() {
    Bytes p(768);
    for (std::size_t i = 0; i < 768; ++i) {
        p[i] = static_cast<std::uint8_t>(i);
    }
    return p;
}

Bytes run_frame(const Bytes& record, Bytes screen) {
    std::vector<std::uint8_t> scratch;
    apply_mux_frame(record, screen, scratch, "test");
    return screen;
}

std::string env_value(const char* name) {
    std::string out;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, name) == 0 && raw != nullptr) {
        out = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv(name)) {  // NOLINT(concurrency-mt-unsafe)
        out = v;
    }
#endif
    return out;
}

}  // namespace

TEST_CASE("MUX normal-mode codes: literal, runs of 2/3/4, nibble pairs and the extension byte", "[formats][mux]") {
    FrameCodes f;
    f.literal(7);
    f.run(1, 2);
    f.run(2, 3);
    f.run(3, 4);
    f.run(4, 5);    // high nibble 1
    f.run(5, 19);   // low nibble 15
    f.run(6, 20);   // nibble 0 + byte 0
    f.run(9, 275);  // low nibble 0 + byte 255
    const std::size_t total = 1 + 2 + 3 + 4 + 5 + 19 + 20 + 275;
    const Bytes out = run_frame(frame_record(0, f, false), Bytes(total, 0xEE));
    Bytes want{7, 1, 1, 2, 2, 2, 3, 3, 3, 3};
    want.insert(want.end(), 5, 4);
    want.insert(want.end(), 19, 5);
    want.insert(want.end(), 20, 6);
    want.insert(want.end(), 275, 9);
    CHECK(out == want);
}

TEST_CASE("MUX delta-mode codes keep skipped pixels and stop with the pixel stream", "[formats][mux]") {
    FrameCodes f;
    f.delta = true;
    f.skip(3);
    f.literal(1);
    f.run(2, 4);
    f.skip(0);
    f.run(3, 6);
    f.skip(2);  // trailing skips after the last pixel are never read
    const Bytes out = run_frame(frame_record(0, f, false), Bytes(16, 0xAA));
    CHECK(out == Bytes{0xAA, 0xAA, 0xAA, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 0xAA, 0xAA});
}

TEST_CASE("MUX start offset, skip-only frame and the no-display flag", "[formats][mux]") {
    FrameCodes f;
    f.run(4, 3);
    Bytes rec = frame_record(0, f, false);
    put32(rec, 1, 5);
    CHECK(run_frame(rec, Bytes(8, 0)) == Bytes{0, 0, 0, 0, 0, 4, 4, 4});
    Bytes hidden = rec;
    hidden[0] = 0x08;
    CHECK(run_frame(hidden, Bytes(8, 0)) == Bytes(8, 0));
    FrameCodes s;
    s.delta = true;
    s.skip(200);
    CHECK(run_frame(frame_record(0, s, false), Bytes(8, 1)) == Bytes(8, 1));  // P = 0: nothing changes
}

TEST_CASE("MUX LZ packing: 31 flags per word, end marker, overlapping back references", "[formats][mux]") {
    // 70 literal codes, the last 30 pixels equal: control 12 bytes (3 words), pixels 70 bytes.
    FrameCodes f;
    for (int i = 0; i < 40; ++i) {
        f.literal(static_cast<std::uint8_t>(i * 37 + 1));
    }
    for (int i = 0; i < 30; ++i) {
        f.literal(0x55);
    }
    Bytes streams = f.ctl.out;
    streams.insert(streams.end(), f.pix.begin(), f.pix.end());
    REQUIRE(streams.size() == 82);
    // Hand packing: 53 one-byte literal runs (two flag words: 31 + 24 flags with the end marker), then two copies
    // from distance 1 (17 + 12 bytes, overlapping).
    LzWriter w;
    for (std::size_t i = 0; i < 53; ++i) {
        w.literals(&streams[i], 1);
    }
    w.back(1, 17);
    w.back(1, 12);
    w.close();
    Bytes rec(13, 0);
    rec[0] = 0x04;
    put32(rec, 5, static_cast<std::uint32_t>(f.ctl.out.size()));
    put32(rec, 9, static_cast<std::uint32_t>(f.pix.size()));
    Bytes packed = rec;
    packed.insert(packed.end(), w.out.begin(), w.out.end());
    CHECK(run_frame(packed, Bytes(70, 0)) == f.pix);
    // The test packer's own output decodes the same.
    const Bytes lz = lz_pack(streams);
    rec.insert(rec.end(), lz.begin(), lz.end());
    CHECK(run_frame(rec, Bytes(70, 0)) == f.pix);
}

TEST_CASE("MUX 7-bit pixel packing (flag 0x01)", "[formats][mux]") {
    // Pixels 1 2 3 1 2 3 1 2 0x7F: literals, a back reference of distance 3 and length 5, a literal.
    Bytes rec(13, 0);
    rec[0] = 0x01;
    put32(rec, 9, 9);
    const Bytes packed{1, 2, 3, static_cast<std::uint8_t>(0x100 - 3), 0x30, 0x7F};
    rec.insert(rec.end(), packed.begin(), packed.end());
    ControlWriter c;
    for (int i = 0; i < 9; ++i) {
        c.bit(false);
    }
    rec.insert(rec.end(), c.out.begin(), c.out.end());
    CHECK(run_frame(rec, Bytes(9, 0)) == Bytes{1, 2, 3, 1, 2, 3, 1, 2, 0x7F});
}

TEST_CASE("MUX file: header, chunks, palettes, audio and a round trip of key and delta frames", "[formats][mux]") {
    constexpr std::uint16_t w = 64;
    constexpr std::uint16_t h = 40;
    std::vector<Bytes> pics;
    std::vector<Bytes> blocks;
    Bytes previous;
    for (int t = 0; t < 6; ++t) {
        pics.push_back(picture(w, h, t));
        const bool key = t == 0;
        const FrameCodes codes = encode(pics.back(), key ? nullptr : &previous);
        Bytes b;
        if (t % 4 == 0) {
            chunk(b, t == 0 ? mux_chunk::audio_first : mux_chunk::audio, Bytes{0x80, 0xFF, 0x00, 0x81});
        }
        if (t == 0) {
            chunk(b, mux_chunk::palette, palette_bytes());
        }
        chunk(b, mux_chunk::frame, frame_record(0, codes, t % 2 == 1));
        chunk(b, mux_chunk::frame_number, frame_number(static_cast<std::uint16_t>(t)));
        blocks.push_back(b);
        previous = pics.back();
    }
    blocks.push_back(end_block());
    const MuxFile file = read_mux(mux_file(w, h, blocks), "synthetic.mux");
    CHECK(file.header.width == w);
    CHECK(file.header.height == h);
    CHECK(file.header.timer == 8285);
    CHECK(file.header.frame_us() == 83'323);
    CHECK(file.frame_count == 6);

    const PcmSound audio = mux_audio(file);
    CHECK(audio.sample_rate == 22050);
    CHECK(audio.channels == 1);
    CHECK(audio.samples == std::vector<std::int16_t>{0, 127 * 256, -128 * 256, 256, 0, 127 * 256, -128 * 256, 256});

    MuxDecoder dec(file);
    CHECK(dec.frame() == -1);
    for (int t = 0; t < 6; ++t) {
        REQUIRE(dec.next_frame());
        CHECK(dec.frame() == t);
        CHECK(Bytes(dec.pixels().begin(), dec.pixels().end()) == pics[static_cast<std::size_t>(t)]);
    }
    CHECK_FALSE(dec.next_frame());
    // Palette bytes go to the DAC >> 2 and are widened (byte i of the chunk is i & 0xFF here).
    const auto at = [](std::size_t i) { return expand_6bit(static_cast<std::uint8_t>((i & 0xFFU) >> 2U)); };
    for (std::size_t k = 0; k < Palette::kColors; ++k) {
        CHECK(dec.palette().colors[k] == Rgb{at(3 * k), at(3 * k + 1), at(3 * k + 2)});
    }
}

TEST_CASE("MUX container errors name the file, offset and values", "[formats][mux]") {
    Bytes ok_block;
    chunk(ok_block, mux_chunk::frame_number, frame_number(0));
    const Bytes good = mux_file(8, 2, {ok_block, end_block()});
    CHECK_NOTHROW(read_mux(good, "good.mux"));

    CHECK_THROWS_WITH(read_mux(Bytes(10, 0), "short.mux"),
                      ContainsSubstring("short.mux") && ContainsSubstring("too short"));
    Bytes bad_sig = good;
    bad_sig[0] = 0x08;
    CHECK_THROWS_WITH(read_mux(bad_sig, "sig.mux"), ContainsSubstring("signature 0xaa08"));
    Bytes bad_size = good;
    put16(bad_size, 0x1C, 0);
    CHECK_THROWS_WITH(read_mux(bad_size, "size.mux"), ContainsSubstring("frame size 0x2"));
    Bytes bad_timer = good;
    put16(bad_timer, 0x0C, 0);
    CHECK_THROWS_WITH(read_mux(bad_timer, "t.mux"), ContainsSubstring("timer 0"));
    Bytes bad_entries = good;
    put16(bad_entries, 0x06, 0x4000);
    CHECK_THROWS_WITH(read_mux(bad_entries, "e.mux"), ContainsSubstring("block entries"));
    Bytes bad_offset = good;
    put32(bad_offset, 0x20, 0x00FFFFFF);
    CHECK_THROWS_WITH(read_mux(bad_offset, "o.mux"), ContainsSubstring("block 0 offset 0xffffff"));
    Bytes bad_chunk = good;
    put32(bad_chunk, 0x20 + 4 * 3 + 8 + 2, 100);  // first chunk claims 100 payload bytes
    CHECK_THROWS_WITH(read_mux(bad_chunk, "c.mux"), ContainsSubstring("needs 100 bytes"));
    Bytes pal_block;
    chunk(pal_block, mux_chunk::palette, Bytes(767, 0));
    CHECK_THROWS_WITH(read_mux(mux_file(8, 2, {pal_block}), "p.mux"), ContainsSubstring("767 bytes, expected 768"));
    Bytes short_frame;
    chunk(short_frame, mux_chunk::frame, Bytes(12, 0));
    CHECK_THROWS_WITH(read_mux(mux_file(8, 2, {short_frame}), "f.mux"), ContainsSubstring("needs 13"));
    Bytes cut = good;
    cut.pop_back();  // the end block loses its last header byte
    CHECK_THROWS_WITH(read_mux(cut, "cut.mux"), ContainsSubstring("too few for a chunk header"));
}

TEST_CASE("MUX codec errors stop at the buffer limits", "[formats][mux]") {
    FrameCodes run;
    run.run(1, 10);
    CHECK_THROWS_WITH(run_frame(frame_record(0, run, false), Bytes(9, 0)), ContainsSubstring("runs past the 9-pixel"));
    FrameCodes skip;
    skip.delta = true;
    skip.skip(20);
    skip.literal(1);
    CHECK_THROWS_WITH(run_frame(frame_record(0, skip, false), Bytes(9, 0)), ContainsSubstring("skipping 20"));
    Bytes start = frame_record(0, run, false);
    put32(start, 1, 100);
    CHECK_THROWS_WITH(run_frame(start, Bytes(9, 0)), ContainsSubstring("start offset 100"));

    // Control stream ends before the pixel stream: needs a word that is not there.
    FrameCodes lit;
    for (int i = 0; i < 33; ++i) {
        lit.literal(1);
    }
    Bytes cut = frame_record(0, lit, false);
    put32(cut, 5, 4);  // claim a 4-byte control stream: the 33rd code has no word
    cut.erase(cut.begin() + 13 + 4, cut.begin() + 13 + 8);
    CHECK_THROWS_WITH(run_frame(cut, Bytes(40, 0)), ContainsSubstring("control stream ends"));

    Bytes sizes = frame_record(0, lit, false);
    put32(sizes, 9, 1000);
    CHECK_THROWS_WITH(run_frame(sizes, Bytes(40, 0)), ContainsSubstring("record holds"));

    Bytes huge(13, 0);
    huge[0] = 0x04;
    put32(huge, 5, 0xFFFFFFF0U);
    put32(huge, 9, 0xFFFFFFF0U);
    CHECK_THROWS_WITH(run_frame(huge, Bytes(40, 0)), ContainsSubstring("too large"));

    // LZ: a back reference before the start of the output, and a stream that ends early.
    LzWriter back;
    back.back(3, 2);
    back.close();
    Bytes rec(13, 0);
    rec[0] = 0x04;
    put32(rec, 5, 4);
    put32(rec, 9, 1);
    rec.insert(rec.end(), back.out.begin(), back.out.end());
    CHECK_THROWS_WITH(run_frame(rec, Bytes(4, 0)), ContainsSubstring("back reference before the start"));
    Bytes early(13, 0);
    early[0] = 0x04;
    put32(early, 5, 4);
    put32(early, 9, 1);
    early.insert(early.end(), {0x00, 0x00, 0x00, 0xC0});  // flag word: literal run, then the end marker
    CHECK_THROWS_WITH(run_frame(early, Bytes(4, 0)), ContainsSubstring("packed frame data ends"));
}

TEST_CASE("MUX: truncated and corrupted files throw FormatError or decode, never crash", "[formats][mux]") {
    constexpr std::uint16_t w = 32;
    constexpr std::uint16_t h = 16;
    std::vector<Bytes> blocks;
    Bytes previous;
    for (int t = 0; t < 3; ++t) {
        const Bytes pic = picture(w, h, t);
        Bytes b;
        chunk(b, mux_chunk::frame, frame_record(0, encode(pic, t == 0 ? nullptr : &previous), t != 0));
        blocks.push_back(b);
        previous = pic;
    }
    blocks.push_back(end_block());
    const Bytes good = mux_file(w, h, blocks);
    const auto run_all = [](const Bytes& bytes) {
        try {
            const MuxFile f = read_mux(bytes, "x.mux");
            MuxDecoder d(f);
            while (d.next_frame()) {
                REQUIRE(d.pixels().size() == std::size_t{f.header.width} * f.header.height);
            }
            (void)mux_audio(f);
        } catch (const FormatError&) {
            // rejected: fine
        }
    };
    for (std::size_t n = 0; n < good.size(); n += 7) {
        run_all(Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n)));
    }
    std::uint32_t seed = 99;
    for (int i = 0; i < 2000; ++i) {
        Bytes bad = good;
        for (int k = 0; k < 3; ++k) {
            seed = seed * 1664525U + 1013904223U;
            bad[(seed >> 8U) % bad.size()] = static_cast<std::uint8_t>(seed >> 24U);
        }
        run_all(bad);
    }
}

TEST_CASE("real MUX videos (A4_TEST_MUX)", "[formats][mux][real]") {
    const std::string env = env_value("A4_TEST_MUX");
    if (env.empty()) {
        SKIP("A4_TEST_MUX not set");
    }
    std::stringstream list(env);
    std::string path;
    while (std::getline(list, path, ';')) {
        if (path.empty()) {
            continue;
        }
        INFO("video: " << path);
        const MuxFile file = read_mux(FileSource(path));
        MuxDecoder dec(file);
        std::size_t frames = 0;
        std::uint64_t hash = 14695981039346656037ULL;  // FNV-1a over every frame, to compare with other decoders
        while (dec.next_frame()) {
            ++frames;
            for (const std::uint8_t v : dec.pixels()) {
                hash = (hash ^ v) * 1099511628211ULL;
            }
        }
        CHECK(frames == file.frame_count);
        const PcmSound audio = mux_audio(file);
        std::cout << path << ": " << file.header.width << "x" << file.header.height << ", " << frames << " frames, "
                  << audio.samples.size() << " samples at " << audio.sample_rate << " Hz, frames FNV-1a " << std::hex
                  << hash << std::dec << "\n";
    }
}
