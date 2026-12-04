#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include "oa4/formats/voc.hpp"

namespace oa4::formats {

// RIFF/WAVE, 16-bit signed PCM, little endian.
[[nodiscard]] std::vector<std::uint8_t> encode_wav(const PcmSound& sound);
void write_wav(const std::filesystem::path& path, const PcmSound& sound);

}  // namespace oa4::formats
