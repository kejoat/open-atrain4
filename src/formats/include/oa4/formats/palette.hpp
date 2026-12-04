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

// Widens a 6-bit VGA DAC value (0..63) to 8 bits as (v << 2) | (v >> 4): 0 stays 0 and 63 becomes exactly 255.
// (Plain v << 2 would top out at 252; the bit trick stays within 1 of the exact v * 255 / 63.) The original's own
// display uses the 6-bit values directly on the VGA DAC, so this is only our choice for 8-bit output.
[[nodiscard]] constexpr std::uint8_t expand_6bit(std::uint8_t v) noexcept {
    return static_cast<std::uint8_t>((v << 2U) | (v >> 4U));
}

// Palette from 768 raw 6-bit DAC bytes (r, g, b per entry, values 0..63). `what` names the data in error messages
// (file name and offset); a value above 63 throws FormatError.
[[nodiscard]] Palette palette_from_vga_dac(std::span<const std::uint8_t> bytes, const std::string& what);

// Greyscale ramp (entry i = i, i, i): the fallback when a picture's palette is unknown.
[[nodiscard]] Palette greyscale_palette();

// `.PAL`: exactly 768 bytes, 8-bit RGB.
[[nodiscard]] Palette read_pal(const ByteSource& source);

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
