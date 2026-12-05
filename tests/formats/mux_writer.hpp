#pragma once
// Writer for synthetic MUX videos (docs/spec/formats/mux-video.md), built from the spec for the tests: a greedy
// encoder for the control/pixel streams, the LZ packing and the container. No game data.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "oa4/formats/mux.hpp"

namespace oa4::test::mux {

using Bytes = std::vector<std::uint8_t>;

inline void put16(Bytes& b, std::size_t at, std::uint32_t v) {
    b[at] = static_cast<std::uint8_t>(v);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8U);
}
inline void put32(Bytes& b, std::size_t at, std::uint32_t v) {
    put16(b, at, v & 0xFFFFU);
    put16(b, at + 2, v >> 16U);
}
inline void append32(Bytes& b, std::uint32_t v) {
    b.resize(b.size() + 4);
    put32(b, b.size() - 4, v);
}

// Run-length nibbles: the first of a pair opens a byte (high nibble), the second fills its low nibble.
struct NibbleWriter {
    std::size_t at = 0;
    bool second = false;
    void put(Bytes& out, unsigned n) {
        if (!second) {
            at = out.size();
            out.push_back(static_cast<std::uint8_t>(n << 4U));
        } else {
            out[at] = static_cast<std::uint8_t>(out[at] | n);
        }
        second = !second;
    }
};

// Control stream: 32-bit words (all bits used, MSB first) reserved when their first bit is written, bytes in between.
struct ControlWriter {
    Bytes out;
    std::size_t word_at = 0;
    int used = 32;
    std::uint32_t word = 0;
    NibbleWriter nib;

    void bit(bool b) {
        if (used == 32) {
            word_at = out.size();
            out.resize(out.size() + 4);
            used = 0;
            word = 0;
        }
        if (b) {
            word |= 0x80000000U >> used;
        }
        ++used;
        put32(out, word_at, word);
    }
    void bits(const char* s) {
        for (; *s != 0; ++s) {
            bit(*s == '1');
        }
    }
    void byte(std::uint8_t v) { out.push_back(v); }
    void run_length(std::size_t n) {  // 5..275
        if (n <= 19) {
            nib.put(out, static_cast<unsigned>(n - 4));
        } else {
            nib.put(out, 0);
            out.push_back(static_cast<std::uint8_t>(n - 20));
        }
    }
};

struct FrameCodes {
    ControlWriter ctl;
    Bytes pix;
    bool delta = false;

    void literal(std::uint8_t v) {
        ctl.bit(false);
        pix.push_back(v);
    }
    void run(std::uint8_t v, std::size_t n) {  // 2..275
        pix.push_back(v);
        ctl.bit(true);
        if (n >= 5) {
            ctl.bit(false);
            ctl.run_length(n);
        } else if (n == 2) {
            ctl.bits("10");
        } else if (n == 3) {
            ctl.bits("110");
        } else {
            ctl.bits(delta ? "1110" : "111");
        }
    }
    void skip(std::uint8_t n) {
        ctl.bits("11111");
        ctl.byte(n);
    }
};

// Greedy encoder: skips (delta) where the picture did not change, runs of 2..275, literals.
inline FrameCodes encode(const Bytes& target, const Bytes* previous) {
    FrameCodes f;
    f.delta = previous != nullptr;
    std::size_t i = 0;
    while (i < target.size()) {
        if (previous != nullptr && (*previous)[i] == target[i]) {
            std::size_t n = 1;
            while (i + n < target.size() && n < 255 && (*previous)[i + n] == target[i + n]) {
                ++n;
            }
            f.skip(static_cast<std::uint8_t>(n));
            i += n;
            continue;
        }
        std::size_t n = 1;
        while (i + n < target.size() && n < 275 && target[i + n] == target[i]) {
            ++n;
        }
        if (n >= 2) {
            f.run(target[i], n);
        } else {
            f.literal(target[i]);
        }
        i += n;
    }
    return f;
}

// LZ packer: flag words end at their lowest set bit (at most 31 flags per word).
struct LzWriter {
    Bytes out;
    std::size_t word_at = 0;
    int flags = -1;  // -1: no word open
    std::uint32_t word = 0;
    NibbleWriter nib;

