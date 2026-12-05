#include "oa4/formats/wav.hpp"

#include <algorithm>
#include <limits>
#include <string_view>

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

namespace {
std::uint32_t get16(std::span<const std::uint8_t> b, std::size_t at) {
    return b[at] | (static_cast<std::uint32_t>(b[at + 1]) << 8U);
}
std::uint32_t get32(std::span<const std::uint8_t> b, std::size_t at) {
    return get16(b, at) | (get16(b, at + 2) << 16U);
}
bool tag_is(std::span<const std::uint8_t> b, std::size_t at, std::string_view tag) {
    return std::equal(tag.begin(), tag.end(), b.begin() + static_cast<std::ptrdiff_t>(at));
}
}  // namespace

PcmSound read_wav(std::span<const std::uint8_t> bytes, const std::string& what) {
    if (bytes.size() < 12 || !tag_is(bytes, 0, "RIFF") || !tag_is(bytes, 8, "WAVE")) {
        detail::fail(what, ": not a RIFF/WAVE file (", bytes.size(), " bytes)");
    }
    std::uint32_t format = 0;
    std::uint32_t channels = 0;
    std::uint32_t rate = 0;
    std::uint32_t bits = 0;
    bool have_fmt = false;
    std::span<const std::uint8_t> data;
    bool have_data = false;
    std::size_t at = 12;
    while (at + 8 <= bytes.size()) {
        const std::uint32_t size = get32(bytes, at + 4);
        if (size > bytes.size() - at - 8) {
            detail::fail(what, ": chunk at offset ", at, " claims ", size, " bytes, only ", bytes.size() - at - 8,
                         " left");
        }
        const auto body = bytes.subspan(at + 8, size);
        if (tag_is(bytes, at, "fmt ")) {
            if (size < 16) {
                detail::fail(what, ": fmt chunk has ", size, " bytes, expected at least 16");
            }
            format = get16(body, 0);
            channels = get16(body, 2);
            rate = get32(body, 4);
            bits = get16(body, 14);
            if (format == 0xFFFEU && size >= 26) {
                format = get16(body, 24);  // WAVE_FORMAT_EXTENSIBLE: first word of the sub-format GUID
            }
            have_fmt = true;
        } else if (tag_is(bytes, at, "data")) {
            data = body;
            have_data = true;
        }
        at += 8 + std::size_t{size} + (size & 1U);  // chunks are padded to even sizes
    }
    if (!have_fmt || !have_data) {
        detail::fail(what, ": ", have_fmt ? "no data chunk" : "no fmt chunk");
    }
    if (format != 1 || (bits != 8 && bits != 16) || channels < 1 || channels > 2 || rate == 0) {
        detail::fail(what, ": format ", format, ", ", bits, " bit, ", channels, " channel(s), ", rate,
                     " Hz; expected PCM (format 1), 8 or 16 bit, 1 or 2 channels");
    }
    PcmSound sound;
    sound.sample_rate = rate;
    sound.channels = static_cast<std::uint16_t>(channels);
    const std::size_t frame = std::size_t{channels} * (bits / 8U);
    const std::size_t frames = data.size() / frame;
    sound.samples.resize(frames * channels);
    for (std::size_t i = 0; i < sound.samples.size(); ++i) {
        sound.samples[i] = bits == 8 ? static_cast<std::int16_t>((static_cast<int>(data[i]) - 128) * 256)
                                     : static_cast<std::int16_t>(static_cast<std::uint16_t>(get16(data, i * 2)));
    }
    return sound;
}

}  // namespace oa4::formats
