#pragma once
// The player's mods folder for CLI commands (mod list, support-bundle): where it is and what it holds.
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "oa4/mods/package.hpp"

namespace oa4::cli {

// The mods folder of the per-user data folder (ADR 0012), as oa4::app::resolve_user_dirs finds it (the CLI does not
// link the app, which pulls in SDL). Portable installs pass --mods-dir <exe dir>/userdata/mods.
[[nodiscard]] std::filesystem::path default_mods_dir();

// Key/value lines for a support bundle's [app info] (M8.12): "mods.folder" and one "mods.installed[n]" per package:
// "<id> <version> sha256:<hash> (on, load order n | off | excluded: <reason> | error: <reason> | shadowed: ...)",
// every installed mod counting as enabled (the CLI does not read the player's settings). A missing folder gives
// "mods.installed: (none)".
[[nodiscard]] std::vector<std::pair<std::string, std::string>> installed_mods_info(
    const std::filesystem::path& dir, const mods::OriginalFiles* originals);

}  // namespace oa4::cli
