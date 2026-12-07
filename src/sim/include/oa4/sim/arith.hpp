#pragma once
// 32-bit arithmetic of the original (economy.md section 2): plain adds wrap around, "saturating" bookings clamp to
// [-1e9, 2e9] units. Division is C division (truncation toward zero), i.e. the plain `/` operator.

#include <algorithm>
#include <cstdint>
#include <limits>

namespace oa4::sim {

inline constexpr std::int32_t kCashMin = -1'000'000'000;
inline constexpr std::int32_t kCashMax = 2'000'000'000;
// Cash cap of tweak.cash_64bit (remake, issue #152): 10^15 - 1 units = 9,999,999,999,999,990 DM. Far below the i64
// limit (sums of a few such values cannot overflow before they are clamped) and below 2^53, so every value is exact
// in any JSON reader of the sidecar.
inline constexpr std::int64_t kCashMax64 = 999'999'999'999'999;

// A wide money value in the i32 range (the AV.DAT field, an i32 consumer): 0x7FFFFFFF at most, never wrapped.
[[nodiscard]] constexpr std::int32_t clamp_i32(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(v, std::numeric_limits<std::int32_t>::min(),
                                                              std::numeric_limits<std::int32_t>::max()));
}

// The original's saturating add (`1177:2e92`): a + v clamped to [kCashMin, kCashMax].
[[nodiscard]] constexpr std::int32_t sat_add(std::int32_t a, std::int64_t v) noexcept {
    const std::int64_t r = static_cast<std::int64_t>(a) + v;
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(r, kCashMin, kCashMax));
}

// Plain i32 add/sub as the CPU does it (no clamping, wraps on overflow).
[[nodiscard]] constexpr std::int32_t wrap_add(std::int32_t a, std::int32_t b) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}
[[nodiscard]] constexpr std::int32_t wrap_sub(std::int32_t a, std::int32_t b) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}
// Truncates a 64-bit intermediate to i32 like a 32-bit register would.
[[nodiscard]] constexpr std::int32_t wrap32(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(v)));
}

}  // namespace oa4::sim
