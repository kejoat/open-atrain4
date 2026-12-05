#include "oa4/scripting/host_stub.hpp"

#include <format>
#include <string_view>

#include "oa4/scripting/convert.hpp"
#include "oa4/scripting/sol.hpp"

namespace oa4::scripting {

CallResult HostStub::install(Sandbox& sandbox) {
    return sandbox.protect("<host-stub>", [this](lua_State* lua) {
        sol::state_view state(lua);
        sol::table api = state.create_named_table("oa4");
        api["api_version"] = "0.0-stub";
        api.set_function("get", [this](std::string_view key) -> sol::optional<std::int64_t> {
            const auto found = values.find(key);
            if (found == values.end()) {
                return sol::nullopt;
            }
            return found->second;
        });
        api.set_function("effect", [this](std::string_view kind, const sol::object& amount) {
            const std::int64_t value = checked_integer(amount, -kStubMaxAmount, kStubMaxAmount, "oa4.effect: amount");
            effects.push_back(std::format("{} {}", kind, value));
        });
        api.set_function("log", [this](std::string_view text) { log_lines.emplace_back(text); });
    });
}

}  // namespace oa4::scripting