    void flag(bool b) {
        if (flags == -1 || flags == 31) {
            close();
            word_at = out.size();
            out.resize(out.size() + 4);
            flags = 0;
            word = 0;
        }
        if (b) {
            word |= 0x80000000U >> flags;
        }
        ++flags;
    }
    void close() {
        if (flags > 0) {
            put32(out, word_at, word | (0x80000000U >> flags));
        }
    }
    void literals(const std::uint8_t* p, std::size_t n) {  // 1..16
        flag(true);
        nib.put(out, static_cast<unsigned>(n - 1));
        out.insert(out.end(), p, p + n);
    }
    void back(std::size_t distance, std::size_t n) {  // 1..255, 2..17
        flag(false);
        out.push_back(static_cast<std::uint8_t>(distance));
        nib.put(out, static_cast<unsigned>(n - 2));
    }
};

inline Bytes lz_pack(const Bytes& data) {
    LzWriter w;
    std::size_t i = 0;
    std::size_t lit_start = 0;
    const auto flush = [&](std::size_t upto) {
        while (lit_start < upto) {
            const std::size_t n = std::min<std::size_t>(16, upto - lit_start);
            w.literals(data.data() + lit_start, n);
            lit_start += n;
        }
    };
    while (i < data.size()) {
        std::size_t best = 0;
        std::size_t dist = 0;
        for (std::size_t d = 1; d <= 255 && d <= i; ++d) {
            std::size_t n = 0;
            while (n < 17 && i + n < data.size() && data[i + n - d] == data[i + n]) {
                ++n;
            }
            if (n > best) {
                best = n;
                dist = d;
            }
        }
        if (best >= 3) {
            flush(i);
            w.back(dist, best);
            i += best;
            lit_start = i;
        } else {
            ++i;
        }
    }
    flush(data.size());
    w.close();
    return w.out;
}

inline Bytes frame_record(std::uint8_t flags, const FrameCodes& f, bool pack) {
    Bytes rec(13, 0);
    rec[0] = static_cast<std::uint8_t>(flags | (f.delta ? 0x02U : 0U) | (pack ? 0x04U : 0U));
    put32(rec, 5, static_cast<std::uint32_t>(f.ctl.out.size()));
    put32(rec, 9, static_cast<std::uint32_t>(f.pix.size()));
    Bytes streams = f.ctl.out;
    streams.insert(streams.end(), f.pix.begin(), f.pix.end());
    const Bytes data = pack ? lz_pack(streams) : streams;
    rec.insert(rec.end(), data.begin(), data.end());
    return rec;
}

inline void chunk(Bytes& block, std::uint8_t type, const Bytes& payload) {
    block.push_back(type);
    block.push_back(0);
    append32(block, static_cast<std::uint32_t>(payload.size()));
    block.insert(block.end(), payload.begin(), payload.end());
}

// A file from blocks (each a byte string of chunks), header values like the CD files.
inline Bytes mux_file(std::uint16_t w, std::uint16_t h, const std::vector<Bytes>& blocks, std::uint16_t rate = 22050) {
    const std::size_t entries = blocks.size() + 1;
    const std::size_t header_size = 0x20 + 4 * entries + 8;  // a little slack like the real 0x1800
    Bytes f(header_size, 0);
    put32(f, 0x00, 0xAA07);
    put16(f, 0x04, static_cast<std::uint32_t>(header_size));
    put16(f, 0x06, static_cast<std::uint32_t>(entries));
    put16(f, 0x0C, 8285);
    put16(f, 0x0E, rate);
    put16(f, 0x10, 1000);
    put16(f, 0x12, 6);
    put16(f, 0x14, 7350);
    put32(f, 0x16, 120000);
    put16(f, 0x1A, 8);
    put16(f, 0x1C, w);
    put16(f, 0x1E, h);
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        put32(f, 0x20 + 4 * i, static_cast<std::uint32_t>(f.size()) | 0xC0000000U);
        f.insert(f.end(), blocks[i].begin(), blocks[i].end());
    }
    put32(f, 0x20 + 4 * blocks.size(), 0xFFFFFFFFU);
    return f;
}

inline Bytes end_block() {
    Bytes b;
    chunk(b, formats::mux_chunk::end, {});
    return b;
}
inline Bytes frame_number(std::uint16_t n) {
    return {static_cast<std::uint8_t>(n), static_cast<std::uint8_t>(n >> 8U)};
}

}  // namespace oa4::test::mux
