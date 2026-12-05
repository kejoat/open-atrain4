#include "oa4/formats/flic.hpp"

#include <algorithm>
#include <format>

#include "bytes.hpp"
#include "detail.hpp"
#include "oa4/core/log.hpp"

namespace oa4::formats {

namespace {

constexpr std::size_t kFrameHeader = 16;
constexpr std::size_t kChunkHeader = 6;
constexpr std::uint16_t kPrefixMagic = 0xF100;

std::uint32_t le32(std::span<const std::uint8_t> b, std::size_t at) noexcept {
    return static_cast<std::uint32_t>(detail::le16(b, at)) |
           (static_cast<std::uint32_t>(detail::le16(b, at + 2)) << 16U);
}

// Bounds-checked reads inside one chunk payload; errors name the file, frame, chunk type and offset.
class ChunkReader {
public:
    ChunkReader(const Flic& flic, const FlicChunk& chunk, std::size_t frame)
        : flic_(flic), chunk_(chunk), frame_(frame), pos_(chunk.offset), end_(chunk.offset + chunk.size) {}

    std::uint8_t u8() {
        need(1);
        return flic_.data[pos_++];
    }
    std::int8_t s8() { return static_cast<std::int8_t>(u8()); }
    std::uint16_t u16() {
        need(2);
        const std::uint16_t v = detail::le16(flic_.data, pos_);
        pos_ += 2;
        return v;
    }
    std::span<const std::uint8_t> bytes(std::size_t n) {
        need(n);
        const std::span<const std::uint8_t> s{flic_.data.data() + pos_, n};
        pos_ += n;
        return s;
    }
    [[noreturn]] void fail(const std::string& what) const {
        detail::fail(flic_.name, ": frame ", frame_, ", chunk type ", chunk_.type, " at offset ",
                     detail::hex(chunk_.offset - kChunkHeader), ": ", what);
    }

private:
    void need(std::size_t n) const {
        if (end_ - pos_ < n) {
            detail::fail(flic_.name, ": frame ", frame_, ", chunk type ", chunk_.type, " at offset ",
                         detail::hex(chunk_.offset - kChunkHeader), ": data ends at ", detail::hex(end_), " but ", n,
                         " more bytes are needed at ", detail::hex(pos_));
        }
    }

