#pragma once
// Mod resolver (design docs/design/mod-api.md section 8.2): which of the installed, enabled mods load, and in which
// order. Deterministic: the same packages and request always give the same result.
//
// Steps:
//  1. Installed but not enabled -> excluded "disabled" (INFO, a player choice). Enabled but not installed ->
//     "not installed". Without an enabled list every installed mod is enabled, in id order.
//  2. Compatibility: the manifest's `game` range must contain the game version, the Lua API MAJOR must equal and its
//     REVISION must not exceed the game's, and `editions` must list "any" or the player's edition.
//  3. Dependencies, repeated until nothing changes: a required dependency must be loaded and inside its range; an
//     optional one only has to be inside its range when it is loaded (a missing optional dependency is fine).
//  4. Conflicts: a mod that declares a conflict with a loaded mod whose version is inside the conflict range is
//     excluded (the declaring mod, not the other); all conflicts are found on the same set, then step 3 again.
//  5. Order: topological sort; "a before b" for every dependency (required or optional, when loaded), load_after and
//     load_before (hints to mods that are not loaded are ignored). Among mods that may load next, the player's order
//     wins, then the id. Mods on a cycle are excluded with the cycle named ("a -> b -> a"); then steps 3 and 5 again.
// Every exclusion except "disabled" is logged at WARN in module "mods" with id, version, file and the reason (D5).

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/mods/manifest.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/mods/semver.hpp"

namespace oa4::mods {

// The Lua API this build provides (design 8.2; exposed to Lua as oa4.API_REVISION from M8.9).
inline constexpr ApiVersion kSupportedApi{.major = 1, .revision = 0};

enum class ExclusionReason : std::uint8_t {
    disabled,             // installed, not enabled by the player
    not_installed,        // enabled, but no usable package with this id
    incompatible_game,    // `game` range does not contain this OpenA4 version
    incompatible_api,     // Lua API MAJOR differs or REVISION is newer than this build's
    wrong_edition,        // `editions` does not list the player's edition
    missing_dependency,   // a required dependency is not installed
    dependency_disabled,  // a required dependency is installed but not enabled
    dependency_version,   // a dependency (required, or optional and loaded) is outside its version range
    dependency_excluded,  // a required dependency is excluded itself
    conflict,             // declares a conflict with a loaded mod in the conflict range
    cycle,                // on a load-order cycle
};

[[nodiscard]] std::string_view to_string(ExclusionReason reason) noexcept;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ResolveRequest {
    Semver game_version{};
    ApiVersion api = kSupportedApi;
    std::string edition{};                              // "" = do not check `editions`
    std::optional<std::vector<std::string>> enabled{};  // player's order; nullopt = all installed, by id
};

struct LoadedMod {
    const Package* package = nullptr;
    std::string id{};
    std::vector<std::string> missing_optional{};  // optional dependencies that are not loaded
};

struct ExcludedMod {
    std::string id{};
    std::string version{};         // "" when not installed
    std::filesystem::path file{};  // empty when not installed
    ExclusionReason reason = ExclusionReason::disabled;
    std::string detail{};  // with the values: ranges, versions, the cycle, the dependency's own reason
    // "missing dependency: needs 'base_lib' >=1.2.0, which is not installed"
    [[nodiscard]] std::string to_string() const;
};

struct Resolution {
    std::vector<LoadedMod> load_order{};
    std::vector<ExcludedMod> excluded{};  // sorted by id

    [[nodiscard]] const ExcludedMod* find_excluded(std::string_view id) const noexcept;
    [[nodiscard]] std::vector<std::string> load_order_ids() const;
};
// NOLINTEND(readability-redundant-member-init)

// `available`: usable packages with unique ids (Catalog::available()). Never throws for bad input.
[[nodiscard]] Resolution resolve(std::span<const Package* const> available, const ResolveRequest& request);

}  // namespace oa4::mods
