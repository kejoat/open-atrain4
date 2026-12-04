#include "oa4/formats/indexed_image.hpp"

#include <algorithm>

#include "bytes.hpp"
#include "detail.hpp"
#include "oa4/core/log.hpp"

namespace oa4::formats {

Image256 read_256(const ByteSource& source) {
    OA4_LOG_SCOPE("read_256", "file={} size={}", source.name(), source.size());
    if (source.size() < Image256::kHeaderSize) {
        detail::fail(source.name(), ": .256 file is ", source.size(), " bytes, shorter than its ",
                     Image256::kHeaderSize, "-byte header");
    }
    Image256 out;
    source.read(0, out.raw_header);
    const std::span<const std::uint8_t> h(out.raw_header);
    out.name.assign(h.begin(), h.begin() + 12);
    out.flags = detail::le16(h, 0x18);
    out.image.height = detail::le16(h, 0x1A);
    out.image.width = detail::le16(h, 0x1C);
    if (out.image.width == 0 || out.image.height == 0) {
        detail::fail(source.name(), ": header says ", out.image.width, "x", out.image.height, " pixels (flags ",
                     detail::hex(out.flags), ")");
    }
    const std::uint64_t pixel_count = static_cast<std::uint64_t>(out.image.width) * out.image.height;
    const std::uint64_t expected = Image256::kHeaderSize + pixel_count;
    if (source.size() < expected) {
        detail::fail(source.name(), ": header says ", out.image.width, "x", out.image.height, " = ", expected,
                     " bytes in total, file has only ", source.size());
    }
    out.image.pixels = source.read_vector(Image256::kHeaderSize, static_cast<std::size_t>(pixel_count));
    out.trailing_bytes = source.size() - expected;
    if (out.trailing_bytes != 0) {
        OA4_LOG_WARN("formats", "{}: {} unexpected bytes after the {}x{} pixel data (expected size {}, actual {})",
                     source.name(), out.trailing_bytes, out.image.width, out.image.height, expected, source.size());
    }
    return out;
}

}  // namespace oa4::formats
