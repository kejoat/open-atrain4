#pragma once
// Sound files of mods (design docs/design/mod-api.md section 7; player docs docs/modding/assets.md): WAV (PCM), Ogg
// Vorbis and FLAC decoded to 16-bit PCM, the checks every mod sound passes, loudness normalisation and the conversion
// to the CD format of the music channel. Pure functions on bytes: the game decodes music on a worker thread with them.
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "oa4/formats/voc.hpp"

namespace oa4::content {

// Longest mod sound or music track; decoding stops beyond it (a few bytes of FLAC or Vorbis can describe hours).
inline constexpr std::uint32_t kMaxSoundSeconds = 600;
inline constexpr std::uint32_t kMinSoundRate = 4000;
inline constexpr std::uint32_t kMaxSoundRate = 48000;

enum class SoundFileKind : std::uint8_t { wav, ogg, flac };

// By extension (".wav", ".ogg", ".flac", any case); nullopt for anything else.
[[nodiscard]] std::optional<SoundFileKind> sound_file_kind(std::string_view path) noexcept;
[[nodiscard]] std::string_view to_string(SoundFileKind kind) noexcept;

// Decodes `bytes` (`label` names the file in errors). WAV: PCM 8/16 bit, 1-2 channels; Ogg Vorbis: 1-2 channels;
// FLAC: CD format (16-bit stereo 44.1 kHz). Throws ContentError or formats::FormatError with the values for anything
// else, a broken stream, or more than kMaxSoundSeconds (+1 s) of audio.
[[nodiscard]] formats::PcmSound decode_sound_file(std::span<const std::uint8_t> bytes, SoundFileKind kind,
                                                  std::string_view label);

// The rules of a decoded mod sound: kMinSoundRate..kMaxSoundRate Hz, 1-2 channels, at least one sample frame, at most
// kMaxSoundSeconds. A reason with the values, nullopt when it passes.
[[nodiscard]] std::optional<std::string> check_sound(const formats::PcmSound& sound);

// Loudness of the samples, full scale = 1.0.
struct Loudness {
    double rms = 0.0;
    double peak = 0.0;
};
[[nodiscard]] Loudness measure_loudness(const formats::PcmSound& sound) noexcept;

// Target of mod music and of clips whose original is missing: -16 dBFS RMS (a typical CD-audio level).
inline constexpr double kDefaultTargetRms = 0.158;
// Normalisation never boosts by more than this (+12 dB: quiet noise stays quiet) ...
inline constexpr double kMaxNormaliseGain = 4.0;
// ... and never pushes a peak above -1 dBFS (no clipping).
inline constexpr double kNormalisePeak = 0.891;

// Scales `sound` towards `target_rms` within kMaxNormaliseGain and kNormalisePeak. Returns the gain applied (1.0 for
// silence or an invalid target).
double normalise_loudness(formats::PcmSound& sound, double target_rms) noexcept;

// The music channel's format: 44.1 kHz stereo (mono is doubled, other rates are resampled linearly).
[[nodiscard]] formats::PcmSound to_cd_format(const formats::PcmSound& sound);

}  // namespace oa4::content
