#pragma once
// Synthetic FLI/FLC files for tests, built from the format description (docs/spec/formats/flic.md); no game data.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "oa4/formats/flic.hpp"

namespace oa4::formats::test {
using Bytes = std::vector<std::uint8_t>;

inline void put16(Bytes& b, std::size_t at, std::uint32_t v) {
    b[at] = static_cast<std::uint8_t>(v);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8U);
}
inline void put32(Bytes& b, std::size_t at, std::uint32_t v) {
    put16(b, at, v & 0xFFFFU);
    put16(b, at + 2, v >> 16U);
}
inline void add16(Bytes& b, std::uint32_t v) {
    b.push_back(static_cast<std::uint8_t>(v));
    b.push_back(static_cast<std::uint8_t>(v >> 8U));
}

struct Chunk {
    std::uint16_t type;
    Bytes payload;
};

// A FLIC file: header, an optional FLC prefix record, then one frame record per chunk list.
inline Bytes flic(bool flc, std::uint16_t w, std::uint16_t h, const std::vector<std::vector<Chunk>>& frames,
                  std::uint16_t frame_count = 0, bool prefix = false) {
    Bytes b(128, 0);
    put16(b, 4, flc ? Flic::kMagicFlc : Flic::kMagicFli);
    put16(b, 6, frame_count != 0 ? frame_count : static_cast<std::uint16_t>(frames.size()));
    put16(b, 8, w);
    put16(b, 10, h);
    put16(b, 12, 8);
    if (prefix) {
        Bytes p(16, 0);
        put32(p, 0, 16);
        put16(p, 4, 0xF100);
        b.insert(b.end(), p.begin(), p.end());
    }
    if (flc) {
        put32(b, 0x50, static_cast<std::uint32_t>(b.size()));
    }
    for (const auto& chunks : frames) {
        Bytes f(16, 0);
        put16(f, 4, Flic::kFrameMagic);
        put16(f, 6, static_cast<std::uint16_t>(chunks.size()));
        for (const Chunk& c : chunks) {
            Bytes ch(6, 0);
            put32(ch, 0, static_cast<std::uint32_t>(6 + c.payload.size()));
            put16(ch, 4, c.type);
            ch.insert(ch.end(), c.payload.begin(), c.payload.end());
            f.insert(f.end(), ch.begin(), ch.end());
        }
        put32(f, 0, static_cast<std::uint32_t>(f.size()));
        b.insert(b.end(), f.begin(), f.end());
    }
    put32(b, 0, static_cast<std::uint32_t>(b.size()));
    return b;
}

// COLOR_256 / COLOR_64: one packet starting at `first`.
inline Chunk color(std::uint16_t type, std::uint8_t first, const Bytes& rgb) {
    Bytes p;
    add16(p, 1);
    p.push_back(first);
    p.push_back(static_cast<std::uint8_t>(rgb.size() / 3));
    p.insert(p.end(), rgb.begin(), rgb.end());
    return {type, p};
}

// BYTE_RUN chunk filling a w x h frame with one colour (runs of at most 127).
inline Chunk brun_fill(std::uint16_t w, std::uint16_t h, std::uint8_t value) {
    Bytes p;
    for (std::uint16_t y = 0; y < h; ++y) {
        const std::size_t count_at = p.size();
        p.push_back(0);
        for (std::uint16_t x = 0; x < w;) {
            const auto n = static_cast<std::uint8_t>(std::min<int>(127, w - x));
            p.insert(p.end(), {n, value});
            ++p[count_at];
            x = static_cast<std::uint16_t>(x + n);
        }
    }
    return {flic_chunk::byte_run, p};
}
}  // namespace oa4::formats::test
