#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "oa4/formats/byte_source.hpp"

namespace oa4::formats {

struct PcmSound {
    std::uint32_t sample_rate = 0;  // Hz
    std::uint16_t channels = 1;
    std::vector<std::int16_t> samples;  // interleaved if channels > 1
};

struct VocBlock {
    std::uint8_t type = 0;
    std::uint64_t offset = 0;  // of the block's type byte
    std::uint32_t size = 0;    // payload bytes (without the 4-byte block header)
};

// Creative Voice File decoded to 16-bit PCM. Supported codecs: 8-bit unsigned PCM (block 1, 9) and 16-bit signed
// PCM (block 9). Repeat blocks are unrolled; an infinite repeat plays once. All sound blocks must share one sample
// rate (the speech files do); a change throws FormatError.
struct Voc {
    std::uint16_t version = 0;  // major in the high byte (0x010A = 1.10)
    std::vector<VocBlock> blocks;
    std::string text;  // concatenated text blocks (type 5)
    PcmSound sound;
};

[[nodiscard]] Voc read_voc(const ByteSource& source);

}  // namespace oa4::formats
