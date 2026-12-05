#pragma once
// Lossless CD-audio conversion (ADR 0004): raw CD PCM (16-bit little-endian, stereo, 44.1 kHz) <-> FLAC, in memory.

#include <cstdint>
#include <span>
#include <vector>

namespace oa4::content {

inline constexpr std::uint32_t kCdSampleRate = 44100;

// Encodes PCM (size must be a multiple of 4 bytes) into a FLAC stream. `level` 0..8 (libFLAC compression level).
// Throws ContentError with the libFLAC state on failure.
[[nodiscard]] std::vector<std::uint8_t> encode_flac(std::span<const std::uint8_t> pcm, std::uint32_t level = 8);

// Decodes a FLAC stream back to PCM. Throws ContentError unless it is 16-bit stereo 44.1 kHz and decodes cleanly
// (libFLAC checks the frame CRCs and the MD5 of the whole stream). `max_frames` caps the decoded length (stereo
// sample frames): a few bytes of FLAC can describe minutes of silence, so untrusted input (mod sounds) passes a cap
// and decoding stops as soon as it is exceeded.
[[nodiscard]] std::vector<std::uint8_t> decode_flac(std::span<const std::uint8_t> flac,
                                                    std::uint64_t max_frames = UINT64_MAX);

}  // namespace oa4::content
