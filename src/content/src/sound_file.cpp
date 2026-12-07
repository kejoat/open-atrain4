#include "oa4/content/sound_file.hpp"

#include <vorbis/codec.h>
#include <vorbis/vorbisfile.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <limits>
#include <vector>

#include "oa4/content/edition.hpp"
#include "oa4/content/flac.hpp"
#include "oa4/content/vfs.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/wav.hpp"

namespace oa4::content {

namespace {

constexpr std::uint64_t kMaxFrames = std::uint64_t{kMaxSoundSeconds + 1} * kMaxSoundRate;

// vorbisfile reads through these callbacks from memory (no temporary file).
struct MemoryStream {
    std::span<const std::uint8_t> bytes;
    std::size_t pos = 0;
};

std::size_t mem_read(void* out, std::size_t size, std::size_t count, void* source) {
    auto& s = *static_cast<MemoryStream*>(source);
    const std::size_t want = size * count;
    const std::size_t n = std::min(want, s.bytes.size() - s.pos);
    std::memcpy(out, s.bytes.data() + s.pos, n);
    s.pos += n;
    return size == 0 ? 0 : n / size;
}

int mem_seek(void* source, ogg_int64_t offset, int whence) {
    auto& s = *static_cast<MemoryStream*>(source);
    ogg_int64_t base = 0;
    switch (whence) {
        case SEEK_SET:
            break;
        case SEEK_CUR:
            base = static_cast<ogg_int64_t>(s.pos);
            break;
        case SEEK_END:
            base = static_cast<ogg_int64_t>(s.bytes.size());
            break;
        default:
            return -1;
    }
    const ogg_int64_t to = base + offset;
    if (to < 0 || to > static_cast<ogg_int64_t>(s.bytes.size())) {
        return -1;
    }
    s.pos = static_cast<std::size_t>(to);
    return 0;
}

long mem_tell(void* source) {  // NOLINT(google-runtime-int): the vorbisfile callback signature
    return static_cast<long>(static_cast<MemoryStream*>(source)->pos);  // NOLINT(google-runtime-int)
}

std::string vorbis_error(int code) {
    switch (code) {
        case OV_EREAD:
            return "read error";
        case OV_ENOTVORBIS:
            return "not an Ogg Vorbis stream";
        case OV_EVERSION:
            return "unsupported Vorbis version";
        case OV_EBADHEADER:
            return "broken Vorbis header";
        case OV_EFAULT:
            return "internal decoder error";
        case OV_HOLE:
            return "data interrupted (missing or broken page)";
        case OV_EBADLINK:
            return "broken stream link";
        case OV_EINVAL:
            return "invalid stream";
        default:
            return std::format("Vorbis error {}", code);
    }
}

formats::PcmSound decode_ogg(std::span<const std::uint8_t> bytes, std::string_view label) {
    MemoryStream stream{.bytes = bytes, .pos = 0};
    OggVorbis_File vf{};
    const ov_callbacks callbacks{
        .read_func = mem_read, .seek_func = mem_seek, .close_func = nullptr, .tell_func = mem_tell};
    if (const int rc = ov_open_callbacks(&stream, &vf, nullptr, 0, callbacks); rc != 0) {
        throw ContentError(std::format("{}: {}", label, vorbis_error(rc)));
    }
    struct Closer {
        OggVorbis_File* vf;
        ~Closer() { ov_clear(vf); }
    } closer{&vf};
    if (ov_streams(&vf) != 1) {
        throw ContentError(std::format("{}: {} logical streams; a sound has exactly one", label, ov_streams(&vf)));
    }
    const vorbis_info* info = ov_info(&vf, -1);
    if (info == nullptr || info->channels < 1 || info->channels > 2) {
        throw ContentError(
            std::format("{}: {} channels; a sound is mono or stereo", label, info == nullptr ? 0 : info->channels));
    }
    if (info->rate <= 0 || static_cast<std::uint64_t>(info->rate) > kMaxSoundRate) {
        throw ContentError(std::format("{}: {} Hz, allowed {}..{}", label, info->rate, kMinSoundRate, kMaxSoundRate));
    }
    formats::PcmSound out;
    out.sample_rate = static_cast<std::uint32_t>(info->rate);
    out.channels = static_cast<std::uint16_t>(info->channels);
    const std::uint64_t max_samples = std::uint64_t{kMaxSoundSeconds + 1} * out.sample_rate * out.channels;
    std::vector<char> buffer(16384);
    int section = 0;
    for (;;) {
        const long n =
            ov_read(&vf, buffer.data(), static_cast<int>(buffer.size()), 0, 2, 1,  // NOLINT(google-runtime-int)
                    &section);
        if (n == 0) {
            break;
        }
        if (n < 0) {
            throw ContentError(
                std::format("{}: {} after {} samples", label, vorbis_error(static_cast<int>(n)), out.samples.size()));
        }
        const std::size_t count = static_cast<std::size_t>(n) / 2;
        const std::size_t at = out.samples.size();
        out.samples.resize(at + count);
        std::memcpy(out.samples.data() + at, buffer.data(), count * 2);  // little endian, signed 16 bit
        if (out.samples.size() > max_samples) {
            throw ContentError(std::format("{}: longer than {} s", label, kMaxSoundSeconds));
        }
    }
    return out;
}

formats::PcmSound decode_cd_flac(std::span<const std::uint8_t> bytes, std::string_view label) {
    std::vector<std::uint8_t> pcm;
    try {
        pcm = decode_flac(bytes, std::uint64_t{kMaxSoundSeconds + 1} * kCdSampleRate);
    } catch (const std::exception& e) {
        throw ContentError(std::format("{}: {}", label, e.what()));
    }
    formats::PcmSound s;
    s.sample_rate = kCdSampleRate;
    s.channels = 2;
    s.samples.resize(pcm.size() / 2);
    for (std::size_t i = 0; i < s.samples.size(); ++i) {
        s.samples[i] = static_cast<std::int16_t>(static_cast<std::uint16_t>(pcm[i * 2] | (pcm[i * 2 + 1] << 8U)));
    }
    return s;
}

}  // namespace

std::optional<SoundFileKind> sound_file_kind(std::string_view path) noexcept {
    const std::string key = vfs_key(path);
    if (key.ends_with(".WAV")) {
        return SoundFileKind::wav;
    }
    if (key.ends_with(".OGG")) {
        return SoundFileKind::ogg;
    }
    if (key.ends_with(".FLAC")) {
        return SoundFileKind::flac;
    }
    return std::nullopt;
}

std::string_view to_string(SoundFileKind kind) noexcept {
    switch (kind) {
        case SoundFileKind::wav:
            return "WAV";
        case SoundFileKind::ogg:
            return "Ogg Vorbis";
        case SoundFileKind::flac:
            return "FLAC";
    }
    return "?";
}

formats::PcmSound decode_sound_file(std::span<const std::uint8_t> bytes, SoundFileKind kind, std::string_view label) {
    switch (kind) {
        case SoundFileKind::wav: {
            formats::PcmSound s = formats::read_wav(bytes, std::string(label));
            if (s.channels > 0 && s.samples.size() / s.channels > kMaxFrames) {
                throw ContentError(std::format("{}: longer than {} s", label, kMaxSoundSeconds));
            }
            return s;
        }
        case SoundFileKind::ogg:
            return decode_ogg(bytes, label);
        case SoundFileKind::flac:
            return decode_cd_flac(bytes, label);
    }
    throw ContentError(std::format("{}: unknown sound file kind", label));
}

std::optional<std::string> check_sound(const formats::PcmSound& s) {
    if (s.channels < 1 || s.channels > 2) {
        return std::format("{} channels, allowed 1 or 2", s.channels);
    }
    if (s.sample_rate < kMinSoundRate || s.sample_rate > kMaxSoundRate) {
        return std::format("{} Hz, allowed {}..{}", s.sample_rate, kMinSoundRate, kMaxSoundRate);
    }
    const std::size_t frames = s.samples.size() / s.channels;
    if (frames == 0) {
        return std::string{"no samples"};
    }
    if (frames / s.sample_rate > kMaxSoundSeconds) {
        return std::format("{} s long, at most {} s", frames / s.sample_rate, kMaxSoundSeconds);
    }
    return std::nullopt;
}

Loudness measure_loudness(const formats::PcmSound& sound) noexcept {
    if (sound.samples.empty()) {
        return {};
    }
    double sum = 0.0;
    int peak = 0;
    for (const std::int16_t v : sound.samples) {
        sum += static_cast<double>(v) * v;
        peak = std::max(peak, std::abs(static_cast<int>(v)));
    }
    constexpr double kFull = 32768.0;
    return {.rms = std::sqrt(sum / static_cast<double>(sound.samples.size())) / kFull,
            .peak = static_cast<double>(peak) / kFull};
}

double normalise_loudness(formats::PcmSound& sound, double target_rms) noexcept {
    const Loudness l = measure_loudness(sound);
    if (l.rms <= 0.0 || l.peak <= 0.0 || !(target_rms > 0.0) || !(target_rms <= 1.0)) {
        return 1.0;
    }
    const double gain = std::min({target_rms / l.rms, kMaxNormaliseGain, kNormalisePeak / l.peak});
    if (std::abs(gain - 1.0) < 0.01) {
        return 1.0;
    }
    for (std::int16_t& v : sound.samples) {
        const double scaled = std::round(static_cast<double>(v) * gain);
        v = static_cast<std::int16_t>(std::clamp(scaled, -32768.0, 32767.0));
    }
    return gain;
}

formats::PcmSound to_cd_format(const formats::PcmSound& sound) {
    formats::PcmSound out;
    out.sample_rate = kCdSampleRate;
    out.channels = 2;
    if (sound.channels == 0 || sound.sample_rate == 0 || sound.samples.empty()) {
        return out;
    }
    const std::size_t frames = sound.samples.size() / sound.channels;
    const auto frame = [&](std::size_t i, int ch) -> double {
        return sound.samples[i * sound.channels + (sound.channels == 2 ? static_cast<std::size_t>(ch) : 0)];
    };
    if (sound.sample_rate == kCdSampleRate) {
        out.samples.resize(frames * 2);
        for (std::size_t i = 0; i < frames; ++i) {
            out.samples[2 * i] = static_cast<std::int16_t>(frame(i, 0));
            out.samples[2 * i + 1] = static_cast<std::int16_t>(frame(i, 1));
        }
        return out;
    }
    const auto out_frames =
        static_cast<std::size_t>(static_cast<std::uint64_t>(frames) * kCdSampleRate / sound.sample_rate);
    out.samples.resize(out_frames * 2);
    const double step = static_cast<double>(sound.sample_rate) / kCdSampleRate;
    for (std::size_t o = 0; o < out_frames; ++o) {
        const double pos = static_cast<double>(o) * step;
        const auto i = static_cast<std::size_t>(pos);
        const double t = pos - static_cast<double>(i);
        const std::size_t j = std::min(i + 1, frames - 1);
        for (int ch = 0; ch < 2; ++ch) {
            const double v = frame(i, ch) * (1.0 - t) + frame(j, ch) * t;
            out.samples[2 * o + static_cast<std::size_t>(ch)] =
                static_cast<std::int16_t>(std::clamp(std::round(v), -32768.0, 32767.0));
        }
    }
    return out;
}

}  // namespace oa4::content
