#pragma once

// Internal helpers: endian-aware integer reads from byte buffers (callers check bounds).
#include <cstddef>
#include <cstdint>
#include <span>

namespace oa4::formats::detail {

[[nodiscard]] constexpr std::uint16_t le16(std::span<const std::uint8_t> b, std::size_t at) noexcept {
    return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8U));
}
[[nodiscard]] constexpr std::uint32_t le24(std::span<const std::uint8_t> b, std::size_t at) noexcept {
    return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8U) |
           (static_cast<std::uint32_t>(b[at + 2]) << 16U);
}
[[nodiscard]] constexpr std::uint16_t be16(std::span<const std::uint8_t> b, std::size_t at) noexcept {
    return static_cast<std::uint16_t>((b[at] << 8U) | b[at + 1]);
}
[[nodiscard]] constexpr std::uint32_t be32(std::span<const std::uint8_t> b, std::size_t at) noexcept {
    return (static_cast<std::uint32_t>(b[at]) << 24U) | (static_cast<std::uint32_t>(b[at + 1]) << 16U) |
           (static_cast<std::uint32_t>(b[at + 2]) << 8U) | b[at + 3];
}

}  // namespace oa4::formats::detail
