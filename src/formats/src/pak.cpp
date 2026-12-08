#include "oa4/formats/pak.hpp"

#include <algorithm>
#include <array>

#include "detail.hpp"

namespace oa4::formats {

namespace {

using detail::fail;
using detail::hex;

constexpr std::size_t kHeaderBytes = 36;  // u32 0, u32 packed, u32 size, u16 method, u16, u16, name[13], 5 bytes
constexpr std::size_t kNameOffset = 18;
constexpr std::size_t kNameBytes = 13;
constexpr std::uint32_t kMaxEntrySize = 64U << 20U;  // far above any file of the game
constexpr int kMaxBits = 16;

std::uint32_t le32(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8U) |
           (static_cast<std::uint32_t>(b[at + 2]) << 16U) | (static_cast<std::uint32_t>(b[at + 3]) << 24U);
}

std::uint16_t le16(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8U));
}

// LSB-first bit reader; reading past the end is an error (the data is cut).
class BitReader {
public:
    BitReader(std::span<const std::uint8_t> in, std::size_t pos, const std::string& what)
        : in_(in), pos_(pos), what_(what) {}

    unsigned bits(int n) {
        while (count_ < n) {
            if (pos_ >= in_.size()) {
                fail(what_, ": compressed data ends early (", in_.size(), " bytes read)");
            }
            buf_ |= static_cast<std::uint32_t>(in_[pos_++]) << static_cast<unsigned>(count_);
            count_ += 8;
        }
        const unsigned v = buf_ & ((1U << static_cast<unsigned>(n)) - 1U);
        buf_ >>= static_cast<unsigned>(n);
        count_ -= n;
        return v;
    }

private:
    std::span<const std::uint8_t> in_;
    std::size_t pos_;
    std::uint32_t buf_ = 0;
    int count_ = 0;
    const std::string& what_;
};

// Shannon-Fano tree as canonical code (shorter codes first, equal lengths by symbol); implode stores every code bit
// inverted, most significant bit first (the decode loop of puff/blast with the bits flipped).
class Tree {
public:
    // Reads the compact description at `pos` (one count byte, then count + 1 bytes: high nibble = symbols - 1, low
    // nibble = bit length - 1) for `symbols` symbols; returns the position after it.
    std::size_t read(std::span<const std::uint8_t> in, std::size_t pos, std::size_t symbols, const std::string& what,
                     const char* tree) {
        if (pos >= in.size()) {
            fail(what, ": compressed data ends in the ", tree, " tree");
        }
        const std::size_t bytes = std::size_t{in[pos]} + 1;
        if (pos + 1 + bytes > in.size()) {
            fail(what, ": compressed data ends in the ", tree, " tree (", bytes, " bytes announced)");
        }
        std::vector<int> lengths;
        for (std::size_t i = 0; i < bytes; ++i) {
            const std::uint8_t b = in[pos + 1 + i];
            lengths.insert(lengths.end(), std::size_t{(b >> 4U) + 1U}, (b & 0x0FU) + 1);
        }
        if (lengths.size() != symbols) {
            fail(what, ": the ", tree, " tree describes ", lengths.size(), " symbols, expected ", symbols);
        }
        count_.fill(0);
        for (const int len : lengths) {
            ++count_.at(static_cast<std::size_t>(len));
        }
        // An over-subscribed set of lengths has no prefix code.
        int left = 1;
        for (int len = 1; len <= kMaxBits; ++len) {
            left = left * 2 - count_.at(static_cast<std::size_t>(len));
            if (left < 0) {
                fail(what, ": the ", tree, " tree is over-subscribed at bit length ", len);
            }
        }
        std::array<int, kMaxBits + 2> offs{};
        for (int len = 1; len <= kMaxBits; ++len) {
            offs.at(static_cast<std::size_t>(len + 1)) =
                offs.at(static_cast<std::size_t>(len)) + count_.at(static_cast<std::size_t>(len));
        }
        symbol_.assign(symbols, 0);
        for (std::size_t s = 0; s < symbols; ++s) {
            symbol_.at(static_cast<std::size_t>(offs.at(static_cast<std::size_t>(lengths[s]))++)) = static_cast<int>(s);
        }
        return pos + 1 + bytes;
    }

    int decode(BitReader& in, const std::string& what) const {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            code |= static_cast<int>(in.bits(1) ^ 1U);
            const int count = count_.at(static_cast<std::size_t>(len));
            if (code - count < first) {
                return symbol_.at(static_cast<std::size_t>(index + (code - first)));
            }
            index += count;
            first += count;
            first <<= 1;
            code <<= 1;
        }
        fail(what, ": invalid code in the compressed data");
    }

private:
    std::array<int, kMaxBits + 1> count_{};
    std::vector<int> symbol_;
};

}  // namespace

