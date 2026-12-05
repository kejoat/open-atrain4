#pragma once
// MUX videos of the CD editions (docs/spec/formats/mux-video.md): header, block table, chunks, the frame codec and the
// 8-bit audio. read_mux() checks the container (header, every block and chunk boundary); MuxDecoder plays the frames
// in order with bounds checks on every read and write, so a damaged or hostile file throws FormatError (file, frame,
// offset, values) instead of touching memory outside its buffers.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/formats/voc.hpp"  // PcmSound

namespace oa4::formats {

inline constexpr std::uint32_t kMuxSignature = 0x0000AA07;

struct MuxHeader {
    std::uint16_t header_size = 0;    // header + block table = offset of the first block
    std::uint16_t block_entries = 0;  // block table entries including the final 0xFFFFFFFF
    std::uint32_t user_id = 0;        // 1 = 640x480 "Video On Line" desktop video
    std::uint16_t timer = 0;          // PIT divisor: 1,193,180 / (12 * timer) frames per second
    std::uint16_t audio_rate = 0;     // Hz, 0 = no audio
    std::uint16_t audio_max_chunk = 0;
    std::uint32_t stream_buffer = 0;  // the player's streaming buffer size
    std::uint16_t width = 0;
    std::uint16_t height = 0;

    // Duration of one frame in microseconds (83,323 for timer 8285 = 12 frames/s).
    [[nodiscard]] std::int64_t frame_us() const noexcept;
};

// Chunk types (spec "Chunks").
namespace mux_chunk {
inline constexpr std::uint8_t stop = 0x01;
inline constexpr std::uint8_t ring_wrap = 0x03;
inline constexpr std::uint8_t end = 0x04;
inline constexpr std::uint8_t frame_number = 0x05;
inline constexpr std::uint8_t audio = 0x06;
inline constexpr std::uint8_t audio_first = 0x07;
inline constexpr std::uint8_t frame_alt = 0x64;
inline constexpr std::uint8_t palette_alt = 0x65;
inline constexpr std::uint8_t frame = 0x6F;
inline constexpr std::uint8_t palette = 0x70;
}  // namespace mux_chunk

struct MuxChunk {
    std::uint8_t type = 0;
    std::uint8_t param = 0;
    std::uint32_t offset = 0;  // of the payload in the file
    std::uint32_t size = 0;    // payload bytes
    std::uint32_t block = 0;   // block table index
};

struct MuxFile {
    std::string name;
    MuxHeader header;
    std::vector<std::uint8_t> bytes;  // the whole file
    std::vector<MuxChunk> chunks;     // in file order, up to (without) the end chunk
    std::size_t frame_count = 0;      // video frame chunks

    [[nodiscard]] std::span<const std::uint8_t> payload(const MuxChunk& chunk) const noexcept {
        return std::span(bytes).subspan(chunk.offset, chunk.size);
    }
};

// Parses and checks a whole MUX file. Throws FormatError naming `name`, the offset and the values found.
[[nodiscard]] MuxFile read_mux(std::vector<std::uint8_t> bytes, std::string name);
[[nodiscard]] MuxFile read_mux(const ByteSource& source);

// All audio chunks in file order as 16-bit mono PCM at the header's rate; empty when the rate is 0.
[[nodiscard]] PcmSound mux_audio(const MuxFile& file);

// A palette chunk (768 bytes of 8-bit RGB) as the player shows it: each value >> 2 to the 6-bit DAC, then widened.
// `what` names the chunk in errors (wrong size).
[[nodiscard]] Palette mux_palette(std::span<const std::uint8_t> bytes, const std::string& what);

// Applies one frame record (the payload of a frame chunk) to `screen`, which holds the previous picture
// (width * height palette indices). `scratch` is reused for unpacking. `what` names the frame in errors.
void apply_mux_frame(std::span<const std::uint8_t> record, std::span<std::uint8_t> screen,
                     std::vector<std::uint8_t>& scratch, const std::string& what);

// Plays the frames of a file in order: palettes, then the next frame applied to the picture.
class MuxDecoder {
public:
    // Keeps a reference: `file` must outlive the decoder. The picture starts black (index 0), the palette black.
    explicit MuxDecoder(const MuxFile& file);

    // Applies the chunks up to and including the next video frame. False (nothing changed) after the last frame.
    bool next_frame();
    // Index of the frame shown by pixels(); -1 before the first next_frame().
    [[nodiscard]] int frame() const noexcept { return frame_; }
    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept { return screen_; }
    [[nodiscard]] const Palette& palette() const noexcept { return palette_; }
    [[nodiscard]] const MuxFile& file() const noexcept { return file_; }

private:
    const MuxFile& file_;
    std::vector<std::uint8_t> screen_;
    std::vector<std::uint8_t> scratch_;
    Palette palette_{};
    std::size_t next_chunk_ = 0;
    int frame_ = -1;
};

}  // namespace oa4::formats
