#include "oa4/content/flac.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

#include "oa4/content/edition.hpp"
#include "oa4/core/sha256.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace oa4::content;

namespace {

// Synthetic CD audio: a stereo tone with noise plus the extreme sample values.
std::vector<std::uint8_t> synthetic_pcm(std::size_t frames) {
    std::vector<std::uint8_t> pcm;
    pcm.reserve(frames * 4);
    std::uint32_t noise = 12345;
    const auto put = [&](std::int32_t v) {
        const auto u = static_cast<std::uint16_t>(static_cast<std::int16_t>(v));
        pcm.push_back(static_cast<std::uint8_t>(u & 0xFFU));
        pcm.push_back(static_cast<std::uint8_t>(u >> 8U));
    };
    for (std::size_t i = 0; i < frames; ++i) {
        noise = noise * 1103515245U + 12345U;
        const double t = static_cast<double>(i) / kCdSampleRate;
        const auto left = static_cast<std::int32_t>(12000.0 * std::sin(2 * std::numbers::pi * 440 * t)) +
                          static_cast<std::int32_t>((noise >> 16U) & 0xFFU) - 128;
        put(i == 7 ? -32768 : left);
        put(i == 7 ? 32767 : static_cast<std::int32_t>(static_cast<std::int16_t>(noise >> 8U)));
    }
    return pcm;
}

}  // namespace

TEST_CASE("FLAC round trip is lossless", "[content][flac]") {
    for (const std::size_t frames :
         {std::size_t{0}, std::size_t{1}, std::size_t{588}, std::size_t{4097}, std::size_t{3 * 588 * 75 + 11}}) {
        INFO("frames " << frames);
        const auto pcm = synthetic_pcm(frames);
        const auto flac = encode_flac(pcm, 5);
        REQUIRE(flac.size() > 4);
        CHECK(flac[0] == 'f');  // "fLaC" stream marker
        CHECK(flac[1] == 'L');
        const auto back = decode_flac(flac);
        CHECK(back.size() == pcm.size());
        CHECK(oa4::sha256_hex(back) == oa4::sha256_hex(pcm));
    }
    // Silence compresses well: the encoder really encodes.
    const std::vector<std::uint8_t> silence(std::size_t{588} * 4 * 75, 0);
    CHECK(encode_flac(silence).size() < silence.size() / 20);
}

TEST_CASE("FLAC errors", "[content][flac]") {
    CHECK_THROWS_WITH(encode_flac(std::vector<std::uint8_t>(6)), ContainsSubstring("not a multiple of 4"));
    auto flac = encode_flac(synthetic_pcm(10000));
    flac[flac.size() / 2] ^= 0x55U;  // damage a frame: CRC or MD5 check must fail
    CHECK_THROWS_AS(decode_flac(flac), ContentError);
    CHECK_THROWS_AS(decode_flac(std::vector<std::uint8_t>{1, 2, 3}), ContentError);
}
