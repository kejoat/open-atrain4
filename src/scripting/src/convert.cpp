#include "oa4/scripting/convert.hpp"

#include <cmath>
#include <format>
#include <stdexcept>

namespace oa4::scripting {

std::int64_t checked_integer(const sol::object& value, std::int64_t min, std::int64_t max, std::string_view what) {
    lua_State* lua = value.lua_state();
    if (value.get_type() != sol::type::number) {
        throw std::invalid_argument(
            std::format("{} must be an integer, got {}", what, sol::type_name(lua, value.get_type())));
    }
    value.push(lua);
    const bool is_integer = lua_isinteger(lua, -1) != 0;
    const lua_Integer integer = lua_tointeger(lua, -1);
    const lua_Number number = lua_tonumber(lua, -1);
    lua_pop(lua, 1);
    std::int64_t result = integer;
    if (!is_integer) {
        // 2^63 is exactly representable; the cast is defined only below it.
        constexpr double kLimit = 9223372036854775808.0;
        if (!std::isfinite(number) || number != std::floor(number) || number < -kLimit || number >= kLimit) {
            throw std::invalid_argument(std::format("{} must be an integer, got {}", what, number));
        }
        result = static_cast<std::int64_t>(number);
    }
    if (result < min || result > max) {
        throw std::out_of_range(std::format("{} {} out of range [{}, {}]", what, result, min, max));
    }
    return result;
}

}  // namespace oa4::scripting
