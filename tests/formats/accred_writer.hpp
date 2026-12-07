#pragma once
// Writers for synthetic ACCRED.LBM / SWITCH.VSC / ACCRED.EXE content, built from the spec (docs/spec/formats/
// accred.md); no game data.
#include <cstdint>
#include <vector>

namespace oa4::test::accred {

using Bytes = std::vector<std::uint8_t>;

inline void u16(Bytes& b, std::uint32_t v) {
    b.push_back(static_cast<std::uint8_t>(v));
    b.push_back(static_cast<std::uint8_t>(v >> 8U));
}
inline void u32(Bytes& b, std::uint32_t v) {
    u16(b, v & 0xFFFFU);
    u16(b, v >> 16U);
}
inline void be32(Bytes& b, std::uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) {
        b.push_back(static_cast<std::uint8_t>(v >> s));
    }
}

// Sprites as (width, height, pixel(x, y)); framing bytes as in the file: 01 00 05 00 before, 00 behind each row.
struct SpriteSpec {
    std::uint16_t w;
    std::uint16_t h;
    std::uint8_t (*pixel)(int x, int y);
};

inline Bytes vsc_file(const std::vector<SpriteSpec>& sprites) {
    constexpr std::uint32_t kTable = 0x20;
    Bytes out(kTable, 0);
    out[0] = 0x18;
    out[4] = static_cast<std::uint8_t>(kTable);
    // table: one u32 per sprite + 2 padding bytes
    const std::size_t table_size = sprites.size() * 4 + 2;
    Bytes data;
    std::vector<std::uint32_t> offsets;
    for (const SpriteSpec& s : sprites) {
        offsets.push_back(static_cast<std::uint32_t>(table_size + data.size()));
        u16(data, s.w);
        u16(data, s.h);
        for (int y = 0; y < s.h; ++y) {
            data.insert(data.end(), {1, 0, 5, 0});
            for (int x = 0; x < s.w; ++x) {
                data.push_back(s.pixel(x, y));
            }
            data.push_back(0);
        }
        data.insert(data.end(), {0, 0});  // the 2-byte gap between sprites
    }
    for (const std::uint32_t o : offsets) {
        u32(out, o);
    }
    u16(out, 0);
    out.insert(out.end(), data.begin(), data.end());
    out.resize(out.size() + 768, 0);  // the palette that is not read
    return out;
}

// An ACCRED.EXE stand-in: `lead` filler bytes, then the font (codes 0x20..0xFF; every code but the space has a box
// glyph `advance` wide, the cursor block 0xDB is 8x8), then filler.
inline Bytes exe_with_font(std::size_t lead, std::uint8_t advance = 6) {
    Bytes out(lead, 0xAA);
    out.insert(out.end(), {1, 0, 0x20, 0xFF, 0x10, 0x05, 0, 0});
    constexpr int kCount = 0x100 - 0x20;
    Bytes data;
    const std::uint32_t data_start = 8 + kCount * 10;
    for (int code = 0x20; code <= 0xFF; ++code) {
        const bool space = code == 0x20;
        const std::uint8_t w = code == 0xDB ? 8 : (space ? 4 : static_cast<std::uint8_t>(advance - 1));
        const std::uint8_t h = code == 0xDB ? 8 : 8;
        const std::uint32_t off = space ? 0 : data_start + static_cast<std::uint32_t>(data.size());
        u32(out, off);
        out.insert(out.end(), {w, h, 0, h, code == 0xDB ? std::uint8_t{8} : (space ? std::uint8_t{4} : advance), 0});
        if (!space) {
            data.insert(data.end(), static_cast<std::size_t>(w) * h, 2);
        }
    }
    out.insert(out.end(), data.begin(), data.end());
    out.insert(out.end(), 64, 0xBB);
    return out;
}

// A 640x480 PBM, uncompressed: pixel(x, y); CMAP entry i = (i, 2i, 3i) mod 256 (8-bit values).
inline Bytes lbm_file(std::uint8_t (*pixel)(int x, int y)) {
    Bytes body;
    body.insert(body.end(), {'P', 'B', 'M', ' '});
    const auto chunk = [&body](const char* id, const Bytes& data) {
        body.insert(body.end(), id, id + 4);
        be32(body, static_cast<std::uint32_t>(data.size()));
        body.insert(body.end(), data.begin(), data.end());
        if ((data.size() & 1U) != 0) {
            body.push_back(0);
        }
    };
    Bytes bmhd{0x02, 0x80, 0x01, 0xE0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0};
    chunk("BMHD", bmhd);
    Bytes cmap;
    for (int i = 0; i < 256; ++i) {
        cmap.insert(cmap.end(),
                    {static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(2 * i), static_cast<std::uint8_t>(3 * i)});
    }
    chunk("CMAP", cmap);
    Bytes pixels;
    for (int y = 0; y < 480; ++y) {
        for (int x = 0; x < 640; ++x) {
            pixels.push_back(pixel(x, y));
        }
    }
    chunk("BODY", pixels);
    Bytes file{'F', 'O', 'R', 'M'};
    be32(file, static_cast<std::uint32_t>(body.size()));
    file.insert(file.end(), body.begin(), body.end());
    return file;
}

}  // namespace oa4::test::accred
