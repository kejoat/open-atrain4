#pragma once

// Builders for synthetic disc images used by the formats tests. Everything here is made up in code: no game data.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::test {

using Bytes = std::vector<std::uint8_t>;

inline constexpr std::uint32_t kIsoSectors = 26;

inline Bytes text_bytes(std::string_view s) {
    return {s.begin(), s.end()};
}

inline Bytes data_bin_content() {  // 3000 bytes: spans two sectors
    Bytes b(3000);
    for (std::size_t i = 0; i < b.size(); ++i) {
        b[i] = static_cast<std::uint8_t>(i * 13U);
    }
    return b;
}

// Deterministic PCM-like bytes for audio tracks.
inline Bytes audio_pattern(std::uint32_t sectors, std::uint8_t seed) {
    Bytes b(static_cast<std::size_t>(sectors) * 2352);
    for (std::size_t i = 0; i < b.size(); ++i) {
        b[i] = static_cast<std::uint8_t>(seed + i * 7U);
    }
    return b;
}

namespace detail {

inline void put_both32(Bytes& b, std::size_t o, std::uint32_t v) {
    for (std::size_t i = 0; i < 4; ++i) {
        b[o + i] = static_cast<std::uint8_t>(v >> (8 * i));
        b[o + 7 - i] = static_cast<std::uint8_t>(v >> (8 * i));
    }
}

inline Bytes record(std::string_view id, std::uint32_t lba, std::uint32_t size, bool dir, bool special = false) {
    const std::size_t id_len = special ? 1 : id.size();
    std::size_t len = 33 + id_len;
    len += len % 2;
    Bytes r(len);
    r[0] = static_cast<std::uint8_t>(len);
    put_both32(r, 2, lba);
    put_both32(r, 10, size);
    r[18] = 95;  // 1995-12-24 10:20:30 UTC+1
    r[19] = 12;
    r[20] = 24;
    r[21] = 10;
    r[22] = 20;
    r[23] = 30;
    r[24] = 4;
    r[25] = dir ? 2 : 0;
    r[32] = static_cast<std::uint8_t>(id_len);
    if (special) {
        r[33] = id == "." ? 0 : 1;
    } else {
        std::copy(id.begin(), id.end(), r.begin() + 33);
    }
    return r;
}

inline void put(Bytes& iso, std::uint32_t sector, std::size_t offset, const Bytes& data) {
    std::copy(data.begin(), data.end(), iso.begin() + static_cast<std::ptrdiff_t>(sector * 2048U + offset));
}

inline void put_dir(Bytes& iso, std::uint32_t sector, std::uint32_t parent, const std::vector<Bytes>& recs) {
    std::size_t off = 0;
    std::vector<Bytes> all = {record(".", sector, 2048, true, true), record("..", parent, 2048, true, true)};
    all.insert(all.end(), recs.begin(), recs.end());
    for (const Bytes& r : all) {
        put(iso, sector, off, r);
        off += r.size();
    }
}

}  // namespace detail

// Tiny ISO 9660: / README.TXT;1 (11 bytes), NOEXT. (1 byte), SUB/ DATA.BIN;1 (3000), DEEP/ DEEP.TXT;1 (4 bytes).
inline Bytes build_iso(std::string_view volume = "TESTDISC") {
    Bytes iso(static_cast<std::size_t>(kIsoSectors) * 2048);
    Bytes pvd(2048);
    pvd[0] = 1;
    const std::string_view magic = "CD001";
    std::copy(magic.begin(), magic.end(), pvd.begin() + 1);
    pvd[6] = 1;
    std::fill(pvd.begin() + 40, pvd.begin() + 72, static_cast<std::uint8_t>(' '));
    std::copy(volume.begin(), volume.end(), pvd.begin() + 40);
    detail::put_both32(pvd, 80, kIsoSectors);
    pvd[128] = 0x00;  // block size 2048 both-endian 16-bit
    pvd[129] = 0x08;
    pvd[130] = 0x08;
    pvd[131] = 0x00;
    const Bytes root = detail::record("", 18, 2048, true, true);
    std::copy(root.begin(), root.end(), pvd.begin() + 156);
    detail::put(iso, 16, 0, pvd);
    Bytes term(2048);
    term[0] = 255;
    detail::put(iso, 17, 0, term);

    detail::put_dir(iso, 18, 18,
                    {detail::record("README.TXT;1", 21, 11, false), detail::record("SUB", 19, 2048, true),
                     detail::record("NOEXT.", 25, 1, false)});
    detail::put_dir(iso, 19, 18,
                    {detail::record("DATA.BIN;1", 22, 3000, false), detail::record("DEEP", 20, 2048, true)});
    detail::put_dir(iso, 20, 19, {detail::record("DEEP.TXT;1", 24, 4, false)});
    detail::put(iso, 21, 0, text_bytes("hello world"));
    detail::put(iso, 22, 0, data_bin_content());
    detail::put(iso, 24, 0, text_bytes("deep"));
    detail::put(iso, 25, 0, text_bytes("x"));
    return iso;
}

