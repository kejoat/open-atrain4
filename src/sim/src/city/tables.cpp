#include "oa4/sim/city/tables.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"

namespace oa4::sim::city {
namespace {

int footprint_side(unsigned nibble) noexcept {
    return nibble == 15 ? 16 : static_cast<int>(nibble);  // only 15 means 16 (maps.md)
}

}  // namespace

CityTables::CityTables() {
    for (std::size_t i = 0; i < kCityDsRanges.size(); ++i) {
        const auto size = static_cast<std::size_t>(kCityDsRanges[i].end - kCityDsRanges[i].begin);
        windows_[i].assign(size, 0);
        loaded_[i].assign(size, false);
    }
}

void CityTables::load(std::uint16_t ds, std::span<const std::uint8_t> bytes) {
    for (std::size_t k = 0; k < bytes.size(); ++k) {
        const std::size_t at = ds + k;
        for (std::size_t i = 0; i < kCityDsRanges.size(); ++i) {
            if (at >= kCityDsRanges[i].begin && at < kCityDsRanges[i].end) {
                windows_[i][at - kCityDsRanges[i].begin] = bytes[k];
                loaded_[i][at - kCityDsRanges[i].begin] = true;
            }
        }
    }
}

bool CityTables::fully_loaded() const noexcept {
    return std::ranges::all_of(
        loaded_, [](const std::vector<bool>& w) { return std::ranges::all_of(w, [](bool b) { return b; }); });
}

std::uint8_t CityTables::u8(std::uint32_t ds) const {
    for (std::size_t i = 0; i < kCityDsRanges.size(); ++i) {
        if (ds >= kCityDsRanges[i].begin && ds < kCityDsRanges[i].end) {
            return windows_[i][ds - kCityDsRanges[i].begin];
        }
    }
    OA4_LOG_ERROR("city", "CityTables: DGROUP offset {:#06x} is outside the loaded city ranges, reading 0", ds);
    return 0;
}

std::uint16_t CityTables::u16(std::uint32_t ds) const {
    return static_cast<std::uint16_t>(u8(ds) | (u8(ds + 1) << 8U));
}

void CityTables::set_u8(std::uint32_t ds, std::uint8_t v) {
    for (std::size_t i = 0; i < kCityDsRanges.size(); ++i) {
        if (ds >= kCityDsRanges[i].begin && ds < kCityDsRanges[i].end) {
            windows_[i][ds - kCityDsRanges[i].begin] = v;
            loaded_[i][ds - kCityDsRanges[i].begin] = true;
            return;
        }
    }
    OA4_LOG_ERROR("city", "CityTables: cannot write DGROUP offset {:#06x} (outside the city ranges)", ds);
}

void CityTables::set_u16(std::uint32_t ds, std::uint16_t v) {
    set_u8(ds, static_cast<std::uint8_t>(v & 0xFFU));
    set_u8(ds + 1, static_cast<std::uint8_t>(v >> 8U));
}

std::vector<std::uint8_t> CityTables::bytes(std::uint32_t begin, std::uint32_t end) const {
    std::vector<std::uint8_t> out;
    out.reserve(end > begin ? end - begin : 0);
    for (std::uint32_t a = begin; a < end; ++a) {
        out.push_back(u8(a));
    }
    return out;
}

std::uint16_t CityTables::building_piece(unsigned k, int x, int y, int level) const {
    if (k >= 24) {
        return 0;
    }
    std::uint32_t start = 0;
    for (unsigned i = 0; i < k; ++i) {
        const std::uint8_t f = u8(kDsFootprints + i);
        start += static_cast<std::uint32_t>(footprint_side(f & 15U) * footprint_side(f >> 4U));
    }
    const std::uint8_t f = u8(kDsFootprints + k);
    const int w = footprint_side(f & 15U);
    const int h = footprint_side(f >> 4U);
    if (w == 0 || h == 0) {
        return 0;  // the original would divide by zero; only non-building ids have such footprints
    }
    const int yy = y - 2 * level;
    int p = x + yy - yy / 2;  // C division: truncation toward zero
    int q = yy - p;
    p = (p + 1000 * w) % w;
    q = (q + 1000 * h) % h;
    const std::uint32_t at = kDsPieces + 2 * (start + static_cast<std::uint32_t>(w * q + p));
    if (p < 0 || q < 0 || at + 1 >= kDsFootprints) {
        OA4_LOG_WARN("city", "building_piece: id {:#04x} at ({}, {}) L{}: piece word {:#06x} outside the table",
                     0xA8 + k, x, y, level, at);
        return 0;
    }
    return u16(at);
}

}  // namespace oa4::sim::city
