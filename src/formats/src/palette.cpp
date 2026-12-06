#include "oa4/formats/palette.hpp"

#include "detail.hpp"
#include "oa4/core/log.hpp"

namespace oa4::formats {

Palette palette_from_vga_dac(std::span<const std::uint8_t> bytes, const std::string& what) {
    if (bytes.size() != Palette::kBytes) {
        detail::fail(what, ": a 6-bit palette needs ", Palette::kBytes, " bytes, got ", bytes.size());
    }
    Palette palette;
    for (std::size_t i = 0; i < Palette::kColors; ++i) {
        for (std::size_t c = 0; c < 3; ++c) {
            if (bytes[i * 3 + c] > 63) {
                detail::fail(what, ": entry ", i, " channel ", c, " is ", static_cast<int>(bytes[i * 3 + c]),
                             ", not a 6-bit value (0..63)");
            }
        }
        palette.colors[i] = {expand_6bit(bytes[i * 3]), expand_6bit(bytes[i * 3 + 1]), expand_6bit(bytes[i * 3 + 2])};
    }
    return palette;
}

Palette greyscale_palette() {
    Palette palette;
    for (std::size_t i = 0; i < Palette::kColors; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        palette.colors[i] = {v, v, v};
    }
    return palette;
}

Palette dac_view(const Palette& palette) noexcept {
    Palette out;
    for (std::size_t i = 0; i < Palette::kColors; ++i) {
        const Rgb& c = palette.colors[i];
        out.colors[i] = {expand_6bit(static_cast<std::uint8_t>(c.r >> 2U)),
                         expand_6bit(static_cast<std::uint8_t>(c.g >> 2U)),
                         expand_6bit(static_cast<std::uint8_t>(c.b >> 2U))};
    }
    return out;
}

Palette read_pal(const ByteSource& source) {
    if (source.size() != Palette::kBytes) {
        detail::fail(source.name(), ": a .PAL file must be ", Palette::kBytes, " bytes, size is ", source.size());
    }
    const auto bytes = source.read_vector(0, Palette::kBytes);
    Palette palette;
    for (std::size_t i = 0; i < Palette::kColors; ++i) {
        palette.colors[i] = {bytes[i * 3], bytes[i * 3 + 1], bytes[i * 3 + 2]};
    }
    return palette;
}

const Palette& ColBanks::bank(std::size_t index) const {
    if (index >= banks_.size()) {
        detail::fail("palette bank ", index, " requested but the file has ", banks_.size(), " banks");
    }
    return banks_[index];
}

ColBanks read_col(const ByteSource& source) {
    OA4_LOG_SCOPE("read_col", "file={} size={}", source.name(), source.size());
    if (source.size() == 0 || source.size() % Palette::kBytes != 0) {
        detail::fail(source.name(), ": a .COL file must be a non-zero multiple of ", Palette::kBytes,
                     " bytes, size is ", source.size());
    }
    const auto count = static_cast<std::size_t>(source.size() / Palette::kBytes);
    std::vector<Palette> banks;
    banks.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto bytes = source.read_vector(i * Palette::kBytes, Palette::kBytes);
        banks.push_back(palette_from_vga_dac(bytes, source.name() + " bank " + std::to_string(i)));
    }
    return ColBanks(std::move(banks));
}

}  // namespace oa4::formats
