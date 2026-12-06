#include "oa4/content/png_decode.hpp"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <string>
#include <string_view>

#include "oa4/formats/error.hpp"
#include "oa4/formats/png.hpp"

namespace oa4::content {

namespace {

using formats::FormatError;

std::uint32_t be32(std::span<const std::uint8_t> b, std::size_t at) {
    return (static_cast<std::uint32_t>(b[at]) << 24U) | (static_cast<std::uint32_t>(b[at + 1]) << 16U) |
           (static_cast<std::uint32_t>(b[at + 2]) << 8U) | b[at + 3];
}

// Inflates exactly `expected` bytes; more or fewer is an error. The buffer grows with what zlib produces (doubling,
// from 64 KiB), so a header that promises a large image with little data behind it costs little memory.
std::vector<std::uint8_t> inflate_exact(std::span<const std::uint8_t> zdata, std::size_t expected,
                                        const std::string& what) {
    constexpr std::size_t kFirstStep = std::size_t{64} * 1024;
    std::vector<std::uint8_t> out;  // up to expected + 1: the spare byte detects too much data
    z_stream zs{};
    if (inflateInit(&zs) != Z_OK) {
        throw FormatError(std::format("{}: zlib init failed", what));
    }
    zs.next_in = const_cast<Bytef*>(zdata.data());  // zlib's API is not const-correct; it does not write
    zs.avail_in = static_cast<uInt>(zdata.size());
    std::size_t produced = 0;
    int rc = Z_OK;
    while (rc == Z_OK) {
        if (produced == out.size()) {
            if (out.size() > expected) {
                break;  // the spare byte is filled: more data than the header describes
            }
            out.resize(std::min(expected + 1, std::max(kFirstStep, out.size() * 2)));
        }
        zs.next_out = out.data() + produced;
        zs.avail_out = static_cast<uInt>(out.size() - produced);
        rc = inflate(&zs, Z_NO_FLUSH);
        produced = out.size() - zs.avail_out;
    }
    inflateEnd(&zs);
    if (rc != Z_STREAM_END || produced != expected) {
        throw FormatError(std::format("{}: image data is damaged (zlib status {}, {}{} bytes, expected {})", what, rc,
                                      produced > expected ? "more than " : "", std::min(produced, expected), expected));
    }
    out.resize(expected);
    return out;
}

std::uint8_t paeth(std::uint8_t a, std::uint8_t b, std::uint8_t c) {
    const int p = int{a} + int{b} - int{c};
    const int pa = std::abs(p - int{a});
    const int pb = std::abs(p - int{b});
    const int pc = std::abs(p - int{c});
    if (pa <= pb && pa <= pc) {
        return a;
    }
    return pb <= pc ? b : c;
}

}  // namespace

DecodedPng decode_png(std::span<const std::uint8_t> bytes, const std::string& what, const PngExpect& expect) {
    static constexpr std::array<std::uint8_t, 8> kSignature{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (bytes.size() < 8 || !std::equal(kSignature.begin(), kSignature.end(), bytes.begin())) {
        throw FormatError(std::format("{}: not a PNG file", what));
    }
    DecodedPng png;
    bool have_header = false;
    bool have_end = false;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> zdata;
    std::size_t at = 8;
    while (at + 12 <= bytes.size() && !have_end) {
        const std::uint32_t length = be32(bytes, at);
        if (length > bytes.size() - at - 12) {
            throw FormatError(std::format("{}: chunk at offset {} claims {} bytes, only {} left", what, at, length,
                                          bytes.size() - at - 12));
        }
        const std::string_view type(reinterpret_cast<const char*>(bytes.data() + at + 4), 4);
        const auto body = bytes.subspan(at + 8, length);
        const std::uint32_t crc = be32(bytes, at + 8 + length);
        if (formats::crc32(bytes.subspan(at + 4, length + 4)) != crc) {
            throw FormatError(std::format("{}: chunk {} at offset {} has a wrong CRC", what, type, at));
        }
        if (type == "IHDR") {
            // A second IHDR would change size and colour type after PLTE / tRNS were checked against the first.
            if (have_header) {
                throw FormatError(std::format("{}: second IHDR chunk at offset {}", what, at));
            }
            if (length != 13) {
                throw FormatError(std::format("{}: IHDR has {} bytes, expected 13", what, length));
            }
            width = be32(body, 0);
            height = be32(body, 4);
            png.bit_depth = body[8];
            png.color_type = body[9];
            if (png.color_type != 0 && png.color_type != 2 && png.color_type != 3 && png.color_type != 6) {
                throw FormatError(std::format(
                    "{}: colour type {} ({}); mod art must be indexed (colour type 3), 1-bit to 8-bit greyscale, or "
                    "8-bit RGB / RGBA (HD art only)",
                    what, png.color_type, png.color_type == 4 ? "grey + alpha" : "unknown"));
            }
            if (png.true_colour() && png.bit_depth != 8) {
                throw FormatError(std::format("{}: {} with {} bits per channel, expected 8", what,
                                              png.color_type == 2 ? "RGB" : "RGBA", png.bit_depth));
            }
            if (png.bit_depth != 1 && png.bit_depth != 2 && png.bit_depth != 4 && png.bit_depth != 8) {
                throw FormatError(std::format("{}: bit depth {}, expected 1, 2, 4 or 8", what, png.bit_depth));
            }
            if (body[10] != 0 || body[11] != 0 || body[12] != 0) {
                throw FormatError(
                    std::format("{}: compression {}, filter {}, interlace {}; expected 0, 0, 0 "
                                "(interlaced PNG files are not supported)",
                                what, body[10], body[11], body[12]));
            }
            if (width == 0 || height == 0 || width > kMaxPngSide || height > kMaxPngSide) {
                throw FormatError(
                    std::format("{}: size {} x {}, allowed 1..{} per side", what, width, height, kMaxPngSide));
            }
            if ((expect.width != 0 && width != expect.width) || (expect.height != 0 && height != expect.height)) {
                throw FormatError(std::format("{}: size {} x {}, expected {} x {}", what, width, height,
                                              expect.width != 0 ? std::to_string(expect.width) : std::string{"any"},
                                              expect.height != 0 ? std::to_string(expect.height) : std::string{"any"}));
            }
            if (std::uint64_t{width} * height > expect.max_pixels) {
                throw FormatError(std::format("{}: size {} x {} = {} pixels, at most {} allowed here", what, width,
                                              height, std::uint64_t{width} * height, expect.max_pixels));
            }
            have_header = true;
        } else if (!have_header) {
            throw FormatError(std::format("{}: first chunk is {}, expected IHDR", what, type));
        } else if (type == "PLTE") {
            // One PLTE before the image data (PNG spec 11.2.3): a second one would grow the palette past 256 entries.
            if (!png.palette.empty() || !zdata.empty()) {
                throw FormatError(
                    std::format("{}: PLTE at offset {} {}", what, at,
                                zdata.empty() ? "is the second PLTE chunk" : "comes after the image data"));
            }
            if (length % 3 != 0 || length == 0 || length > 256 * 3) {
                throw FormatError(
                    std::format("{}: PLTE has {} bytes, expected 3..768 and a multiple of 3", what, length));
            }
            for (std::size_t i = 0; i < length; i += 3) {
                png.palette.push_back({.r = body[i], .g = body[i + 1], .b = body[i + 2]});
            }
        } else if (type == "tRNS") {
            if (png.color_type == 3) {
                if (png.palette.empty() || length > png.palette.size()) {
                    throw FormatError(
                        std::format("{}: tRNS has {} entries, the palette {} (tRNS must follow PLTE and "
                                    "may not be longer)",
                                    what, length, png.palette.size()));
                }
                png.alpha.assign(body.begin(), body.end());
            } else {
                png.colour_key = true;
            }
        } else if (type == "IDAT") {
            zdata.insert(zdata.end(), body.begin(), body.end());
        } else if (type == "IEND") {
            have_end = true;
        }
        at += 12 + std::size_t{length};
    }
    if (!have_header || zdata.empty() || !have_end) {
        throw FormatError(std::format("{}: truncated PNG ({})", what,
                                      !have_header    ? "no IHDR"
                                      : zdata.empty() ? "no image data"
                                                      : "no IEND"));
    }
    if (png.color_type == 3 && png.palette.empty()) {
        throw FormatError(std::format("{}: indexed PNG without a PLTE chunk", what));
    }

    const std::size_t channels = png.color_type == 2 ? 3 : (png.color_type == 6 ? 4 : 1);
    const std::size_t row_bytes = (std::size_t{width} * channels * png.bit_depth + 7) / 8;
    const std::size_t unit = std::max<std::size_t>(1, channels * png.bit_depth / 8);  // filter unit (bytes per pixel)
    std::vector<std::uint8_t> raw = inflate_exact(zdata, (row_bytes + 1) * height, what);
    std::vector<std::uint8_t> prev(row_bytes, 0);
    png.image.width = width;
    png.image.height = height;
    if (png.true_colour()) {
        png.rgba.resize(std::size_t{width} * height * 4);
    } else {
        png.image.pixels.resize(std::size_t{width} * height);
    }
    const unsigned per_byte = 8U / png.bit_depth;
    const auto mask = static_cast<std::uint8_t>((1U << png.bit_depth) - 1U);
    for (std::uint32_t y = 0; y < height; ++y) {
        std::uint8_t* row = raw.data() + std::size_t{y} * (row_bytes + 1);
        const std::uint8_t filter = row[0];
        std::uint8_t* cur = row + 1;
        for (std::size_t x = 0; x < row_bytes; ++x) {
            const std::uint8_t a = x >= unit ? cur[x - unit] : 0;
            const std::uint8_t b = prev[x];
            const std::uint8_t c = x >= unit ? prev[x - unit] : 0;
            switch (filter) {
                case 0:
                    break;
                case 1:
                    cur[x] = static_cast<std::uint8_t>(cur[x] + a);
                    break;
                case 2:
                    cur[x] = static_cast<std::uint8_t>(cur[x] + b);
                    break;
                case 3:
                    cur[x] = static_cast<std::uint8_t>(cur[x] + ((a + b) >> 1U));
                    break;
                case 4:
                    cur[x] = static_cast<std::uint8_t>(cur[x] + paeth(a, b, c));
                    break;
                default:
                    throw FormatError(std::format("{}: row {} has filter type {}, expected 0..4", what, y, filter));
            }
        }
        if (png.true_colour()) {
            std::uint8_t* out = png.rgba.data() + std::size_t{y} * width * 4;
            for (std::uint32_t x = 0; x < width; ++x) {
                const std::uint8_t* in = cur + std::size_t{x} * channels;
                out[std::size_t{x} * 4] = in[0];
                out[std::size_t{x} * 4 + 1] = in[1];
                out[std::size_t{x} * 4 + 2] = in[2];
                out[std::size_t{x} * 4 + 3] = channels == 4 ? in[3] : std::uint8_t{0xFF};
            }
            std::copy(cur, cur + row_bytes, prev.begin());
            continue;
        }
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::uint8_t byte = cur[x / per_byte];
            const unsigned shift = 8U - png.bit_depth * (x % per_byte + 1U);
            png.image.pixels[std::size_t{y} * width + x] = static_cast<std::uint8_t>((byte >> shift) & mask);
        }
        std::copy(cur, cur + row_bytes, prev.begin());
    }
    return png;
}

}  // namespace oa4::content
