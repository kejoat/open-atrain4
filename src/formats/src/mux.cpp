#include "oa4/formats/mux.hpp"

#include <algorithm>
#include <cstring>
#include <utility>

#include "bytes.hpp"
#include "detail.hpp"
#include "oa4/core/log.hpp"

namespace oa4::formats {

namespace {

constexpr std::size_t kHeaderBytes = 0x20;
constexpr std::size_t kChunkHeader = 6;
constexpr std::size_t kFrameRecord = 13;
constexpr std::uint32_t kTableEnd = 0xFFFFFFFF;
constexpr std::uint32_t kOffsetMask = 0x3FFFFFFF;  // bits 30..31 are block flags
constexpr std::uint16_t kMaxSide = 2048;
constexpr std::uint64_t kMaxFileBytes = 64ULL << 20U;  // the largest CD file has 5.7 MB
constexpr std::int64_t kPitHz = 1'193'180;

[[nodiscard]] std::uint32_t le32(std::span<const std::uint8_t> b, std::size_t at) noexcept {
    return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8U) |
           (static_cast<std::uint32_t>(b[at + 2]) << 16U) | (static_cast<std::uint32_t>(b[at + 3]) << 24U);
}

[[nodiscard]] bool is_frame(std::uint8_t type) noexcept {
    return type == mux_chunk::frame || type == mux_chunk::frame_alt;
}
[[nodiscard]] bool is_palette(std::uint8_t type) noexcept {
    return type == mux_chunk::palette || type == mux_chunk::palette_alt;
}
[[nodiscard]] bool is_audio(std::uint8_t type) noexcept {
    return type == mux_chunk::audio || type == mux_chunk::audio_first;
}

// Bytes of a packed stream; every read is checked.
class ByteReader {
public:
    ByteReader(std::span<const std::uint8_t> data, const std::string& what, const char* stream)
        : data_(data), what_(what), stream_(stream) {}

    [[nodiscard]] std::uint8_t byte() {
        need(1);
        return data_[pos_++];
    }
    [[nodiscard]] std::uint32_t word() {
        need(4);
        const std::uint32_t w = le32(data_, pos_);
        pos_ += 4;
        return w;
    }
    [[nodiscard]] std::span<const std::uint8_t> take(std::size_t n) {
        need(n);
        const auto s = data_.subspan(pos_, n);
        pos_ += n;
        return s;
    }
    [[nodiscard]] std::size_t pos() const noexcept { return pos_; }
    [[noreturn]] void fail_at(const char* problem, std::uint64_t value) const {
        detail::fail(what_, ": ", problem, " (", value, ") at byte ", pos_, " of the ", stream_);
    }

private:
    void need(std::size_t n) const {
        if (n > data_.size() - pos_) {
            detail::fail(what_, ": the ", stream_, " ends after ", data_.size(), " bytes but ", n,
                         " more are needed at byte ", pos_);
        }
    }

    std::span<const std::uint8_t> data_;
    const std::string& what_;
    const char* stream_;
    std::size_t pos_ = 0;
};

// High nibble of a fresh byte, then the low nibble of the same byte (spec "run length").
class Nibbles {
public:
    [[nodiscard]] unsigned next(ByteReader& in) {
        if (second_) {
            second_ = false;
            return hold_ & 0x0FU;
        }
        hold_ = in.byte();
        second_ = true;
        return static_cast<unsigned>(hold_ >> 4U);
    }

private:
    std::uint8_t hold_ = 0;
    bool second_ = false;
};

// Copies `count` bytes from `distance` back (overlapping), clipped at the end of `out` (the original writes into its
// buffer's slack there; those bytes are never used).
void copy_back(std::span<std::uint8_t> out, std::size_t& o, std::size_t distance, std::size_t count, ByteReader& in) {
    if (distance == 0 || distance > o) {
        in.fail_at("back reference before the start of the output", distance);
    }
    for (std::size_t i = 0; i < count && o < out.size(); ++i, ++o) {
        out[o] = out[o - distance];
    }
}

// Flag 0x04: control + pixel streams packed together; flag words end at their lowest set bit (spec "LZ scheme").
void unpack_lz(std::span<const std::uint8_t> src, std::span<std::uint8_t> out, const std::string& what) {
    ByteReader in(src, what, "packed frame data");
    Nibbles nib;
    std::uint32_t word = 0;
    const auto flag = [&] {
        for (;;) {
            if (word == 0) {
                word = in.word();
            }
            const bool bit = (word & 0x80000000U) != 0;
            word <<= 1U;
            if (word != 0) {
                return bit;
            }
            // The bit just shifted out was the word's end marker: next word.
        }
    };
    std::size_t o = 0;
    while (o < out.size()) {
        if (flag()) {
            const std::size_t n = std::size_t{nib.next(in)} + 1;
            const auto lit = in.take(n);
            const std::size_t keep = std::min(n, out.size() - o);
            std::memcpy(out.data() + o, lit.data(), keep);
            o += keep;
        } else {
            const std::size_t distance = in.byte();
            const std::size_t n = std::size_t{nib.next(in)} + 2;
            copy_back(out, o, distance, n, in);
        }
    }
}

// Flag 0x01: only the pixel stream, bytes < 128 literal, others a back reference (spec "7-bit scheme"). Returns the
// packed bytes used; the control stream follows them.
std::size_t unpack_7bit(std::span<const std::uint8_t> src, std::span<std::uint8_t> out, const std::string& what) {
    ByteReader in(src, what, "packed pixel stream");
    Nibbles nib;
    std::size_t o = 0;
    while (o < out.size()) {
        const std::uint8_t b = in.byte();
        if (b < 0x80U) {
            out[o++] = b;
        } else {
            const std::size_t n = std::size_t{nib.next(in)} + 2;
            copy_back(out, o, 0x100U - b, n, in);
        }
    }
    return in.pos();
}

// The control stream: 32-bit words read on demand (all 32 bits, most significant first) mixed with plain bytes.
class ControlReader {
public:
    ControlReader(std::span<const std::uint8_t> data, const std::string& what) : in_(data, what, "control stream") {}

