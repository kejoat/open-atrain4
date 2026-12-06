#include "oa4/sim/city/state.hpp"

#include <algorithm>
#include <utility>

#include "oa4/core/log.hpp"

namespace oa4::sim::city {

unsigned Subsidiaries::total() const noexcept {
    unsigned n = 0;
    for (const std::uint16_t c : count) {
        n += c;
    }
    return n;
}

unsigned Subsidiaries::first(unsigned c) const noexcept {
    unsigned n = 0;
    for (unsigned i = 0; i < c && i < kCategories; ++i) {
        n += count[i];
    }
    return n;
}

int Subsidiaries::alloc(unsigned c, std::uint8_t x_cell, std::uint8_t y_cell) {
    const unsigned n = total();
    if (c >= kCategories || n >= kSubsidiaries) {
        OA4_LOG_WARN("city", "subsidiary_alloc: category {} refused ({} entries in use)", c, n);
        return -1;
    }
    // 1177:27f4 shifts the whole table (also the unused tail) up by one from the end of category c.
    const unsigned at = first(c) + count[c];
    for (unsigned i = kSubsidiaries - 1; i > at; --i) {
        x[i] = x[i - 1];
        y[i] = y[i - 1];
        counter[i] = counter[i - 1];
        last[i] = last[i - 1];
    }
    x[at] = x_cell;
    y[at] = y_cell;
    counter[at] = 0;
    last[at] = 0;
    ++count[c];
    OA4_LOG_DEBUG("city", "subsidiary_alloc: category {} at ({}, {}) -> entry {}", c, x_cell, y_cell, at);
    return static_cast<int>(at);
}

bool Subsidiaries::remove(unsigned c, unsigned k, transport::MapLayers& map) {
    if (c >= kCategories || k >= count[c]) {
        OA4_LOG_ERROR("city", "subsidiary_free: category {} has no entry {} ({} entries)", c, k,
                      c < kCategories ? count[c] : 0);
        return false;
    }
    const unsigned n = std::min(total(), kSubsidiaries - 1);
    const unsigned at = first(c) + k;
    if (c >= 18 && c <= 20) {
        // Signed cell bytes and an unchecked offset y * 128 + x (1177:28da): 0xFE / 0xFF of an edge-origin market
        // list (city-and-market.md 3.5) reach the previous row. Only (-1, 0) / (-2, 0) leave MA: they clear bit 3 of
        // the MR pointer bytes E4 / 00, which have it clear already.
        const int i = static_cast<std::int8_t>(y[at]) * transport::kMapSize + static_cast<std::int8_t>(x[at]);
        if (i >= 0) {
            map.ma[static_cast<std::size_t>(i)] &= static_cast<std::uint8_t>(~0x08U);
        }
    }
    // 1177:28da moves entries at + 1 .. n down by one and leaves the last one as it was.
    for (unsigned i = at; i < n; ++i) {
        x[i] = x[i + 1];
        y[i] = y[i + 1];
        counter[i] = counter[i + 1];
        last[i] = last[i + 1];
    }
    --count[c];
    return true;
}

void City::init_from_tables() {
    state.news.mem = tables.bytes(kDsNewsBegin, kDsNewsEnd);
    for (std::uint32_t i = 0; i < kBuildingPriceWords; ++i) {
        state.building_prices[i] = static_cast<std::int16_t>(tables.u16(kDsBuildingPrices + 2 * i));
    }
}

Events City::take_events() {
    return std::exchange(events, {});
}

}  // namespace oa4::sim::city
