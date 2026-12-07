// Picture writers of the BMP button (issue #125): 24-bit BMP of our own, PNG and JPEG through stb_image_write.
#include "oa4/content/image_export.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <functional>
#include <system_error>

#include "oa4/core/log.hpp"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include <stb_image_write.h>

namespace oa4::content {
namespace {

using Sink = std::function<bool(const void* data, std::size_t size)>;

void put16(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((v >> 8U) & 0xFFU));
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    put16(out, v & 0xFFFFU);
    put16(out, v >> 16U);
}

// 24 bit, bottom-up, BGR, rows padded to 4 bytes; written row by row so a huge picture needs no second copy.
bool write_bmp24(const Sink& sink, std::uint32_t w, std::uint32_t h, std::span<const std::uint8_t> rgba) {
    const std::uint64_t stride = (static_cast<std::uint64_t>(w) * 3 + 3) / 4 * 4;
    const std::uint64_t data = stride * h;
    if (data + 54 > 0xFFFFFFFFULL) {
        OA4_LOG_WARN("content", "BMP: {}x{} does not fit the format (4 GiB)", w, h);
        return false;
    }
    std::vector<std::uint8_t> head;
    head.reserve(54);
    head.push_back('B');
    head.push_back('M');
    put32(head, static_cast<std::uint32_t>(data + 54));
    put32(head, 0);
    put32(head, 54);
    put32(head, 40);
    put32(head, w);
    put32(head, h);
    put16(head, 1);
    put16(head, 24);
    put32(head, 0);
    put32(head, static_cast<std::uint32_t>(data));
    for (int i = 0; i < 4; ++i) {
        put32(head, 0);
    }
    if (!sink(head.data(), head.size())) {
        return false;
    }
    std::vector<std::uint8_t> row(static_cast<std::size_t>(stride), 0);
    for (std::uint32_t y = h; y-- > 0;) {
        const std::uint8_t* src = rgba.data() + static_cast<std::size_t>(y) * w * 4;
        for (std::uint32_t x = 0; x < w; ++x) {
            row[x * 3 + 0] = src[x * 4 + 2];
            row[x * 3 + 1] = src[x * 4 + 1];
            row[x * 3 + 2] = src[x * 4 + 0];
        }
        if (!sink(row.data(), row.size())) {
            return false;
        }
    }
    return true;
}

struct StbSink {
    const Sink* sink;
    bool ok = true;
};

void stb_write(void* context, void* data, int size) {
    auto* s = static_cast<StbSink*>(context);
    if (s->ok && size > 0) {
        s->ok = (*s->sink)(data, static_cast<std::size_t>(size));
    }
}

bool encode_to(const Sink& sink, ImageFormat format, std::uint32_t w, std::uint32_t h,
               std::span<const std::uint8_t> rgba) {
    constexpr std::uint32_t kMaxSide = 1U << 24U;  // stb takes ints; far above any map picture
    if (w == 0 || h == 0 || w > kMaxSide || h > kMaxSide || rgba.size() != static_cast<std::size_t>(w) * h * 4) {
        OA4_LOG_WARN("content", "picture {}x{} with {} bytes of RGBA is not valid", w, h, rgba.size());
        return false;
    }
    if (format == ImageFormat::bmp) {
        return write_bmp24(sink, w, h, rgba);
    }
    StbSink ctx{&sink};
    const int iw = static_cast<int>(w);
    const int ih = static_cast<int>(h);
    if (format == ImageFormat::png) {
        // The pixels' alpha is 255 everywhere; RGBA keeps stb from needing a second copy of a huge picture.
        const int ok = stbi_write_png_to_func(&stb_write, &ctx, iw, ih, 4, rgba.data(), iw * 4);
        return ok != 0 && ctx.ok;
    }
    const int ok = stbi_write_jpg_to_func(&stb_write, &ctx, iw, ih, 4, rgba.data(), kJpegQuality);
    return ok != 0 && ctx.ok;
}

}  // namespace

bool parse_format(std::string_view name, ImageFormat& out) noexcept {
    for (const ImageFormat f : {ImageFormat::bmp, ImageFormat::png, ImageFormat::jpg}) {
        if (name == format_key(f)) {
            out = f;
            return true;
        }
    }
    return false;
}

std::string_view format_key(ImageFormat f) noexcept {
    return f == ImageFormat::bmp ? "bmp" : (f == ImageFormat::png ? "png" : "jpg");
}

std::vector<std::uint8_t> encode_picture(ImageFormat format, std::uint32_t width, std::uint32_t height,
                                         std::span<const std::uint8_t> rgba) {
    std::vector<std::uint8_t> out;
    const Sink sink = [&out](const void* data, std::size_t size) {
        const auto* p = static_cast<const std::uint8_t*>(data);
        out.insert(out.end(), p, p + size);
        return true;
    };
    if (!encode_to(sink, format, width, height, rgba)) {
        out.clear();
    }
    return out;
}

bool write_picture(const std::filesystem::path& file, ImageFormat format, std::uint32_t width, std::uint32_t height,
                   std::span<const std::uint8_t> rgba) {
    std::error_code ec;
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path(), ec);
    }
    bool ok = false;
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        if (out) {
            const Sink sink = [&out](const void* data, std::size_t size) {
                out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
                return static_cast<bool>(out);
            };
            ok = encode_to(sink, format, width, height, rgba) && static_cast<bool>(out);
        }
    }
    if (!ok) {
        OA4_LOG_WARN("content", "picture export: cannot write {} ({} {}x{})", file.string(), format_label(format),
                     width, height);
        std::filesystem::remove(file, ec);
        return false;
    }
    OA4_LOG_INFO("content", "picture export: {} written ({} {}x{})", file.string(), format_label(format), width,
                 height);
    return true;
}

}  // namespace oa4::content
