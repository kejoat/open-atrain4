#include "oa4/formats/voc.hpp"

#include <algorithm>
#include <cstring>
#include <optional>

#include "bytes.hpp"
#include "detail.hpp"
#include "oa4/core/log.hpp"

namespace oa4::formats {

namespace {

constexpr char kMagic[] = "Creative Voice File\x1A";
constexpr std::size_t kMagicSize = 20;
constexpr std::size_t kMinHeader = 26;
constexpr std::size_t kMaxSamples = std::size_t{1} << 28;  // guards against runaway repeat blocks

struct Format {
    std::uint32_t rate = 0;
    std::uint16_t channels = 1;
    int codec = 0;
    int bits = 8;
};

void append_pcm(Voc& voc, std::span<const std::uint8_t> data, const Format& f, const std::string& name,
                std::uint64_t block_offset) {
    if (voc.sound.sample_rate == 0) {
        voc.sound.sample_rate = f.rate;
        voc.sound.channels = f.channels;
    } else if (voc.sound.sample_rate != f.rate || voc.sound.channels != f.channels) {
        detail::fail(name, ": block at offset ", detail::hex(block_offset), " changes the format to ", f.rate, " Hz/",
                     f.channels, " ch (file started with ", voc.sound.sample_rate, " Hz/", voc.sound.channels, " ch)");
    }
    auto& s = voc.sound.samples;
    if (f.codec == 0) {
        for (const std::uint8_t v : data) {
            s.push_back(static_cast<std::int16_t>((static_cast<int>(v) - 128) * 256));
        }
    } else {  // codec 4: 16-bit signed little endian
        for (std::size_t i = 0; i + 1 < data.size(); i += 2) {
            s.push_back(static_cast<std::int16_t>(detail::le16(data, i)));
        }
    }
}

}  // namespace

Voc read_voc(const ByteSource& source) {
    OA4_LOG_SCOPE("read_voc", "file={} size={}", source.name(), source.size());
    const std::string& name = source.name();
    if (source.size() < kMinHeader) {
        detail::fail(name, ": ", source.size(), " bytes is too short for a Creative Voice header (", kMinHeader, ")");
    }
    const auto head = source.read_vector(0, kMinHeader);
    if (std::memcmp(head.data(), kMagic, kMagicSize) != 0) {
        detail::fail(name, ": missing 'Creative Voice File' signature at offset 0");
    }
    Voc voc;
    const std::uint16_t header_size = detail::le16(head, 20);
    voc.version = detail::le16(head, 22);
    if (header_size < kMinHeader || header_size > source.size()) {
        detail::fail(name, ": header size ", header_size, " at offset 0x14 is not valid for a ", source.size(),
                     "-byte file");
    }

    // First pass: block list (also validates sizes). Second pass: execute, because repeat blocks jump back.
    struct Block {
        VocBlock info;
        std::vector<std::uint8_t> payload;
    };
    std::vector<Block> blocks;
    for (std::uint64_t pos = header_size; pos < source.size();) {
        const auto bh = source.read_vector(pos, 1);
        if (bh[0] == 0) {  // terminator has no size field
            voc.blocks.push_back({0, pos, 0});
            break;
        }
        if (pos + 4 > source.size()) {
            detail::fail(name, ": block header at offset ", detail::hex(pos), " is cut off by the end of the file");
        }
        const auto h = source.read_vector(pos, 4);
        const std::uint32_t size = detail::le24(h, 1);
        if (pos + 4 + size > source.size()) {
            detail::fail(name, ": block type ", static_cast<int>(h[0]), " at offset ", detail::hex(pos), " needs ",
                         size, " payload bytes but only ", source.size() - pos - 4, " remain");
        }
        Block b{{h[0], pos, size}, source.read_vector(pos + 4, size)};
        voc.blocks.push_back(b.info);
        blocks.push_back(std::move(b));
        pos += 4ULL + size;
    }

    Format fmt;
    std::optional<Format> extended;  // from a block 8, applies to the next block 1
    struct Loop {
        std::size_t start;
        std::uint32_t remaining;
    };
    std::vector<Loop> loops;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        const VocBlock& info = blocks[i].info;
        const std::span<const std::uint8_t> p(blocks[i].payload);
        const auto need = [&](std::size_t n) {
            if (p.size() < n) {
                detail::fail(name, ": block type ", static_cast<int>(info.type), " at offset ",
                             detail::hex(info.offset), " has ", p.size(), " payload bytes, needs at least ", n);
            }
        };
        const auto check_codec = [&](int codec, bool allow16) {
            if (codec != 0 && !(allow16 && codec == 4)) {
                detail::fail(name, ": unsupported codec ", codec, " in block type ", static_cast<int>(info.type),
                             " at offset ", detail::hex(info.offset));
            }
        };
        switch (info.type) {
            case 1: {
                need(2);
                if (extended) {
                    fmt = *extended;
                    extended.reset();
                } else {
                    fmt.rate = 1000000U / (256U - p[0]);
                    fmt.channels = 1;
                }
                fmt.codec = p[1];
                check_codec(fmt.codec, false);
                append_pcm(voc, p.subspan(2), fmt, name, info.offset);
                break;
            }
            case 2:
                if (fmt.rate == 0) {
                    detail::fail(name, ": continuation block at offset ", detail::hex(info.offset),
                                 " without a preceding sound block");
                }
                append_pcm(voc, p, fmt, name, info.offset);
                break;
            case 3: {
                need(3);
                const std::uint32_t silence_rate = 1000000U / (256U - p[2]);
                const std::uint32_t rate = fmt.rate != 0 ? fmt.rate : silence_rate;
                const std::size_t count = (std::size_t{detail::le16(p, 0)} + 1) * rate / silence_rate;
                if (voc.sound.sample_rate == 0) {
                    fmt.rate = rate;
                    voc.sound.sample_rate = rate;
                }
                voc.sound.samples.insert(voc.sound.samples.end(), count * voc.sound.channels, 0);
                break;
            }
            case 5:
                voc.text.append(p.begin(), p.end());
                break;
            case 6:
                need(2);
                loops.push_back({i + 1, detail::le16(p, 0)});
                break;
            case 7:
                if (!loops.empty()) {
                    Loop& l = loops.back();
                    if (l.remaining == 0xFFFFU) {
                        OA4_LOG_WARN("formats", "{}: infinite repeat block at offset {} is played once", name,
                                     detail::hex(info.offset));
                        loops.pop_back();
                    } else if (l.remaining > 0) {
                        --l.remaining;
                        i = l.start - 1;  // loop increment moves to l.start
                    } else {
                        loops.pop_back();
                    }
                }
                break;
            case 8: {
                need(4);
                Format f;
                f.channels = static_cast<std::uint16_t>(p[3] + 1);
                f.rate = 256000000U / (std::uint32_t{f.channels} * (65536U - detail::le16(p, 0)));
                f.codec = p[2];
                extended = f;
                break;
            }
            case 9: {
                need(12);
                fmt.rate =
                    (static_cast<std::uint32_t>(detail::le16(p, 0)) | (std::uint32_t{detail::le16(p, 2)} << 16U));
                fmt.bits = p[4];
                fmt.channels = p[5];
                fmt.codec = detail::le16(p, 6);
                check_codec(fmt.codec, true);
                if (fmt.channels == 0 || fmt.rate == 0 || (fmt.codec == 0 ? fmt.bits != 8 : fmt.bits != 16)) {
                    detail::fail(name, ": block type 9 at offset ", detail::hex(info.offset), " has ", fmt.rate,
                                 " Hz, ", static_cast<int>(fmt.channels), " channels, ", fmt.bits, " bits, codec ",
                                 fmt.codec);
                }
                append_pcm(voc, p.subspan(12), fmt, name, info.offset);
                break;
            }
            default:  // 4 (marker) and unknown types carry nothing we need
                break;
        }
        if (voc.sound.samples.size() > kMaxSamples) {
            detail::fail(name, ": decoded sound exceeds ", kMaxSamples, " samples (runaway repeat block?)");
        }
    }
    if (voc.sound.sample_rate == 0) {
        detail::fail(name, ": no sound data blocks");
    }
    return voc;
}

}  // namespace oa4::formats
