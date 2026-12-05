#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "oa4/formats/voc.hpp"

namespace oa4::formats {

// RIFF/WAVE, 16-bit signed PCM, little endian.
[[nodiscard]] std::vector<std::uint8_t> encode_wav(const PcmSound& sound);
void write_wav(const std::filesystem::path& path, const PcmSound& sound);

// Reads RIFF/WAVE with uncompressed PCM (format 1, or WAVE_FORMAT_EXTENSIBLE with the PCM sub-format), 8-bit unsigned
// or 16-bit signed, 1 or 2 channels; 8-bit samples are widened to 16 bit. Throws FormatError naming `what`, the chunk
// and the values for anything else (other formats, truncated chunks, no data).
[[nodiscard]] PcmSound read_wav(std::span<const std::uint8_t> bytes, const std::string& what);

}  // namespace oa4::formats
