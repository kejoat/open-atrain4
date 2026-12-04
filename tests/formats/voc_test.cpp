#include "oa4/formats/voc.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "oa4/formats/error.hpp"
#include "oa4/formats/wav.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::formats;

namespace {
using Bytes = std::vector<std::uint8_t>;

Bytes voc_header() {
    Bytes v;
    const char magic[] = "Creative Voice File\x1A";
    v.insert(v.end(), magic, magic + 20);
    v.insert(v.end(), {0x1A, 0x00, 0x0A, 0x01, 0x29, 0x11});  // header size, version 1.10, checksum
    return v;
}
void block(Bytes& v, std::uint8_t type, const Bytes& payload) {
    v.push_back(type);
    v.push_back(static_cast<std::uint8_t>(payload.size()));
    v.push_back(static_cast<std::uint8_t>(payload.size() >> 8U));
    v.push_back(static_cast<std::uint8_t>(payload.size() >> 16U));
    v.insert(v.end(), payload.begin(), payload.end());
}
Voc parse(const Bytes& b, const char* name = "t.voc") {
    return read_voc(MemorySource(name, b));
}
}  // namespace

TEST_CASE("VOC block 1 decodes 8-bit unsigned PCM at 1e6/(256-rate)", "[formats][voc]") {
    Bytes v = voc_header();
    block(v, 1, {156, 0, 128, 255, 0});  // 1000000 / 100 = 10000 Hz
    v.push_back(0);                      // terminator
    const Voc voc = parse(v);
    CHECK(voc.version == 0x010A);
    CHECK(voc.sound.sample_rate == 10000);
    CHECK(voc.sound.channels == 1);
    CHECK(voc.sound.samples == std::vector<std::int16_t>{0, 127 * 256, -128 * 256});
    REQUIRE(voc.blocks.size() == 2);
    CHECK(voc.blocks[0].type == 1);
    CHECK(voc.blocks[0].offset == 26);
    CHECK(voc.blocks[1].type == 0);
}

TEST_CASE("VOC with continuation, silence, text, marker and repeat blocks", "[formats][voc]") {
    Bytes v = voc_header();
    block(v, 5, {'h', 'i'});
    block(v, 1, {156, 0, 129});
    block(v, 2, {130});
    block(v, 3, {1, 0, 156});  // silence of 2 samples
    block(v, 4, {7, 0});       // marker
    block(v, 6, {1, 0});       // repeat 1 more time
    block(v, 2, {131});
    block(v, 7, {});
    const Voc voc = parse(v);  // no terminator: allowed
    CHECK(voc.text == "hi");
    CHECK(voc.sound.samples == std::vector<std::int16_t>{256, 512, 0, 0, 768, 768});
}

TEST_CASE("VOC block 8+1 and block 9", "[formats][voc]") {
    Bytes v = voc_header();
    // extended: divisor 65536-1000 -> 256e6/(2*1000)... mono here: 256000000/(1*(65536-65036)) = 512000 is silly,
    // so pick divisor for 22050 Hz mono: 65536 - 256000000/22050 = 65536 - 11610 = 53926 (gives 22050 within rounding)
    block(v, 8, {static_cast<std::uint8_t>(53926 & 0xFF), static_cast<std::uint8_t>(53926 >> 8U), 0, 0});
    block(v, 1, {0, 0, 128});
    const Voc a = parse(v);
    CHECK(a.sound.sample_rate == 256000000U / 11610U);
    CHECK(a.sound.channels == 1);

    Bytes w = voc_header();
    // 16-bit stereo 8000 Hz: rate u32, bits, channels, codec u16, reserved u32
    block(w, 9, {0x40, 0x1F, 0, 0, 16, 2, 4, 0, 0, 0, 0, 0, 0x00, 0x80, 0xFF, 0x7F});
    const Voc b = parse(w);
    CHECK(b.sound.sample_rate == 8000);
    CHECK(b.sound.channels == 2);
    CHECK(b.sound.samples == std::vector<std::int16_t>{-32768, 32767});
}

TEST_CASE("VOC errors", "[formats][voc]") {
    CHECK_THROWS_WITH(parse(Bytes(30, 'x'), "bad.voc"), ContainsSubstring("bad.voc") && ContainsSubstring("signature"));
    CHECK_THROWS_AS(parse(Bytes(10)), FormatError);

    Bytes adpcm = voc_header();
    block(adpcm, 1, {156, 1, 0});
    CHECK_THROWS_WITH(parse(adpcm), ContainsSubstring("codec 1") && ContainsSubstring("0x1a"));

    Bytes trunc = voc_header();
    block(trunc, 1, {156, 0, 1, 2, 3});
    trunc.pop_back();
    CHECK_THROWS_WITH(parse(trunc), ContainsSubstring("0x1a") && ContainsSubstring("payload"));

    Bytes rate = voc_header();
    block(rate, 1, {156, 0, 1});
    block(rate, 1, {206, 0, 1});
    CHECK_THROWS_WITH(parse(rate), ContainsSubstring("changes the format"));

    CHECK_THROWS_WITH(parse(voc_header()), ContainsSubstring("no sound"));
}

TEST_CASE("WAV writer produces a canonical 44-byte header", "[formats][voc][wav]") {
    PcmSound s{22050, 1, {1, -2, 3}};
    const auto w = encode_wav(s);
    REQUIRE(w.size() == 44 + 6);
    CHECK(std::string(w.begin(), w.begin() + 4) == "RIFF");
    CHECK(w[4] == 42);  // size - 8
    CHECK(std::string(w.begin() + 8, w.begin() + 16) == "WAVEfmt ");
    CHECK(w[24] == (22050 & 0xFF));
    CHECK(w[28] == ((22050 * 2) & 0xFF));
    CHECK(w[40] == 6);
    CHECK(w[46] == 0xFE);  // -2 low byte
    CHECK(w[47] == 0xFF);
    CHECK_THROWS_AS(encode_wav(PcmSound{0, 1, {}}), FormatError);
}
