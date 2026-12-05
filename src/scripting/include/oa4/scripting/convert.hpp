#pragma once
// Range-checked conversions for values that cross from Lua into the host (mod-api.md section 4.1): every number a
// script hands to the game goes through these, never through an implicit cast.

#include <cstdint>
#include <string_view>

#include "oa4/scripting/sol.hpp"

namespace oa4::scripting {

// An integer in [min, max]: a Lua integer, or a float with an integral value (2.0). Throws std::invalid_argument
// for other types or fractions and std::out_of_range outside the range; `what` names the value in the message
// ("oa4.effect: amount"). Call inside a protected call (bound functions are).
[[nodiscard]] std::int64_t checked_integer(const sol::object& value, std::int64_t min, std::int64_t max,
                                           std::string_view what);

}  // namespace oa4::scripting
