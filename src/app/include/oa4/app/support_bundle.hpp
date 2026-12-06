#pragma once
// The in-game support bundle (roadmap M8.12 follow-up): Mods > SUPPORT-PAKET / SUPPORT BUNDLE writes the same bundle
// as `openA4-cli support-bundle` (core/crash.hpp: logs, crash reports and minidumps, a manifest with the app info of
// the crash handler, which names the running game's mods, and the installed mods of the mods folder) into
// <user dir>/support/opena4-support-<UTC time>/ and shows the folder in a window in the original's style.
#include <filesystem>
#include <functional>
#include <string>

#include "oa4/app/app_window.hpp"
#include "oa4/app/game_mods.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"

namespace oa4::app {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct SupportBundleResult {
    std::filesystem::path folder{};  // the bundle's folder; empty on failure
    std::string error{};             // why it failed (UTF-8)
};
// NOLINTEND(readability-redundant-member-init)

// The folder the game writes support bundles into.
[[nodiscard]] std::filesystem::path support_dir(const UserDirs& dirs);

// Writes the bundle. `mods` (may be null) gives the original-file guard of the installed set; `choices` the player's
// enabled list for the "mods.installed[n]" lines. Never throws.
[[nodiscard]] SupportBundleResult write_game_support_bundle(const UserDirs& dirs, const GameMods* mods,
                                                            const ModChoices& choices);

// The result window at `at`: where the bundle is (or why it failed), OPEN FOLDER (when `open_folder` is set and the
// bundle was written) and OK.
[[nodiscard]] ModalWindow build_support_bundle_window(
    const SupportBundleResult& result, Language language,
    const std::function<bool(const std::filesystem::path&)>& open_folder, render::Point at);

inline constexpr render::Size kSupportWindowSize{560, 282};
inline constexpr std::int32_t kSupportWindowId = 2093;  // background id (the remake's windows use 2000..)

}  // namespace oa4::app
