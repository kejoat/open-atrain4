#include "oa4/sim/transport/tables.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"

namespace oa4::sim::transport {

Tables::Tables() {
    for (std::size_t i = 0; i < kDsRanges.size(); ++i) {
        const std::size_t size = static_cast<std::size_t>(kDsRanges[i].end - kDsRanges[i].begin);
        windows_[i].assign(size, 0);
        loaded_[i].assign(size, false);
    }
}

void Tables::load(std::uint16_t ds, std::span<const std::uint8_t> bytes) {
    for (std::size_t k = 0; k < bytes.size(); ++k) {
        const std::size_t at = ds + k;
        for (std::size_t i = 0; i < kDsRanges.size(); ++i) {
            if (at >= kDsRanges[i].begin && at < kDsRanges[i].end) {
                windows_[i][at - kDsRanges[i].begin] = bytes[k];
                loaded_[i][at - kDsRanges[i].begin] = true;
            }
        }
    }
}

bool Tables::fully_loaded() const noexcept {
    return std::ranges::all_of(
        loaded_, [](const std::vector<bool>& w) { return std::ranges::all_of(w, [](bool b) { return b; }); });
}

std::uint8_t Tables::u8(std::uint32_t ds) const {
    for (std::size_t i = 0; i < kDsRanges.size(); ++i) {
        if (ds >= kDsRanges[i].begin && ds < kDsRanges[i].end) {
            return windows_[i][ds - kDsRanges[i].begin];
        }
    }
    OA4_LOG_ERROR("transport", "Tables: DGROUP offset {:#06x} is outside the loaded transport ranges, reading 0", ds);
    return 0;
}

std::uint16_t Tables::u16(std::uint32_t ds) const {
    return static_cast<std::uint16_t>(u8(ds) | (u8(ds + 1) << 8U));
}

void Tables::set_u8(std::uint32_t ds, std::uint8_t v) {
    for (std::size_t i = 0; i < kDsRanges.size(); ++i) {
        if (ds >= kDsRanges[i].begin && ds < kDsRanges[i].end) {
            windows_[i][ds - kDsRanges[i].begin] = v;
            return;
        }
    }
    OA4_LOG_ERROR("transport", "Tables: cannot write DGROUP offset {:#06x} (outside the transport ranges)", ds);
}

void Tables::set_u16(std::uint32_t ds, std::uint16_t v) {
    set_u8(ds, static_cast<std::uint8_t>(v & 0xFFU));
    set_u8(ds + 1, static_cast<std::uint8_t>(v >> 8U));
}

int Tables::tool_price_index(int tool, int variant) const {
    constexpr int kTools = (0x3E00 - static_cast<int>(kDsToolPriceCounts)) / 2;
    int index = 0;
    for (int k = 0; k < std::min(tool, kTools); ++k) {
        index += i16(kDsToolPriceCounts + 2U * static_cast<std::uint32_t>(k));
    }
    return index + variant;
}

std::int32_t Tables::tool_price(int tool, int variant, std::span<const std::int16_t> prices) const {
    const int index = tool_price_index(tool, variant);
    if (index < 0 || index >= static_cast<int>(kToolPriceWords)) {
        OA4_LOG_ERROR("transport", "tool_price: tool {} variant {} gives price word {}, outside 0..{}; using 0", tool,
                      variant, index, kToolPriceWords - 1);
        return 0;
    }
    if (static_cast<std::size_t>(index) < prices.size()) {
        return prices[static_cast<std::size_t>(index)];
    }
    return i16(kDsToolPrices + 2U * static_cast<std::uint32_t>(index));
}

}  // namespace oa4::sim::transport