    [[nodiscard]] bool bit() {
        if (left_ == 0) {
            word_ = in_.word();
            left_ = 32;
        }
        --left_;
        const bool b = (word_ & 0x80000000U) != 0;
        word_ <<= 1U;
        return b;
    }
    [[nodiscard]] std::uint8_t byte() { return in_.byte(); }
    // Nibble n != 0: n + 4 pixels; 0: next byte + 20.
    [[nodiscard]] std::size_t run_length() {
        const unsigned n = nib_.next(in_);
        return n != 0 ? std::size_t{n} + 4 : std::size_t{in_.byte()} + 20;
    }

private:
    ByteReader in_;
    Nibbles nib_;
    std::uint32_t word_ = 0;
    int left_ = 0;
};

void decode_codes(std::span<const std::uint8_t> control, std::span<const std::uint8_t> pixels, bool delta,
                  std::size_t start, std::span<std::uint8_t> screen, const std::string& what) {
    ControlReader cr(control, what);
    std::size_t pp = 0;
    std::size_t o = start;
    const auto fill = [&](std::uint8_t v, std::size_t n) {
        if (n > screen.size() - o) {
            detail::fail(what, ": writing ", n, " pixels at ", o, " runs past the ", screen.size(),
                         "-pixel frame (pixel stream byte ", pp, " of ", pixels.size(), ")");
        }
        std::memset(screen.data() + o, v, n);
        o += n;
    };
    while (pp < pixels.size()) {
        if (!cr.bit()) {
            fill(pixels[pp++], 1);
            continue;
        }
        if (delta) {
            if (!cr.bit()) {
                const std::uint8_t v = pixels[pp++];
                fill(v, cr.run_length());
            } else if (!cr.bit()) {
                fill(pixels[pp++], 2);
            } else if (!cr.bit()) {
                fill(pixels[pp++], 3);
            } else if (!cr.bit()) {
                fill(pixels[pp++], 4);
            } else {
                const std::size_t skip = cr.byte();
                if (skip > screen.size() - o) {
                    detail::fail(what, ": skipping ", skip, " pixels at ", o, " runs past the ", screen.size(),
                                 "-pixel frame");
                }
                o += skip;
            }
        } else {
            const std::uint8_t v = pixels[pp++];
            if (!cr.bit()) {
                fill(v, cr.run_length());
            } else if (!cr.bit()) {
                fill(v, 2);
            } else if (!cr.bit()) {
                fill(v, 3);
            } else {
                fill(v, 4);
            }
        }
    }
}

[[nodiscard]] MuxHeader parse_header(std::span<const std::uint8_t> b, const std::string& name) {
    if (b.size() < kHeaderBytes) {
        detail::fail(name, ": ", b.size(), " bytes is too short for a MUX header (", kHeaderBytes, ")");
    }
    if (const std::uint32_t sig = le32(b, 0); sig != kMuxSignature) {
        detail::fail(name, ": signature ", detail::hex(sig), " at offset 0 is not a MUX video (expected ",
                     detail::hex(kMuxSignature), ")");
    }
    MuxHeader h;
    h.header_size = detail::le16(b, 0x04);
    h.block_entries = detail::le16(b, 0x06);
    h.user_id = le32(b, 0x08);
    h.timer = detail::le16(b, 0x0C);
    h.audio_rate = detail::le16(b, 0x0E);
    h.audio_max_chunk = detail::le16(b, 0x14);
    h.stream_buffer = le32(b, 0x16);
    h.width = detail::le16(b, 0x1C);
    h.height = detail::le16(b, 0x1E);
    if (h.width == 0 || h.height == 0 || h.width > kMaxSide || h.height > kMaxSide) {
        detail::fail(name, ": frame size ", h.width, "x", h.height, " at offset 0x1c is not valid (1..", kMaxSide, ")");
    }
    if (h.timer == 0) {
        detail::fail(name, ": timer 0 at offset 0xc gives no frame rate");
    }
    if (h.block_entries == 0 || h.header_size < kHeaderBytes + 4U * h.block_entries || h.header_size > b.size()) {
        detail::fail(name, ": header size ", h.header_size, " (offset 0x4) does not hold ", h.block_entries,
                     " block entries in a ", b.size(), "-byte file");
    }
    return h;
}

}  // namespace

