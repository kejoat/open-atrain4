#include "oa4/formats/png.hpp"

#include <algorithm>
#include <array>
#include <fstream>

#include "detail.hpp"

namespace oa4::formats {

namespace {

constexpr std::array<std::uint32_t, 256> make_crc_table() {
    std::array<std::uint32_t, 256> t{};
    for (std::uint32_t n = 0; n < 256; ++n) {
        std::uint32_t c = n;
        for (int k = 0; k < 8; ++k) {
            c = (c & 1U) != 0 ? 0xEDB88320U ^ (c >> 1U) : c >> 1U;
        }
        t[n] = c;
    }
    return t;
}
constexpr auto kCrcTable = make_crc_table();

void put32(std::vector<std::uint8_t>& v, std::uint32_t x) {
    for (int s = 24; s >= 0; s -= 8) {
        v.push_back(static_cast<std::uint8_t>(x >> s));
    }
}

void add_chunk(std::vector<std::uint8_t>& png, const char (&type)[5], std::span<const std::uint8_t> data) {
    put32(png, static_cast<std::uint32_t>(data.size()));
    const std::size_t start = png.size();
    png.insert(png.end(), type, type + 4);
    png.insert(png.end(), data.begin(), data.end());
    put32(png, crc32(std::span<const std::uint8_t>(png).subspan(start)));
}

// zlib stream made of stored deflate blocks (max 65535 bytes each).
std::vector<std::uint8_t> zlib_stored(std::span<const std::uint8_t> raw) {
    std::vector<std::uint8_t> z{0x78, 0x01};
    constexpr std::size_t kMax = 65535;
    std::size_t pos = 0;
    do {
        const std::size_t n = std::min(kMax, raw.size() - pos);
        const bool last = pos + n == raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back(static_cast<std::uint8_t>(n));
        z.push_back(static_cast<std::uint8_t>(n >> 8U));
        z.push_back(static_cast<std::uint8_t>(~n));
        z.push_back(static_cast<std::uint8_t>(~n >> 8U));
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos),
                 raw.begin() + static_cast<std::ptrdiff_t>(pos + n));
        pos += n;
    } while (pos < raw.size());
    put32(z, adler32(raw));
    return z;
}

// `row` = bytes per row of `pixels` (already packed for bit depths below 8).
std::vector<std::uint8_t> encode(std::uint32_t width, std::uint32_t height, std::uint8_t color_type,
                                 std::uint8_t bit_depth, std::size_t row, std::span<const std::uint8_t> pixels,
                                 const Palette* palette) {
    if (width == 0 || height == 0) {
        detail::fail("PNG: image size ", width, "x", height, " is empty");
    }
    if (pixels.size() != row * height) {
        detail::fail("PNG: ", width, "x", height, " needs ", row * height, " pixel bytes, got ", pixels.size());
    }
    std::vector<std::uint8_t> raw;
    raw.reserve((row + 1) * height);
    for (std::uint32_t y = 0; y < height; ++y) {
        raw.push_back(0);  // filter type None
        raw.insert(raw.end(), pixels.begin() + static_cast<std::ptrdiff_t>(y * row),
                   pixels.begin() + static_cast<std::ptrdiff_t>((y + 1) * row));
    }
    std::vector<std::uint8_t> png{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<std::uint8_t> ihdr;
    put32(ihdr, width);
    put32(ihdr, height);
    ihdr.insert(ihdr.end(), {bit_depth, color_type, 0, 0, 0});
    add_chunk(png, "IHDR", ihdr);
    if (palette != nullptr) {
        std::vector<std::uint8_t> plte;
        for (const Rgb& c : palette->colors) {
            plte.insert(plte.end(), {c.r, c.g, c.b});
        }
        add_chunk(png, "PLTE", plte);
    }
    add_chunk(png, "IDAT", zlib_stored(raw));
    add_chunk(png, "IEND", {});
    return png;
}

}  // namespace

std::uint32_t crc32(std::span<const std::uint8_t> data, std::uint32_t crc) noexcept {
    std::uint32_t c = ~crc;
    for (const std::uint8_t b : data) {
        c = kCrcTable[(c ^ b) & 0xFFU] ^ (c >> 8U);
    }
    return ~c;
}

std::uint32_t adler32(std::span<const std::uint8_t> data) noexcept {
    constexpr std::uint32_t kMod = 65521;
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (const std::uint8_t v : data) {
        a = (a + v) % kMod;
        b = (b + a) % kMod;
    }
    return (b << 16U) | a;
}

std::vector<std::uint8_t> encode_png_indexed(const IndexedImage& image, const Palette& palette) {
    return encode(image.width, image.height, 3, 8, image.width, image.pixels, &palette);
}

std::vector<std::uint8_t> encode_png_gray1(const IndexedImage& image) {
    const std::size_t row = (std::size_t{image.width} + 7) / 8;
    if (image.pixels.size() != std::size_t{image.width} * image.height) {
        detail::fail("PNG: ", image.width, "x", image.height, " needs ", std::size_t{image.width} * image.height,
                     " pixels, got ", image.pixels.size());
    }
    std::vector<std::uint8_t> packed(row * image.height, 0);
    for (std::size_t y = 0; y < image.height; ++y) {
        for (std::size_t x = 0; x < image.width; ++x) {
            if (image.pixels[y * image.width + x] != 0) {
                packed[y * row + x / 8] = static_cast<std::uint8_t>(packed[y * row + x / 8] | (0x80U >> (x % 8)));
            }
        }
    }
    return encode(image.width, image.height, 0, 1, row, packed, nullptr);
}

std::vector<std::uint8_t> encode_png_rgba(std::uint32_t width, std::uint32_t height,
                                          std::span<const std::uint8_t> rgba) {
    return encode(width, height, 6, 8, std::size_t{width} * 4, rgba, nullptr);
}

std::vector<std::uint8_t> to_rgba(const IndexedImage& image, const Palette& palette) {
    std::vector<std::uint8_t> out;
    out.reserve(image.pixels.size() * 4);
    for (const std::uint8_t i : image.pixels) {
        const Rgb& c = palette.colors[i];
        out.insert(out.end(), {c.r, c.g, c.b, 255});
    }
    return out;
}

void write_file(const std::filesystem::path& path, std::span<const std::uint8_t> bytes) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) {
        detail::fail(path.string(), ": cannot create file");
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): ostream writes chars
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    f.close();
    if (!f) {
        detail::fail(path.string(), ": writing ", bytes.size(), " bytes failed");
    }
}

void write_png_indexed(const std::filesystem::path& path, const IndexedImage& image, const Palette& palette) {
    write_file(path, encode_png_indexed(image, palette));
}

void write_png_rgba(const std::filesystem::path& path, std::uint32_t width, std::uint32_t height,
                    std::span<const std::uint8_t> rgba) {
    write_file(path, encode_png_rgba(width, height, rgba));
}

}  // namespace oa4::formats
