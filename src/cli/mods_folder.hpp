#pragma once
// The player's mods folder for CLI commands (mod list, support-bundle): where it is. Its contents for a
// support bundle: oa4::mods::installed_mods_info (mod_setup.hpp).
#include <filesystem>

namespace oa4::cli {

// The mods folder of the per-user data folder (ADR 0012), as oa4::app::resolve_user_dirs finds it (the CLI does not
// link the app, which pulls in SDL). Portable installs pass --mods-dir <exe dir>/userdata/mods.
[[nodiscard]] std::filesystem::path default_mods_dir();

}  // namespace oa4::cli
