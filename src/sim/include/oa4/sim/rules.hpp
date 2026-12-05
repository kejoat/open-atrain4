#pragma once
// Rule options of the remake (plan.md section 4; economy.md 13.3). Vanilla = all defaults.

namespace oa4::sim {

struct RuleOptions {
    bool bank_always_open = false;  // skip the day-type and office-hours refusals of the bank (9.1)
    bool no_tax = false;            // skip the 1 June tax payment (8)
    // Town growth's clearance test ignores the view mode (city-and-market.md 1.11 quirk 6). Vanilla (false): an
    // underground view of the active map window makes cell_free refuse empty cells, so growth depends on the view.
    bool growth_ignores_view = false;
    // Stock base prices from BASE.DAT (city-and-market.md 4.2). Vanilla (false): the original reads the far pointer
    // and the palette words at DS:0x1F26 instead (the base-price bug).
    bool fixed_stock_bases = false;
};

}  // namespace oa4::sim
