#pragma once
// Builds synthetic PAK archives (docs/spec/formats/pak.md) for the tests: a small PKWARE implode encoder with fixed,
// uniform Shannon-Fano trees (every literal 8 bits, every length and distance code 6 bits) and greedy matching. No
// game data.
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace oa4::test {

class BitWriter {
public:
    void bits(unsigned v, int n) {
        for (int i = 0; i < n; ++i) {
            bit((v >> static_cast<unsigned>(i)) & 1U);
        }
    }
    // A tree code: most significant bit first, every bit inverted (implode's storage).
    void code(unsigned v, int n) {
        for (int i = n - 1; i >= 0; --i) {
            bit(((v >> static_cast<unsigned>(i)) & 1U) ^ 1U);
        }
    }
    std::vector<std::uint8_t> finish() {
        if (count_ > 0) {
            out_.push_back(static_cast<std::uint8_t>(acc_));
        }
        return out_;
    }

private:
    void bit(unsigned b) {
        acc_ |= b << static_cast<unsigned>(count_);
        if (++count_ == 8) {
            out_.push_back(static_cast<std::uint8_t>(acc_));
            acc_ = 0;
            count_ = 0;
        }
    }
    std::vector<std::uint8_t> out_;
    unsigned acc_ = 0;
    int count_ = 0;
};

// Tree description of `symbols` codes of `bits` length each: count byte, then (16 symbols - 1, bits - 1) bytes.
inline void uniform_tree(std::vector<std::uint8_t>& out, int symbols, int bits) {
    const int bytes = symbols / 16;
    out.push_back(static_cast<std::uint8_t>(bytes - 1));
    for (int i = 0; i < bytes; ++i) {
        out.push_back(static_cast<std::uint8_t>(0xF0U | static_cast<unsigned>(bits - 1)));
    }
}

inline std::vector<std::uint8_t> implode(const std::vector<std::uint8_t>& in, bool large_window, bool literal_tree) {
    std::vector<std::uint8_t> out;
    if (literal_tree) {
        uniform_tree(out, 256, 8);
    }
    uniform_tree(out, 64, 6);
    uniform_tree(out, 64, 6);
    const int low_bits = large_window ? 7 : 6;
    const std::size_t window = std::size_t{64} << static_cast<unsigned>(low_bits);
    const std::size_t min_match = literal_tree ? 3 : 2;
    const std::size_t max_match = min_match + 63 + 255;
    BitWriter w;
    for (std::size_t pos = 0; pos < in.size();) {
        std::size_t best = 0;
        std::size_t best_dist = 0;
        for (std::size_t d = 1; d <= std::min(window, pos); ++d) {
            std::size_t n = 0;
            while (pos + n < in.size() && n < max_match && in[pos + n] == in[pos + n - d]) {
                ++n;
            }
            if (n > best) {
                best = n;
                best_dist = d;
            }
        }
        if (best >= min_match) {
            w.bits(0, 1);
            const auto d = static_cast<unsigned>(best_dist - 1);
            w.bits(d & ((1U << static_cast<unsigned>(low_bits)) - 1U), low_bits);
            w.code(d >> static_cast<unsigned>(low_bits), 6);
            const auto len = static_cast<unsigned>(best - min_match);
            if (len < 63) {
                w.code(len, 6);
            } else {
                w.code(63, 6);
                w.bits(len - 63, 8);
            }
            pos += best;
        } else {
            w.bits(1, 1);
            if (literal_tree) {
                w.code(in[pos], 8);
            } else {
                w.bits(in[pos], 8);
            }
            ++pos;
        }
    }
    const std::vector<std::uint8_t> bits = w.finish();
    out.insert(out.end(), bits.begin(), bits.end());
    return out;
}

struct PakInput {
    std::string name;
    std::vector<std::uint8_t> data;
    unsigned mode = 1;  // 0 stored; 1 implode 4K; 2 implode 8K + literal tree
};

// The archive: table (0, entry offsets), then per entry the 36-byte header, the data and 16 trailing bytes.
inline std::vector<std::uint8_t> build_pak(const std::vector<PakInput>& entries) {
    std::vector<std::uint8_t> out(4 + 4 * entries.size(), 0);
    auto put32 = [&](std::size_t at, std::uint32_t v) {
        for (unsigned i = 0; i < 4; ++i) {
            out[at + i] = static_cast<std::uint8_t>(v >> (8U * i));
        }
    };
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const PakInput& e = entries[i];
        put32(4 + 4 * i, static_cast<std::uint32_t>(out.size()));
        const std::vector<std::uint8_t> data = e.mode == 0 ? e.data : implode(e.data, e.mode == 2, e.mode == 2);
        const std::size_t h = out.size();
        out.resize(h + 36, 0);
        put32(h + 4, static_cast<std::uint32_t>(data.size()));
        put32(h + 8, static_cast<std::uint32_t>(e.data.size()));
        const unsigned method = e.mode == 0 ? 0U : (e.mode == 2 ? 0x0601U : 0x0001U);
        out[h + 12] = static_cast<std::uint8_t>(method);
        out[h + 13] = static_cast<std::uint8_t>(method >> 8U);
        out[h + 14] = 0x14;
        std::copy(e.name.begin(), e.name.end(), out.begin() + static_cast<std::ptrdiff_t>(h + 18));
        out.insert(out.end(), data.begin(), data.end());
        out.insert(out.end(), 16, 0xAA);
    }
    return out;
}

}  // namespace oa4::test
