#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "oa4/formats/byte_source.hpp"

namespace oa4::formats {

struct Rgb {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    friend bool operator==(const Rgb&, const Rgb&) = default;
};

// 256 colours, 8 bits per channel.
struct Palette {
    static constexpr std::size_t kColors = 256;
    static constexpr std::size_t kBytes = kColors * 3;
    std::array<Rgb, kColors> colors{};
    friend bool operator==(const Palette&, const Palette&) = default;
};

// Widens a 6-bit VGA DAC value (0..63) to 8 bits as round(v * 255 / 63). This is the conversion DOSBox Staging uses:
// every pixel of a raw capture of the title screen matches PLTI.COL bank 3 with it (the bit trick
// (v << 2) | (v >> 4) differs by 1 for some values), so pixel comparisons against captures stay exact.
[[nodiscard]] constexpr std::uint8_t expand_6bit(std::uint8_t v) noexcept {
    return static_cast<std::uint8_t>((v * 255U + 31U) / 63U);
}

// Palette from 768 raw 6-bit DAC bytes (r, g, b per entry, values 0..63). `what` names the data in error messages
// (file name and offset); a value above 63 throws FormatError.
[[nodiscard]] Palette palette_from_vga_dac(std::span<const std::uint8_t> bytes, const std::string& what);

// Greyscale ramp (entry i = i, i, i): the fallback when a picture's palette is unknown.
[[nodiscard]] Palette greyscale_palette();

// `.PAL`: exactly 768 bytes, 8-bit RGB.
[[nodiscard]] Palette read_pal(const ByteSource& source);

// An 8-bit palette as the VGA DAC shows it: each value >> 2 to 6 bits, then widened with expand_6bit. The game writes
// `.PAL` files (news pictures) and the MUX palette chunks this way (palettes.md), so the low two bits are lost.
[[nodiscard]] Palette dac_view(const Palette& palette) noexcept;

// `.COL`: N banks of 768 bytes with 6-bit VGA values; size must be a non-zero multiple of 768.
class ColBanks {
public:
    explicit ColBanks(std::vector<Palette> banks) : banks_(std::move(banks)) {}
    [[nodiscard]] std::size_t bank_count() const noexcept { return banks_.size(); }
    // Throws FormatError for an index outside [0, bank_count()).
    [[nodiscard]] const Palette& bank(std::size_t index) const;

private:
    std::vector<Palette> banks_;
};

[[nodiscard]] ColBanks read_col(const ByteSource& source);

}  // namespace oa4::formats
