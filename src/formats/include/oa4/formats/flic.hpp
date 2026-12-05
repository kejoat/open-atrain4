#pragma once
// Autodesk FLIC animations: FLI (magic 0xAF11) and FLC (0xAF12), 8 bits per pixel. The game's news animations
// RE_<nnn>.FLC use the chunks COLOR_256, BYTE_RUN, COPY, DELTA_FLC and PSTAMP (docs/spec/formats/flic.md).
//
// read_flic checks the structure (header, frame records, chunk boundaries) and keeps the bytes; FlicDecoder applies
// frames to an indexed canvas and a 6-bit palette. Every read is bounds-checked; malformed data throws FormatError
// with the file, frame, chunk offset and the values found. Pixels outside the canvas are dropped, never written.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "oa4/formats/byte_source.hpp"

namespace oa4::formats {

namespace flic_chunk {
inline constexpr std::uint16_t color_256 = 4;   // palette packets, 8-bit values
inline constexpr std::uint16_t delta_flc = 7;   // word-oriented delta (FLC "SS2")
inline constexpr std::uint16_t color_64 = 11;   // palette packets, 6-bit values
inline constexpr std::uint16_t delta_fli = 12;  // byte-oriented delta (FLI "LC")
inline constexpr std::uint16_t black = 13;      // whole frame colour 0
inline constexpr std::uint16_t byte_run = 15;   // run-length full frame ("BRUN")
inline constexpr std::uint16_t copy = 16;       // uncompressed full frame
inline constexpr std::uint16_t pstamp = 18;     // postage-stamp preview (ignored)
}  // namespace flic_chunk

struct FlicChunk {
    std::uint16_t type = 0;
    std::size_t offset = 0;  // payload start in Flic::data (after the 6-byte chunk header)
    std::size_t size = 0;    // payload bytes
};

struct FlicFrame {
    std::size_t offset = 0;   // of the 16-byte frame header in Flic::data
    std::uint16_t magic = 0;  // 0xF1FA; other records (e.g. a 0xF100 prefix) carry no chunks
    std::vector<FlicChunk> chunks;
};

struct Flic {
    static constexpr std::size_t kHeaderSize = 128;
    static constexpr std::uint16_t kMagicFli = 0xAF11;
    static constexpr std::uint16_t kMagicFlc = 0xAF12;
    static constexpr std::uint16_t kFrameMagic = 0xF1FA;
    static constexpr std::uint32_t kMaxSide = 4096;

    std::string name;
    std::uint16_t magic = 0;
    std::uint16_t frame_count = 0;  // header: frames of one pass (the ring frame after them is not counted)
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::uint16_t depth = 0;         // 8 (FLI files may store 0)
    std::uint32_t speed = 0;         // FLC: ms per frame, FLI: 1/70 s per frame; 0 = unspecified
    std::uint32_t first_frame = 0;   // file offset of the first frame record (FLC oframe1, FLI 128)
    std::vector<FlicFrame> frames;   // every frame record in file order, including the ring frame
    std::vector<std::uint8_t> data;  // the whole file

    [[nodiscard]] bool is_flc() const noexcept { return magic == kMagicFlc; }
};

// Throws FormatError when the header, a frame record or a chunk header is malformed or runs past the end.
[[nodiscard]] Flic read_flic(std::vector<std::uint8_t> bytes, std::string name);
[[nodiscard]] Flic read_flic(const ByteSource& source);

// Which chunks a decoder applies.
enum class FlicChunkSet : std::uint8_t {
    all,      // the standard player: every chunk type above (PSTAMP and unknown types are skipped)
    artdink,  // the original's news player (2767:001e): only the palette chunks (4, 11) and BYTE_RUN (15). Both
              // palette types are taken as 8-bit values, a BYTE_RUN line ends after its packet count byte, and every
              // other chunk (COPY, DELTA_FLC, DELTA_FLI, BLACK) is ignored
};

class FlicDecoder {
public:
    struct Changes {
        bool pixels = false;
        bool palette = false;
    };

    explicit FlicDecoder(const Flic& flic, FlicChunkSet set = FlicChunkSet::all);

    // Applies the frame record `index` (0-based, file order) on top of the current state. Throws FormatError when a
    // chunk's data is malformed (the state then holds whatever was applied before the error).
    Changes apply(std::size_t index);

    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept { return pixels_; }
    // 256 entries as 6-bit VGA DAC values (r, g, b), 0..63.
    [[nodiscard]] const std::array<std::uint8_t, 768>& dac() const noexcept { return dac_; }

private:
    void palette(const FlicChunk& c, bool six_bit);
    void byte_run(const FlicChunk& c);
    void delta_flc(const FlicChunk& c);
    void delta_fli(const FlicChunk& c);
    void copy(const FlicChunk& c);

    const Flic& flic_;
    FlicChunkSet set_;
    std::uint32_t width_;
    std::uint32_t height_;
    std::vector<std::uint8_t> pixels_;
    std::array<std::uint8_t, 768> dac_{};
    std::vector<std::uint8_t> line_;  // artdink BYTE_RUN line buffer
    std::size_t current_frame_ = 0;   // for error messages
};

}  // namespace oa4::formats
