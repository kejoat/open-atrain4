#include "oa4/formats/wav.hpp"

#include <limits>

#include "detail.hpp"
#include "oa4/formats/png.hpp"

namespace oa4::formats {

namespace {
void put16(std::vector<std::uint8_t>& v, std::uint32_t x) {
    v.push_back(static_cast<std::uint8_t>(x));
    v.push_back(static_cast<std::uint8_t>(x >> 8U));
}
void put32(std::vector<std::uint8_t>& v, std::uint32_t x) {
    put16(v, x & 0xFFFFU);
    put16(v, x >> 16U);
}
void put_tag(std::vector<std::uint8_t>& v, const char (&t)[5]) {
    v.insert(v.end(), t, t + 4);
}
}  // namespace

std::vector<std::uint8_t> encode_wav(const PcmSound& sound) {
    if (sound.channels == 0 || sound.sample_rate == 0) {
        detail::fail("WAV: sound has ", sound.sample_rate, " Hz and ", sound.channels, " channels");
    }
    const std::uint64_t data_bytes = std::uint64_t{sound.samples.size()} * 2;
    if (data_bytes > std::numeric_limits<std::uint32_t>::max() - 36) {
        detail::fail("WAV: ", data_bytes, " data bytes do not fit a RIFF file");
    }
    std::vector<std::uint8_t> w;
    w.reserve(44 + data_bytes);
    put_tag(w, "RIFF");
    put32(w, static_cast<std::uint32_t>(36 + data_bytes));
    put_tag(w, "WAVE");
    put_tag(w, "fmt ");
    put32(w, 16);
    put16(w, 1);  // PCM
    put16(w, sound.channels);
    put32(w, sound.sample_rate);
    put32(w, sound.sample_rate * sound.channels * 2U);
    put16(w, sound.channels * 2U);
    put16(w, 16);
    put_tag(w, "data");
    put32(w, static_cast<std::uint32_t>(data_bytes));
    for (const std::int16_t s : sound.samples) {
        put16(w, static_cast<std::uint16_t>(s));
    }
    return w;
}

void write_wav(const std::filesystem::path& path, const PcmSound& sound) {
    write_file(path, encode_wav(sound));
}

}  // namespace oa4::formats