std::int64_t MuxHeader::frame_us() const noexcept {
    return std::int64_t{12} * timer * 1'000'000 / kPitHz;
}

MuxFile read_mux(std::vector<std::uint8_t> bytes, std::string name) {
    OA4_LOG_SCOPE("read_mux", "file={} size={}", name, bytes.size());
    MuxFile f;
    f.name = std::move(name);
    f.bytes = std::move(bytes);
    const std::span<const std::uint8_t> b(f.bytes);
    f.header = parse_header(b, f.name);
    const MuxHeader& h = f.header;

    // Block offsets up to the 0xFFFFFFFF entry; each block ends where the next starts.
    std::vector<std::uint32_t> starts;
    for (std::size_t i = 0; i < h.block_entries; ++i) {
        const std::uint32_t e = le32(b, kHeaderBytes + 4 * i);
        if (e == kTableEnd) {
            break;
        }
        const std::uint32_t off = e & kOffsetMask;
        if (off < h.header_size || off > b.size() || (!starts.empty() && off < starts.back())) {
            detail::fail(f.name, ": block ", i, " offset ", detail::hex(off), " (table entry ", detail::hex(e),
                         ") is outside ", detail::hex(h.header_size), "..", detail::hex(b.size()),
                         " or before the previous block");
        }
        starts.push_back(off);
    }
    bool ended = false;
    for (std::size_t i = 0; i < starts.size() && !ended; ++i) {
        const std::size_t end = i + 1 < starts.size() ? starts[i + 1] : b.size();
        std::size_t pos = starts[i];
        while (pos < end && !ended) {
            if (end - pos < kChunkHeader) {
                detail::fail(f.name, ": block ", i, " has ", end - pos, " bytes left at offset ", detail::hex(pos),
                             ", too few for a chunk header");
            }
            const std::uint32_t size = le32(b, pos + 2);
            if (size > end - pos - kChunkHeader) {
                detail::fail(f.name, ": chunk type ", detail::hex(b[pos]), " at offset ", detail::hex(pos), " needs ",
                             size, " bytes but block ", i, " has ", end - pos - kChunkHeader, " left");
            }
            const MuxChunk c{.type = b[pos],
                             .param = b[pos + 1],
                             .offset = static_cast<std::uint32_t>(pos + kChunkHeader),
                             .size = size,
                             .block = static_cast<std::uint32_t>(i)};
            if (c.type == mux_chunk::end || c.type == mux_chunk::stop) {
                ended = true;
                break;
            }
            if (is_frame(c.type)) {
                if (c.size < kFrameRecord) {
                    detail::fail(f.name, ": frame chunk at offset ", detail::hex(pos), " has ", c.size,
                                 " bytes, a frame record needs ", kFrameRecord);
                }
                ++f.frame_count;
            } else if (is_palette(c.type) && c.size != Palette::kBytes) {
                detail::fail(f.name, ": palette chunk at offset ", detail::hex(pos), " has ", c.size,
                             " bytes, expected ", Palette::kBytes);
            } else if (!is_audio(c.type) && c.type != mux_chunk::frame_number) {
                OA4_LOG_DEBUG("formats", "{}: chunk type {:#x} at offset {:#x} ignored", f.name, c.type, pos);
            }
            f.chunks.push_back(c);
            pos += kChunkHeader + size;
        }
    }
    OA4_LOG_DEBUG("formats", "{}: MUX {}x{}, {} frames, {} chunks, audio {} Hz", f.name, h.width, h.height,
                  f.frame_count, f.chunks.size(), h.audio_rate);
    return f;
}

MuxFile read_mux(const ByteSource& source) {
    if (source.size() > kMaxFileBytes) {
        detail::fail(source.name(), ": ", source.size(), " bytes is larger than any MUX video (limit ", kMaxFileBytes,
                     ")");
    }
    return read_mux(source.read_vector(0, static_cast<std::size_t>(source.size())), source.name());
}