// Wraps 2048-byte sectors into raw ones (sync, header, data, filler). stride 2352 or 2448 (+96 subchannel bytes).
inline Bytes to_raw(const Bytes& iso, std::uint32_t stride = 2352, std::uint8_t mode = 1) {
    const std::size_t n = iso.size() / 2048;
    Bytes out(n * stride, 0xEE);
    for (std::size_t s = 0; s < n; ++s) {
        std::uint8_t* d = out.data() + s * stride;
        d[0] = 0;
        for (int i = 1; i <= 10; ++i) {
            d[i] = 0xFF;
        }
        d[11] = 0;
        d[15] = mode;
        std::size_t data_at = 16;
        if (mode == 2) {
            d[18] = d[22] = 0x08;  // submode: data, Form 1
            data_at = 24;
        }
        std::copy(iso.begin() + static_cast<std::ptrdiff_t>(s * 2048),
                  iso.begin() + static_cast<std::ptrdiff_t>((s + 1) * 2048), d + data_at);
    }
    return out;
}

inline Bytes concat(Bytes a, const Bytes& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

// Audio sectors padded with an empty subchannel to the given stride.
inline Bytes audio_with_stride(std::uint32_t sectors, std::uint8_t seed, std::uint32_t stride) {
    const Bytes pcm = audio_pattern(sectors, seed);
    Bytes out(static_cast<std::size_t>(sectors) * stride, 0xCC);
    for (std::size_t s = 0; s < sectors; ++s) {
        std::copy(pcm.begin() + static_cast<std::ptrdiff_t>(s * 2352),
                  pcm.begin() + static_cast<std::ptrdiff_t>((s + 1) * 2352),
                  out.begin() + static_cast<std::ptrdiff_t>(s * stride));
    }
    return out;
}

// --- Alcohol MDS v1.5 (single session): header, session block, 80-byte track blocks, 8-byte extra blocks.
struct MdsTrack {
    std::uint8_t mode;  // 0xA9 audio, 0xAA mode 1, 0xA0..0xA2 lead-in entries
    std::uint8_t point;
    std::uint16_t sector_size;
    std::uint32_t start;
    std::uint64_t offset;
    std::uint32_t pregap;
    std::uint32_t length;
};

inline Bytes build_mds(const std::vector<MdsTrack>& tracks) {
    const std::size_t session = 0x58;
    const std::size_t blocks = session + 24;
    const std::size_t extras = blocks + tracks.size() * 80;
    Bytes b(extras + tracks.size() * 8);
    const std::string_view sig = "MEDIA DESCRIPTOR";
    std::copy(sig.begin(), sig.end(), b.begin());
    b[0x10] = 1;
    b[0x11] = 5;
    b[0x14] = 1;
    auto put32 = [&](std::size_t o, std::uint32_t v) {
        for (std::size_t i = 0; i < 4; ++i) {
            b[o + i] = static_cast<std::uint8_t>(v >> (8 * i));
        }
    };
    put32(0x50, static_cast<std::uint32_t>(session));
    b[session + 10] = static_cast<std::uint8_t>(tracks.size());
    put32(session + 20, static_cast<std::uint32_t>(blocks));
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const MdsTrack& t = tracks[i];
        const std::size_t o = blocks + i * 80;
        const std::size_t e = extras + i * 8;
        b[o] = t.mode;
        b[o + 4] = t.point;
        put32(o + 12, static_cast<std::uint32_t>(e));
        b[o + 16] = static_cast<std::uint8_t>(t.sector_size);
        b[o + 17] = static_cast<std::uint8_t>(t.sector_size >> 8);
        put32(o + 36, t.start);
        put32(o + 40, static_cast<std::uint32_t>(t.offset));
        put32(o + 44, static_cast<std::uint32_t>(t.offset >> 32));
        put32(e, t.pregap);
        put32(e + 4, t.length);
    }
    return b;
}

}  // namespace oa4::test
