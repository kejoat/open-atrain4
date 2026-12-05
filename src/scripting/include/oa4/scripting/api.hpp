#pragma once
// The Lua API registry (design docs/design/mod-api.md sections 6 and 8.2, roadmap M8.9): every function and value of
// the `oa4` table per context, with its signature, summary and the API revision it appeared in. The bindings
// (lua_hooks.cpp, mods_ui.cpp) must match it exactly (a test walks the bound tables), and the reference
// docs/modding/lua-api.md is generated from it together with the sim hook catalogue (`openA4-cli mod api --markdown`).
//
// Versioning (8.2): API MAJOR.REVISION; REVISION grows with every addition, MAJOR only for breaking changes. A
// deprecated function stays callable under its old name for mods that declare a revision older than the
// deprecation; each mod gets one WARN per name and session when it uses one.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "oa4/mods/resolver.hpp"

namespace oa4::scripting {

inline constexpr std::uint32_t kApiMajor = mods::kSupportedApi.major;
inline constexpr std::uint32_t kApiRevision = mods::kSupportedApi.revision;

enum class ApiKind : std::uint8_t {
    function,  // oa4.cash()
    value,     // oa4.API_REVISION, oa4.mod.settings, oa4.storage
    hook,      // lifecycle and ui hooks registered with oa4.on (the sim hooks come from sim::hook_catalogue())
};

// Contexts an entry exists in (bit mask).
inline constexpr std::uint8_t kInSim = 1;
inline constexpr std::uint8_t kInUi = 2;
inline constexpr std::uint8_t kInBoth = kInSim | kInUi;

struct ApiEntry {
    std::string_view name;  // full dotted name, e.g. "oa4.economy.book"; commands: "oa4.commands.<name>"
    ApiKind kind = ApiKind::function;
    std::uint8_t contexts = kInBoth;
    std::string_view signature;  // "oa4.cash() -> integer"
    std::string_view summary;    // one or two sentences for the reference
    std::uint32_t since = 0;     // API revision of MAJOR 1 that added it
};

// An old name that still works: calls `replacement` and warns once per mod and session.
struct Deprecation {
    std::string_view name;         // "oa4.money"
    std::string_view replacement;  // "oa4.cash"
    std::uint32_t revision = 0;    // revision that deprecated `name`
};

// The API a Lua host provides. Tests pass a fake newer revision with their own deprecations.
struct ApiConfig {
    std::uint32_t revision = kApiRevision;
    std::span<const Deprecation> deprecations{};
};

[[nodiscard]] std::span<const ApiEntry> api_registry() noexcept;
[[nodiscard]] const ApiEntry* find_api(std::string_view name) noexcept;
// Deprecations of this build (none in API 1.0).
[[nodiscard]] std::span<const Deprecation> api_deprecations() noexcept;
// The configuration of this build: kApiRevision with api_deprecations().
[[nodiscard]] ApiConfig default_api() noexcept;

// The complete text of docs/modding/lua-api.md.
[[nodiscard]] std::string api_markdown();
// A plain listing for the terminal (`openA4-cli mod api`).
[[nodiscard]] std::string api_text();

}  // namespace oa4::scripting
