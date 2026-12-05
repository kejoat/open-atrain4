#pragma once
// Land (docs/spec/city-and-market.md section 2): cell price class, land price and the hourly land valuation row.
// The price helpers are the ones construction uses (transport.md 3.8.2); buying and selling land is not specified
// yet (construction / real-estate code, spec section 2 "open") and therefore not modelled.

#include <cstdint>

#include "oa4/sim/city/state.hpp"

namespace oa4::sim::city {

// Cell price class 2142:0a06: min(15, (9 landclass + 2 c0 + c1 + 3 c2 + c3) / 16 + 1), without a range check: cells
// past the map read the aliased layers and the DGROUP bytes after the block arrays (2, 1.12).
[[nodiscard]] int price_class(const City& city, int x, int y);
// Price 2142:0b6c(x, y, a, b): a + 1 rows of b + 1 cells, min(sum of classes, 3) x 100 units; the sprite test and
// the class read off-map cells through the same aliasing (inside the map identical to transport::land_price).
[[nodiscard]] std::int32_t land_price(const City& city, int x, int y, int a, int b);
// The same two helpers on the transport network alone (the construction tools, transport.md 3.8.2: their land_price
// and cell_free read the map and the city blocks the same way).
[[nodiscard]] int price_class(const transport::Network& net, int x, int y);
[[nodiscard]] std::int32_t land_price(const transport::Network& net, int x, int y, int a, int b);
// Whether land_valuation_row counts cell (x, y): flat, a sprite at L0, and a track piece or sprite 0x01, 0x05,
// 0xC8..0xD5, 0xD8..0xDF.
[[nodiscard]] bool valued_cell(const City& city, int x, int y);
// Sum over the counted cells of row `row` of price(row, x, 1, 1) - x and y swapped (quirk). Rows 0..126 only; the
// economy never asks for row 127.
[[nodiscard]] std::int32_t land_row_value(const City& city, unsigned row);

}  // namespace oa4::sim::city