std::vector<std::uint8_t> explode(std::span<const std::uint8_t> in, std::size_t out_size, bool large_window,
                                  bool literal_tree, const std::string& what) {
    Tree literals;
    Tree lengths;
    Tree distances;
    std::size_t pos = 0;
    if (literal_tree) {
        pos = literals.read(in, pos, 256, what, "literal");
    }
    pos = lengths.read(in, pos, 64, what, "length");
    pos = distances.read(in, pos, 64, what, "distance");
    const int low_bits = large_window ? 7 : 6;
    const std::size_t min_match = literal_tree ? 3 : 2;

    std::vector<std::uint8_t> out;
    out.reserve(out_size);
    BitReader bits(in, pos, what);
    while (out.size() < out_size) {
        if (bits.bits(1) != 0) {
            const unsigned literal = literal_tree ? static_cast<unsigned>(literals.decode(bits, what)) : bits.bits(8);
            out.push_back(static_cast<std::uint8_t>(literal));
            continue;
        }
        const unsigned low = bits.bits(low_bits);
        const std::size_t distance =
            ((static_cast<std::size_t>(distances.decode(bits, what)) << static_cast<unsigned>(low_bits)) | low) + 1;
        std::size_t length = static_cast<std::size_t>(lengths.decode(bits, what));
        if (length == 63) {
            length += bits.bits(8);
        }
        length += min_match;
        // Before the start of the output the window holds zeros (PKZIP's behaviour).
        for (std::size_t i = 0; i < length && out.size() < out_size; ++i) {
            out.push_back(distance <= out.size() ? out[out.size() - distance] : std::uint8_t{0});
        }
    }
    return out;
}

Pak Pak::parse(std::vector<std::uint8_t> bytes, std::string name) {
    Pak pak;
    pak.name_ = std::move(name);
    pak.bytes_ = std::move(bytes);
    const std::span<const std::uint8_t> b(pak.bytes_);
    const std::string& n = pak.name_;
    if (b.size() < 8) {
        fail(n, ": too small for a PAK archive (", b.size(), " bytes)");
    }
    // The table: a zero word, then the offset of every entry; the first offset is the table size.
    const std::uint32_t table = le32(b, 4);
    if (le32(b, 0) != 0 || table < 8 || table % 4 != 0 || table > b.size()) {
        fail(n, ": not a PAK archive: table words ", hex(le32(b, 0)), " ", hex(table), " (archive size ", b.size(),
             ")");
    }
    std::vector<std::uint32_t> offsets;
    for (std::size_t at = 4; at < table; at += 4) {
        offsets.push_back(le32(b, at));
    }
    for (std::size_t i = 0; i < offsets.size(); ++i) {
        const std::uint32_t start = offsets[i];
        const std::uint64_t end = i + 1 < offsets.size() ? offsets[i + 1] : b.size();
        if (start < table || end < start + kHeaderBytes || end > b.size()) {
            fail(n, ": entry ", i, " has a bad offset ", hex(start), " (next ", hex(end), ", archive size ", b.size(),
                 ")");
        }
        PakEntry e;
        e.offset = start;
        e.data_offset = start + static_cast<std::uint32_t>(kHeaderBytes);
        e.packed_size = le32(b, start + 4);
        e.size = le32(b, start + 8);
        const std::uint16_t method = le16(b, start + 12);
        e.method = method & 0xFFU;
        e.large_window = (method & 0x0200U) != 0;
        e.literal_tree = (method & 0x0400U) != 0;
        const auto raw = b.subspan(start + kNameOffset, kNameBytes);
        e.name.assign(raw.begin(), std::ranges::find(raw, std::uint8_t{0}));
        if (e.name.empty()) {
            fail(n, ": entry ", i, " at ", hex(start), " has no name");
        }
        if (e.method > 1) {
            fail(n, ": entry ", i, " '", e.name, "' uses an unknown method ", hex(method));
        }
        if (e.size > kMaxEntrySize || e.data_offset + std::uint64_t{e.packed_size} > end ||
            (e.method == 0 && e.packed_size != e.size)) {
            fail(n, ": entry ", i, " '", e.name, "' has bad sizes: packed ", e.packed_size, ", unpacked ", e.size,
                 ", room ", end - e.data_offset);
        }
        pak.entries_.push_back(std::move(e));
    }
    return pak;
}

std::vector<std::uint8_t> Pak::extract(const PakEntry& entry) const {
    const auto data = std::span<const std::uint8_t>(bytes_).subspan(entry.data_offset, entry.packed_size);
    if (entry.method == 0) {
        return {data.begin(), data.end()};
    }
    return explode(data, entry.size, entry.large_window, entry.literal_tree, name_ + ": '" + entry.name + "'");
}

}  // namespace oa4::formats
