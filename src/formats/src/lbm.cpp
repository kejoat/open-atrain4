#include "oa4/formats/lbm.hpp"

#include <algorithm>
#include <string_view>

#include "bytes.hpp"
#include "detail.hpp"
#include "oa4/core/log.hpp"

namespace oa4::formats {

namespace {

constexpr std::size_t kBmhdSize = 20;
constexpr std::uint32_t kMaxDimension = 16384;

std::string_view tag(std::span<const std::uint8_t> b, std::size_t at) {
    return {reinterpret_cast<const char*>(b.data() + at), 4};
}

// ByteRun1: n in 0..127 copies n+1 literal bytes, n in 129..255 repeats the next byte 257-n times, 128 is a no-op.
// Rows are not decoded separately: the stream is decoded to `expected` bytes in one go (what encoders produce is
// the same either way). Throws if the data ends early.
std::vector<std::uint8_t> unpack_byterun1(std::span<const std::uint8_t> in, std::size_t expected,
                                          const std::string& name) {
    std::vector<std::uint8_t> out;
    out.reserve(expected);
    std::size_t i = 0;
    while (out.size() < expected) {
        if (i >= in.size()) {
            detail::fail(name, ": ByteRun1 BODY ends after ", out.size(), " of ", expected, " bytes");
        }
        const std::uint8_t n = in[i++];
        if (n < 128) {
            const std::size_t count = std::size_t{n} + 1;
            if (i + count > in.size()) {
                detail::fail(name, ": ByteRun1 literal run of ", count, " bytes at BODY offset ", i - 1,
                             " runs past the end (", in.size(), " bytes)");
            }
            out.insert(out.end(), in.begin() + static_cast<std::ptrdiff_t>(i),
                       in.begin() + static_cast<std::ptrdiff_t>(i + count));
            i += count;
        } else if (n > 128) {
            if (i >= in.size()) {
                detail::fail(name, ": ByteRun1 repeat at BODY offset ", i - 1, " has no value byte");
            }
            out.insert(out.end(), std::size_t{257} - n, in[i++]);
        }
    }
    if (out.size() != expected) {
        detail::fail(name, ": ByteRun1 data decodes to ", out.size(), " bytes, expected ", expected);
    }
    return out;
}

}  // namespace

Lbm read_lbm(const ByteSource& source) {
    OA4_LOG_SCOPE("read_lbm", "file={} size={}", source.name(), source.size());
    const std::string& name = source.name();
    if (source.size() < 12) {
        detail::fail(name, ": ", source.size(), " bytes is too short for an IFF file");
    }
    const auto head = source.read_vector(0, 12);
    if (tag(head, 0) != "FORM") {
        detail::fail(name, ": not an IFF file (expected 'FORM' at offset 0)");
    }
    Lbm lbm;
    lbm.form_type = std::string(tag(head, 8));
    if (lbm.form_type != "ILBM" && lbm.form_type != "PBM ") {
        detail::fail(name, ": FORM type '", lbm.form_type, "' at offset 8 is neither ILBM nor PBM");
    }
    const bool planar = lbm.form_type == "ILBM";
    const std::uint64_t form_end = std::min<std::uint64_t>(source.size(), 8ULL + detail::be32(head, 4));

    bool have_bmhd = false;
    std::vector<std::uint8_t> body;
    bool have_body = false;
    for (std::uint64_t pos = 12; pos + 8 <= form_end;) {
        const auto ch = source.read_vector(pos, 8);
        const std::uint32_t size = detail::be32(ch, 4);
        const std::uint64_t data = pos + 8;
        if (data + size > source.size()) {
            detail::fail(name, ": chunk '", tag(ch, 0), "' at offset ", detail::hex(pos), " claims ", size,
                         " bytes but the file ends at ", source.size());
        }
        const std::string_view id = tag(ch, 0);
        if (id == "BMHD") {
            if (size < kBmhdSize) {
                detail::fail(name, ": BMHD chunk at ", detail::hex(pos), " is ", size, " bytes, needs ", kBmhdSize);
            }
            const auto b = source.read_vector(data, kBmhdSize);
            lbm.image.width = detail::be16(b, 0);
            lbm.image.height = detail::be16(b, 2);
            lbm.planes = b[8];
            lbm.masking = b[9];
            lbm.compression = b[10];
            lbm.transparent_color = detail::be16(b, 12);
            have_bmhd = true;
        } else if (id == "CMAP") {
            const auto entries = std::min<std::uint32_t>(size / 3, Palette::kColors);
            const auto c = source.read_vector(data, std::size_t{entries} * 3);
            for (std::uint32_t i = 0; i < entries; ++i) {
                lbm.palette.colors[i] = {c[i * 3], c[i * 3 + 1], c[i * 3 + 2]};
            }
            lbm.palette_entries = entries;
            lbm.has_palette = true;
        } else if (id == "BODY") {
            body = source.read_vector(data, size);
            have_body = true;
        }
        pos = data + size + (size & 1U);  // chunks are padded to even length
    }
    if (!have_bmhd) {
        detail::fail(name, ": no BMHD chunk");
    }
    if (!have_body) {
        detail::fail(name, ": no BODY chunk");
    }
    const std::uint32_t w = lbm.image.width;
    const std::uint32_t h = lbm.image.height;
    if (w == 0 || h == 0 || w > kMaxDimension || h > kMaxDimension) {
        detail::fail(name, ": BMHD size ", w, "x", h, " is not plausible");
    }
    if (lbm.compression > 1) {
        detail::fail(name, ": unsupported compression ", static_cast<int>(lbm.compression), " (only 0 and 1)");
    }
    if (lbm.planes == 0 || lbm.planes > 8) {
        detail::fail(name, ": ", static_cast<int>(lbm.planes), " bitplanes are not supported (1..8)");
    }
    if (!planar && lbm.planes != 8) {
        detail::fail(name, ": PBM with ", static_cast<int>(lbm.planes), " planes is not supported (8)");
    }

    // Planar rows: for each plane one row of ((w+15)/16)*2 bytes, plus one more "plane" if masking is 1.
    const std::size_t row_bytes = planar ? ((std::size_t{w} + 15) / 16) * 2 : (std::size_t{w} + 1) / 2 * 2;
    const std::size_t row_planes = planar ? std::size_t{lbm.planes} + (lbm.masking == 1 ? 1 : 0) : 1;
    const std::size_t expected = row_bytes * row_planes * h;
    if (lbm.compression == 1) {
        body = unpack_byterun1(body, expected, name);
    } else if (body.size() < expected) {
        detail::fail(name, ": uncompressed BODY has ", body.size(), " bytes, expected ", expected);
    }

    lbm.image.pixels.assign(std::size_t{w} * h, 0);
    for (std::uint32_t y = 0; y < h; ++y) {
        std::uint8_t* dst = lbm.image.pixels.data() + std::size_t{y} * w;
        const std::uint8_t* row = body.data() + std::size_t{y} * row_bytes * row_planes;
        if (!planar) {
            std::copy_n(row, w, dst);
            continue;
        }
        for (std::size_t p = 0; p < lbm.planes; ++p) {
            const std::uint8_t* plane = row + p * row_bytes;
            for (std::uint32_t x = 0; x < w; ++x) {
                dst[x] = static_cast<std::uint8_t>(dst[x] | (((plane[x >> 3U] >> (7U - (x & 7U))) & 1U) << p));
            }
        }
    }
    return lbm;
}

}  // namespace oa4::formats