PcmSound mux_audio(const MuxFile& file) {
    PcmSound s;
    if (file.header.audio_rate == 0) {
        return s;
    }
    s.sample_rate = file.header.audio_rate;
    s.channels = 1;
    std::size_t total = 0;
    for (const MuxChunk& c : file.chunks) {
        total += is_audio(c.type) ? c.size : 0;
    }
    s.samples.reserve(total);
    for (const MuxChunk& c : file.chunks) {
        if (is_audio(c.type)) {
            for (const std::uint8_t v : file.payload(c)) {
                s.samples.push_back(static_cast<std::int16_t>((static_cast<int>(v) - 128) * 256));
            }
        }
    }
    return s;
}

Palette mux_palette(std::span<const std::uint8_t> bytes, const std::string& what) {
    if (bytes.size() != Palette::kBytes) {
        detail::fail(what, ": palette has ", bytes.size(), " bytes, expected ", Palette::kBytes);
    }
    Palette p;
    for (std::size_t i = 0; i < Palette::kColors; ++i) {
        p.colors[i] = {expand_6bit(static_cast<std::uint8_t>(bytes[3 * i] >> 2U)),
                       expand_6bit(static_cast<std::uint8_t>(bytes[3 * i + 1] >> 2U)),
                       expand_6bit(static_cast<std::uint8_t>(bytes[3 * i + 2] >> 2U))};
    }
    return p;
}

void apply_mux_frame(std::span<const std::uint8_t> record, std::span<std::uint8_t> screen,
                     std::vector<std::uint8_t>& scratch, const std::string& what) {
    if (record.size() < kFrameRecord) {
        detail::fail(what, ": frame record has ", record.size(), " bytes, needs ", kFrameRecord);
    }
    const std::uint8_t flags = record[0];
    const std::uint32_t start = le32(record, 1);
    const std::uint32_t control_size = le32(record, 5);
    const std::uint32_t pixel_size = le32(record, 9);
    if ((flags & 0x08U) != 0) {
        return;  // the player skips such frames
    }
    if (start > screen.size()) {
        detail::fail(what, ": start offset ", start, " is outside the ", screen.size(), "-pixel frame");
    }
    const std::span<const std::uint8_t> data = record.subspan(kFrameRecord);
    const std::uint64_t total = std::uint64_t{control_size} + pixel_size;
    std::span<const std::uint8_t> control;
    std::span<const std::uint8_t> pixels;
    if ((flags & 0x01U) != 0) {
        if (pixel_size > screen.size()) {
            detail::fail(what, ": packed pixel stream of ", pixel_size, " bytes is larger than the frame");
        }
        scratch.resize(pixel_size);
        const std::size_t used = unpack_7bit(data, scratch, what);
        control = data.subspan(used);
        pixels = scratch;
    } else if ((flags & 0x04U) != 0) {
        // Real frames unpack to at most 0.6 x the frame size; this only stops absurd allocations.
        if (total > 2ULL * screen.size() + 4096) {
            detail::fail(what, ": packed streams of ", control_size, " + ", pixel_size, " bytes are too large for a ",
                         screen.size(), "-pixel frame");
        }
        scratch.resize(static_cast<std::size_t>(total));
        unpack_lz(data, scratch, what);
        control = std::span<const std::uint8_t>(scratch).first(control_size);
        pixels = std::span<const std::uint8_t>(scratch).subspan(control_size);
    } else {
        if (total > data.size()) {
            detail::fail(what, ": control + pixel stream of ", control_size, " + ", pixel_size, " bytes, but the ",
                         "record holds ", data.size());
        }
        control = data.first(control_size);
        pixels = data.subspan(control_size, pixel_size);
    }
    decode_codes(control, pixels, (flags & 0x02U) != 0, start, screen, what);
}

MuxDecoder::MuxDecoder(const MuxFile& file)
    : file_(file), screen_(std::size_t{file.header.width} * file.header.height, 0) {}

bool MuxDecoder::next_frame() {
    while (next_chunk_ < file_.chunks.size()) {
        const MuxChunk& c = file_.chunks[next_chunk_++];
        if (is_palette(c.type)) {
            palette_ = mux_palette(file_.payload(c), file_.name);
        } else if (is_frame(c.type)) {
            const std::string what =
                file_.name + " frame " + std::to_string(frame_ + 1) + " (offset " + detail::hex(c.offset) + ")";
            apply_mux_frame(file_.payload(c), screen_, scratch_, what);
            ++frame_;
            return true;
        }
    }
    return false;
}

}  // namespace oa4::formats
