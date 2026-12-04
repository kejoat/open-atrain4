#pragma once
// Rule options of the remake (plan.md section 4; economy.md 13.3). Vanilla = all defaults.

namespace oa4::sim {

struct RuleOptions {
    bool bank_always_open = false;  // skip the day-type and office-hours refusals of the bank (9.1)
    bool no_tax = false;            // skip the 1 June tax payment (8)
};

}  // namespace oa4::sim
