#pragma once
// A tiny stand-in for the game API (`oa4.*`) so mod scripts run without the simulation: tests, and later the
// `mod test` tooling. It is bound through sol2 the same way the real API (M8.9) will be.
//
//   oa4.api_version            "0.0-stub"
//   oa4.get(key)               integer value set by the host (values), or nil
//   oa4.effect(kind, amount)   records "<kind> <amount>"; amount must be an integer in [-1e15, 1e15]
//   oa4.log(text)              records text (log_lines)

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "oa4/scripting/sandbox.hpp"

namespace oa4::scripting {

// Largest |amount| oa4.effect accepts (well inside the 2^53 range where doubles are exact).
inline constexpr std::int64_t kStubMaxAmount = 1'000'000'000'000'000;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct HostStub {
    std::map<std::string, std::int64_t, std::less<>> values{};
    std::vector<std::string> effects{};
    std::vector<std::string> log_lines{};

    // Installs the `oa4` table into the sandbox. The stub must outlive the sandbox.
    CallResult install(Sandbox& sandbox);
};
// NOLINTEND(readability-redundant-member-init)

}  // namespace oa4::scripting
