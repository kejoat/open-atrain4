// AdLib music of the English floppy edition (NW<n>.ADD): parser, driver port and the Opl2 emulation.
// The synthetic song and its register trace in adlib_synthetic.hpp were produced by running the original driver on a
// song written for this test (original/tools/adlib_trace.py); they contain no game data. The real-data cases skip
// unless the edition's files are given: A4_TEST_EXE_EN_FLOPPY_A = path of the floppy's _.EXE (the NW*.ADD files are
// read from its folder); A4_TEST_ADLIB_TRACE + A4_TEST_ADLIB_FILE (+ A4_TEST_ADLIB_NOLOOP for a --noloop trace) compare
// one file with a trace of the original driver.
#include "oa4/formats/adlib_music.hpp"

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "adlib_synthetic.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/opl2.hpp"

using namespace oa4::formats;

namespace {

std::string env(const char* name) {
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

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct Write {
    std::uint32_t tick;
    std::uint8_t reg;
    std::uint8_t value;
    bool operator==(const Write&) const = default;
};

// begin() writes carry tick 0, like the driver trace (the game's first tick is tick 0 as well).
std::vector<Write> trace(const AdlibSong& song, bool loop, int ticks) {
    std::vector<Write> out;
    std::uint32_t tick = 0;
    AdlibSequencer seq(song, loop);
    const AdlibWrite sink = [&](std::uint8_t r, std::uint8_t v) { out.push_back({tick, r, v}); };
    seq.begin(sink);
    for (; tick < static_cast<std::uint32_t>(ticks); ++tick) {
        seq.tick(sink);
    }
    return out;
}

std::vector<std::uint8_t> synthetic() {
    return {oa4::test::kSyntheticAdlm.begin(), oa4::test::kSyntheticAdlm.end()};
}

double peak(const std::vector<std::int16_t>& pcm) {
    double p = 0;
    for (const std::int16_t s : pcm) {
        p = std::max(p, std::fabs(static_cast<double>(s)));
    }
    return p / 32768.0;
}

}  // namespace

TEST_CASE("adlib: parser reads header, instruments and tracks", "[formats][adlib]") {
    const auto bytes = synthetic();
    const AdlibSong song = parse_adlib_music(bytes, "synthetic");
    CHECK_FALSE(song.melodic_only);
    CHECK(song.bd_flags == 0);
    CHECK(song.instruments.size() == 2);
    CHECK(song.instruments[0].bytes[1] == 0x2F);
    for (const int t : {0, 1, 6, 7, 8, 10}) {
        CHECK(song.has_track(t));
    }
    for (const int t : {2, 3, 4, 5, 9}) {
        CHECK_FALSE(song.has_track(t));
    }
    const auto ev = song.events(0);
    REQUIRE(ev.size() > 6);
    CHECK(ev[0].op == adlib_op::note);
    CHECK(ev[0].param == 0x80);
    CHECK(ev.back().op == adlib_op::end);
    CHECK(song.track_ticks(0) == 8 + 10 + 2 + 6 + 4 + 5);
    CHECK(song.duration_ticks() == 35);
}

TEST_CASE("adlib: parser rejects damaged files with a clear message", "[formats][adlib]") {
    auto bytes = synthetic();
    SECTION("too short") {
        CHECK_THROWS_AS(parse_adlib_music(std::span<const std::uint8_t>(bytes).first(20), "short"), FormatError);
    }
    SECTION("signature") {
        bytes[0] = 'X';
        CHECK_THROWS_WITH(parse_adlib_music(bytes, "bad"), Catch::Matchers::ContainsSubstring("ADLM"));
    }
    SECTION("track outside the file") {
        bytes[8] = 0xFF;
        bytes[9] = 0xFF;
        CHECK_THROWS_WITH(parse_adlib_music(bytes, "bad"), Catch::Matchers::ContainsSubstring("outside the file"));
    }
    SECTION("no end event") {
        bytes.back() = 0x82;  // the last track's end event becomes a note
        CHECK_THROWS_WITH(parse_adlib_music(bytes, "bad"), Catch::Matchers::ContainsSubstring("end event"));
    }
    SECTION("instrument table position") {
        bytes[0x34] = 0xF0;
        CHECK_THROWS_AS(parse_adlib_music(bytes, "bad"), FormatError);
    }
}

TEST_CASE("adlib: the sequencer makes the register writes of the original driver", "[formats][adlib]") {
    const auto bytes = synthetic();
    const AdlibSong song = parse_adlib_music(bytes, "synthetic");
    const std::vector<Write> got = trace(song, true, 100);
    std::vector<Write> expected;
    for (const std::uint32_t p : oa4::test::kSyntheticAdlmTrace) {
        expected.push_back({p >> 16U, static_cast<std::uint8_t>(p >> 8U), static_cast<std::uint8_t>(p)});
    }
    REQUIRE(got.size() == expected.size());
    for (std::size_t i = 0; i < got.size(); ++i) {
        INFO("write " << i << ": tick " << got[i].tick << " reg " << int{got[i].reg} << " value " << int{got[i].value}
                      << " expected tick " << expected[i].tick << " reg " << int{expected[i].reg} << " value "
                      << int{expected[i].value});
        REQUIRE(got[i] == expected[i]);
    }
}

TEST_CASE("adlib: without looping every track ends and keys off", "[formats][adlib]") {
    const auto bytes = synthetic();
    const AdlibSong song = parse_adlib_music(bytes, "synthetic");
    AdlibSequencer seq(song, false);
    std::vector<Write> out;
    std::uint32_t tick = 0;
    const AdlibWrite sink = [&](std::uint8_t r, std::uint8_t v) { out.push_back({tick, r, v}); };
    seq.begin(sink);
    for (; tick < 200 && !seq.finished(); ++tick) {
        seq.tick(sink);
    }
    CHECK(seq.finished());
    CHECK(tick > 35);
    CHECK(tick < 60);
    // channel 0 is keyed off at the end
    bool keyed_off = false;
    for (const Write& w : out) {
        keyed_off = w.reg == 0xB0 && (w.value & 0x20U) == 0 && w.tick > 30;
        if (keyed_off) {
            break;
        }
    }
    CHECK(keyed_off);
}

TEST_CASE("opl2: a sine carrier plays the programmed pitch", "[formats][adlib][opl2]") {
    Opl2 chip;
    chip.write(0x01, 0x20);
    // operator 0 (modulator, silent: level 63) and 3 (carrier): sine, full level, fast attack, no decay
    chip.write(0x20, 0x21);
    chip.write(0x40, 0x3F);
    chip.write(0x23, 0x21);
    chip.write(0x43, 0x00);
    chip.write(0x63, 0xF0);
    chip.write(0x83, 0x0F);
    chip.write(0xC0, 0x01);  // additive, so the silent modulator does not matter
    chip.write(0xA0, 0x57);  // F-number 343, block 4: about 260 Hz
    chip.write(0xB0, 0x31 | (4 << 2));
    std::vector<std::int16_t> pcm(Opl2::kSampleRate);
    chip.generate(pcm);
    int crossings = 0;
    for (std::size_t i = 4000; i + 1 < pcm.size(); ++i) {
        crossings += (pcm[i] < 0) != (pcm[i + 1] < 0) ? 1 : 0;
    }
    const double seconds = static_cast<double>(pcm.size() - 4000) / Opl2::kSampleRate;
    const double hz = crossings / 2.0 / seconds;
    CHECK(hz == Catch::Approx(260.0).margin(8.0));
    CHECK(peak(pcm) > 0.05);
    CHECK(peak(pcm) < 0.9);
}

TEST_CASE("opl2: key off fades out and a silent chip stays silent", "[formats][adlib][opl2]") {
    Opl2 chip;
    chip.write(0x01, 0x20);
    chip.write(0x23, 0x21);
    chip.write(0x43, 0x00);
    chip.write(0x63, 0xF0);
    chip.write(0x83, 0x0F);
    chip.write(0xC0, 0x01);
    chip.write(0xA0, 0x57);
    chip.write(0xB0, 0x31 | (4 << 2));
    std::vector<std::int16_t> pcm(10000);
    chip.generate(pcm);
    CHECK(peak(pcm) > 0.05);
    chip.write(0xB0, 0x11 | (4 << 2));  // key off
    std::vector<std::int16_t> tail(Opl2::kSampleRate * 3);
    chip.generate(tail);
    const std::vector<std::int16_t> last(tail.end() - 2000, tail.end());
    CHECK(peak(last) < 0.001);

    Opl2 quiet;
    std::vector<std::int16_t> none(2000);
    quiet.generate(none);
    CHECK(peak(none) == 0.0);
}

TEST_CASE("adlib: the player renders the synthetic song and ends when it does not loop", "[formats][adlib]") {
    const auto bytes = synthetic();
    SECTION("looping song keeps sounding") {
        AdlibPlayer player(parse_adlib_music(bytes, "synthetic"), true);
        std::vector<std::int16_t> pcm(Opl2::kSampleRate * 2 * 4);  // 4 s stereo
        player.render(pcm);
        CHECK_FALSE(player.finished());
        CHECK(peak(pcm) > 0.02);
        CHECK(peak(pcm) < 0.95);
        CHECK(player.ticks() == 240);  // 4 s at 60 Hz
        for (std::size_t i = 0; i + 1 < pcm.size(); i += 2) {
            REQUIRE(pcm[i] == pcm[i + 1]);  // mono chip: both channels equal
        }
    }
    SECTION("one pass finishes with silence") {
        AdlibPlayer player(parse_adlib_music(bytes, "synthetic"), false);
        std::vector<std::int16_t> pcm(Opl2::kSampleRate * 2 * 6);
        player.render(pcm);
        CHECK(player.finished());
        const std::vector<std::int16_t> last(pcm.end() - 4000, pcm.end());
        CHECK(peak(last) < 0.001);
    }
}

TEST_CASE("adlib: real floppy files parse and render (A4_TEST_EXE_EN_FLOPPY_A)", "[formats][adlib][real]") {
    const std::string exe = env("A4_TEST_EXE_EN_FLOPPY_A");
    if (exe.empty()) {
        SKIP("A4_TEST_EXE_EN_FLOPPY_A not set");
    }
    const std::filesystem::path dir = std::filesystem::path(exe).parent_path();
    int found = 0;
    for (int n = 1; n <= 11; ++n) {
        std::filesystem::path path;
        for (const char* pattern : {"NW%d.ADD", "nw%d.add"}) {
            char name[16];
            std::snprintf(name, sizeof name, pattern, n);
            if (std::filesystem::exists(dir / name)) {
                path = dir / name;
                break;
            }
        }
        if (path.empty()) {
            continue;
        }
        ++found;
        INFO("file: " << path.string());
        const auto bytes = read_file(path);
        const AdlibSong song = parse_adlib_music(bytes, path.filename().string());
        CHECK(song.instruments.size() >= 3);
        CHECK(song.duration_ticks() > 100);
        const bool loops = !(n == 5 || n == 6 || n == 7 || n == 10);
        AdlibPlayer player(song, loops);
        std::vector<std::int16_t> pcm(Opl2::kSampleRate * 2 * 8);
        player.render(pcm);
        double sq = 0;
        for (const std::int16_t v : pcm) {
            sq += static_cast<double>(v) * v;
        }
        std::cout << "  " << path.filename().string() << ": " << song.instruments.size() << " instruments, "
                  << song.duration_ticks() << " ticks, peak " << peak(pcm) << ", rms "
                  << std::sqrt(sq / static_cast<double>(pcm.size())) / 32768.0 << '\n';
        CHECK(peak(pcm) > 0.02);
        CHECK(peak(pcm) < 1.0);
    }
    if (found == 0) {
        SKIP("no NW*.ADD next to " + exe);
    }
}

TEST_CASE("adlib: a real file traces exactly like the original driver (A4_TEST_ADLIB_TRACE)",
          "[formats][adlib][real]") {
    const std::string trace_path = env("A4_TEST_ADLIB_TRACE");
    const std::string file = env("A4_TEST_ADLIB_FILE");
    if (trace_path.empty() || file.empty()) {
        SKIP("A4_TEST_ADLIB_TRACE / A4_TEST_ADLIB_FILE not set");
    }
    // one "tick reg value" per line (original/tools/adlib_trace.py), the song looping
    std::ifstream in(trace_path);
    std::vector<Write> expected;
    std::uint32_t t = 0;
    std::uint32_t r = 0;
    std::uint32_t v = 0;
    std::uint32_t last = 0;
    while (in >> t >> r >> v) {
        expected.push_back({t, static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(v)});
        last = t;
    }
    REQUIRE_FALSE(expected.empty());
    const auto bytes = read_file(file);
    const AdlibSong song = parse_adlib_music(bytes, file);
    const bool loop = env("A4_TEST_ADLIB_NOLOOP").empty();  // set for a trace made with --noloop
    const std::vector<Write> got = trace(song, loop, static_cast<int>(last) + 1);
    REQUIRE(got.size() == expected.size());
    for (std::size_t i = 0; i < got.size(); ++i) {
        INFO("write " << i << ": got tick " << got[i].tick << " reg " << int{got[i].reg} << " value "
                      << int{got[i].value} << ", expected tick " << expected[i].tick << " reg " << int{expected[i].reg}
                      << " value " << int{expected[i].value});
        REQUIRE(got[i] == expected[i]);
    }
}