    const Flic& flic_;
    const FlicChunk& chunk_;
    std::size_t frame_;
    std::size_t pos_;
    std::size_t end_;
};

std::vector<FlicChunk> read_chunks(const Flic& f, std::size_t frame_at, std::size_t frame_end, std::size_t count,
                                   std::size_t index) {
    std::vector<FlicChunk> chunks;
    chunks.reserve(std::min<std::size_t>(count, 64));
    std::size_t at = frame_at + kFrameHeader;
    for (std::size_t i = 0; i < count; ++i) {
        if (frame_end - at < kChunkHeader) {
            detail::fail(f.name, ": frame ", index, " at ", detail::hex(frame_at), " declares ", count,
                         " chunks but chunk ", i, " header at ", detail::hex(at), " runs past the frame end ",
                         detail::hex(frame_end));
        }
        const std::uint32_t size = le32(f.data, at);
        const std::uint16_t type = detail::le16(f.data, at + 4);
        if (size < kChunkHeader || size > frame_end - at) {
            detail::fail(f.name, ": frame ", index, ", chunk ", i, " (type ", type, ") at ", detail::hex(at), ": size ",
                         size, " is outside 6..", frame_end - at);
        }
        chunks.push_back({.type = type, .offset = at + kChunkHeader, .size = size - kChunkHeader});
        at += size;
    }
    return chunks;
}

}  // namespace

Flic read_flic(std::vector<std::uint8_t> bytes, std::string name) {
    OA4_LOG_SCOPE("read_flic", "file={} size={}", name, bytes.size());
    Flic f;
    f.name = std::move(name);
    f.data = std::move(bytes);
    const std::span<const std::uint8_t> d = f.data;
    if (d.size() < Flic::kHeaderSize) {
        detail::fail(f.name, ": ", d.size(), " bytes is too short for a FLIC header (", Flic::kHeaderSize, ")");
    }
    const std::uint32_t declared = le32(d, 0);
    f.magic = detail::le16(d, 4);
    f.frame_count = detail::le16(d, 6);
    f.width = detail::le16(d, 8);
    f.height = detail::le16(d, 10);
    f.depth = detail::le16(d, 12);
    f.speed = le32(d, 16);
    if (f.magic != Flic::kMagicFli && f.magic != Flic::kMagicFlc) {
        detail::fail(f.name, ": magic ", detail::hex(f.magic), " at offset 4 is neither FLI (0xaf11) nor FLC (0xaf12)");
    }
    if (f.width == 0 || f.height == 0 || f.width > Flic::kMaxSide || f.height > Flic::kMaxSide) {
        detail::fail(f.name, ": frame size ", f.width, "x", f.height, " is outside 1..", Flic::kMaxSide);
    }
    if (f.depth != 0 && f.depth != 8) {
        detail::fail(f.name, ": depth ", f.depth, " bits per pixel; only 8 is supported");
    }
    std::size_t end = d.size();
    if (declared >= Flic::kHeaderSize && declared < end) {
        end = declared;  // bytes after the declared size are not part of the animation
    } else if (declared > end) {
        OA4_LOG_WARN("formats", "{}: header says {} bytes, the file has {}; reading what is there", f.name, declared,
                     end);
    }
    f.first_frame = f.is_flc() ? le32(d, 0x50) : static_cast<std::uint32_t>(Flic::kHeaderSize);
    if (f.first_frame < Flic::kHeaderSize || f.first_frame > end) {
        detail::fail(f.name, ": first frame offset ", f.first_frame, " (header 0x50) is outside ", Flic::kHeaderSize,
                     "..", end);
    }
    for (std::size_t at = f.first_frame; end - at >= kFrameHeader;) {
        const std::uint32_t size = le32(d, at);
        const std::uint16_t magic = detail::le16(d, at + 4);
        const std::uint16_t count = detail::le16(d, at + 6);
        const std::size_t index = f.frames.size();
        if (size < kFrameHeader || size > end - at) {
            detail::fail(f.name, ": frame record ", index, " at ", detail::hex(at), ": size ", size, " is outside 16..",
                         end - at);
        }
        FlicFrame frame{.offset = at, .magic = magic, .chunks = {}};
        if (magic == Flic::kFrameMagic) {
            frame.chunks = read_chunks(f, at, at + size, count, index);
        } else if (magic != kPrefixMagic) {
            detail::fail(f.name, ": frame record ", index, " at ", detail::hex(at), ": magic ", detail::hex(magic),
                         " is not a frame (0xf1fa)");
        }
        f.frames.push_back(std::move(frame));
        at += size;
    }
    if (f.frames.size() < f.frame_count) {
        OA4_LOG_WARN("formats", "{}: header counts {} frames, the file holds {} records", f.name, f.frame_count,
                     f.frames.size());
    }
    OA4_LOG_DEBUG("formats", "{}: {} {}x{}, {} frames, {} records, speed {}", f.name, f.is_flc() ? "FLC" : "FLI",
                  f.width, f.height, f.frame_count, f.frames.size(), f.speed);
    return f;
}

Flic read_flic(const ByteSource& source) {
    return read_flic(source.read_vector(0, static_cast<std::size_t>(source.size())), source.name());
}

FlicDecoder::FlicDecoder(const Flic& flic, FlicChunkSet set)
    : flic_(flic),
      set_(set),
      width_(flic.width),
      height_(flic.height),
      pixels_(static_cast<std::size_t>(flic.width) * flic.height, 0) {}

FlicDecoder::Changes FlicDecoder::apply(std::size_t index) {
    if (index >= flic_.frames.size()) {
        detail::fail(flic_.name, ": frame ", index, " requested but the file has ", flic_.frames.size(), " records");
    }
    current_frame_ = index;
    Changes out;
    const bool all = set_ == FlicChunkSet::all;
    for (const FlicChunk& c : flic_.frames[index].chunks) {
        switch (c.type) {
            case flic_chunk::color_256:
                palette(c, false);
                out.palette = true;
                break;
            case flic_chunk::color_64:
                palette(c, all);  // the original takes these as 8-bit values too
                out.palette = true;
                break;
            case flic_chunk::byte_run:
                byte_run(c);
                out.pixels = true;
                break;
            case flic_chunk::delta_flc:
                if (all) {
                    delta_flc(c);
                    out.pixels = true;
                }
                break;
            case flic_chunk::delta_fli:
                if (all) {
                    delta_fli(c);
                    out.pixels = true;
                }
                break;
            case flic_chunk::black:
                if (all) {
                    std::ranges::fill(pixels_, std::uint8_t{0});
                    out.pixels = true;
                }
                break;
            case flic_chunk::copy:
                if (all) {
                    copy(c);
                    out.pixels = true;
                }
                break;
            default:
                break;  // PSTAMP and unknown chunks carry nothing to show
        }
    }
    return out;
}

void FlicDecoder::palette(const FlicChunk& c, bool six_bit) {
    ChunkReader r(flic_, c, current_frame_);
    const std::uint16_t packets = r.u16();
    std::size_t index = 0;
    for (std::uint16_t p = 0; p < packets; ++p) {
        index += r.u8();
        const std::uint8_t n = r.u8();
        const std::size_t count = n == 0 ? 256 : n;
        const std::span<const std::uint8_t> rgb = r.bytes(count * 3);
        for (std::size_t i = 0; i < count; ++i, ++index) {
            if (index >= 256) {
                continue;  // entries past 255 are dropped
            }
            for (std::size_t k = 0; k < 3; ++k) {
                const std::uint8_t v = rgb[i * 3 + k];
                dac_[index * 3 + k] =
                    six_bit ? static_cast<std::uint8_t>(v & 0x3FU) : static_cast<std::uint8_t>(v >> 2U);
            }
        }
    }
}

void FlicDecoder::byte_run(const FlicChunk& c) {
    ChunkReader r(flic_, c, current_frame_);
    if (set_ == FlicChunkSet::artdink) {
        // 2823:000a: each line is decoded into one line buffer (kept between lines and frames) for exactly the
        // packet count of its first byte, then copied to the row.
        line_.resize(width_, 0);
        for (std::uint32_t y = 0; y < height_; ++y) {
            const std::uint8_t packets = r.u8();
            std::size_t x = 0;
            for (std::uint8_t p = 0; p < packets; ++p) {
                const std::int8_t n = r.s8();
                if (n >= 0) {
                    const std::uint8_t v = r.u8();
                    for (int i = 0; i < n; ++i, ++x) {
                        if (x < line_.size()) {
                            line_[x] = v;
                        }
                    }
                } else {
                    for (const std::uint8_t v : r.bytes(static_cast<std::size_t>(-n))) {
                        if (x < line_.size()) {
                            line_[x] = v;
                        }
                        ++x;
                    }
                }
            }
            std::ranges::copy(line_, pixels_.begin() + static_cast<std::ptrdiff_t>(y) * width_);
        }
        return;
    }
    // Standard: the packet count byte is ignored, a line ends when it is full.
    for (std::uint32_t y = 0; y < height_; ++y) {
        static_cast<void>(r.u8());
        std::uint8_t* row = pixels_.data() + static_cast<std::size_t>(y) * width_;
        for (std::size_t x = 0; x < width_;) {
            const std::int8_t n = r.s8();
            if (n == 0) {
                r.fail(std::format("line {} has a zero-length run at x {}", y, x));  // the line would never end
            }
            if (n > 0) {
                const std::uint8_t v = r.u8();
                const std::size_t run = std::min<std::size_t>(static_cast<std::size_t>(n), width_ - x);
                std::fill_n(row + x, run, v);
                x += static_cast<std::size_t>(n);
            } else {
                const std::span<const std::uint8_t> lit = r.bytes(static_cast<std::size_t>(-n));
                const std::size_t take = std::min<std::size_t>(lit.size(), width_ - x);
                std::copy_n(lit.begin(), take, row + x);
                x += lit.size();
            }
        }
    }
}

void FlicDecoder::delta_flc(const FlicChunk& c) {
    ChunkReader r(flic_, c, current_frame_);
    const std::uint16_t lines = r.u16();
    std::size_t y = 0;
    for (std::uint16_t l = 0; l < lines; ++l) {
        std::uint16_t word = r.u16();
        for (;;) {
            if ((word & 0xC000U) == 0xC000U) {
                y += static_cast<std::size_t>(0x10000U - word);  // line skip: -word lines
            } else if ((word & 0xC000U) == 0x8000U) {
                if (y < height_) {
                    pixels_[y * width_ + width_ - 1] = static_cast<std::uint8_t>(word & 0xFFU);
                }
            } else if ((word & 0xC000U) == 0x4000U) {
                r.fail(std::format("line opcode {:#06x} (bits 15..14 = 01) is undefined", word));
            } else {
                break;  // packet count
            }
            word = r.u16();
        }
        std::size_t x = 0;
        for (std::uint16_t p = 0; p < word; ++p) {
            x += r.u8();
            const std::int8_t n = r.s8();
            const auto put = [&](std::uint8_t v) {
                if (y < height_ && x < width_) {
                    pixels_[y * width_ + x] = v;
                }
                ++x;
            };
            if (n >= 0) {
                for (const std::uint8_t v : r.bytes(static_cast<std::size_t>(n) * 2)) {
                    put(v);
                }
            } else {
                const std::span<const std::uint8_t> pair = r.bytes(2);
                for (int i = 0; i < -n; ++i) {
                    put(pair[0]);
                    put(pair[1]);
                }
            }
        }
        ++y;
    }
}

void FlicDecoder::delta_fli(const FlicChunk& c) {
    ChunkReader r(flic_, c, current_frame_);
    std::size_t y = r.u16();
    const std::uint16_t lines = r.u16();
    for (std::uint16_t l = 0; l < lines; ++l, ++y) {
        const std::uint8_t packets = r.u8();
        std::size_t x = 0;
        for (std::uint8_t p = 0; p < packets; ++p) {
            x += r.u8();
            const std::int8_t n = r.s8();
            const auto put = [&](std::uint8_t v) {
                if (y < height_ && x < width_) {
                    pixels_[y * width_ + x] = v;
                }
                ++x;
            };
            if (n >= 0) {
                for (const std::uint8_t v : r.bytes(static_cast<std::size_t>(n))) {
                    put(v);
                }
            } else {
                const std::uint8_t v = r.u8();
                for (int i = 0; i < -n; ++i) {
                    put(v);
                }
            }
        }
    }
}

void FlicDecoder::copy(const FlicChunk& c) {
    ChunkReader r(flic_, c, current_frame_);
    const std::span<const std::uint8_t> raw = r.bytes(pixels_.size());
    std::ranges::copy(raw, pixels_.begin());
}

}  // namespace oa4::formats
