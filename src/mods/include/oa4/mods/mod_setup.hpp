#pragma once
// Loading the mods of a mods folder in one step, for the game and the viewer (M8.5): scan the catalog (original-file
// guard against the built-in edition database), resolve the load order and mount the loaded mods on a VFS.
// Until the mod manager (M8.11) stores the player's selection, callers pass `enabled` themselves or load every
// installed mod.

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "oa4/content/edition.hpp"
#include "oa4/content/vfs.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/mods/resolver.hpp"

namespace oa4::mods {

// The running OpenA4 version (core/version.hpp) as a Semver for the resolver.
[[nodiscard]] Semver running_game_version();

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ModLoadOptions {
    std::string edition{};                              // the player's edition; "" = not checked
    std::optional<std::vector<std::string>> enabled{};  // player's order; nullopt = every installed mod
};
// NOLINTEND(readability-redundant-member-init)

// Owns everything the resolution points into; not movable (Resolution holds pointers into the catalog).
class LoadedMods {
public:
    LoadedMods(const std::filesystem::path& mods_dir, const ModLoadOptions& options);
    LoadedMods(const LoadedMods&) = delete;
    LoadedMods& operator=(const LoadedMods&) = delete;
    LoadedMods(LoadedMods&&) = delete;
    LoadedMods& operator=(LoadedMods&&) = delete;
    ~LoadedMods() = default;

    [[nodiscard]] const OriginalFiles& originals() const noexcept { return originals_; }
    [[nodiscard]] const Catalog& catalog() const noexcept { return catalog_; }
    [[nodiscard]] const Resolution& resolution() const noexcept { return resolution_; }

    // Mounts the loaded mods on top of `vfs` (see mount_mods).
    void mount(content::Vfs& vfs, std::uint8_t classes = content::kAllContent) const;

private:
    OriginalFiles originals_;
    Catalog catalog_;
    Resolution resolution_;
};

// Key/value lines for a support bundle's [app info] (M8.12), the same for openA4-cli support-bundle and the game's
// support bundle action: "mods.folder" and one "mods.installed[n]" per package: "<id> <version> sha256:<hash>
// (<file>; on, load order n | excluded: <reason> | error: <reason> | shadowed: ...)". `enabled` is the player's
// selection (nullopt = every installed mod counts as enabled, as in the CLI, which does not read the settings). A
// missing folder gives "mods.installed: (none: no mods folder)".
[[nodiscard]] std::vector<std::pair<std::string, std::string>> installed_mods_info(
    const std::filesystem::path& dir, const OriginalFiles* originals,
    const std::optional<std::vector<std::string>>& enabled = std::nullopt);

}  // namespace oa4::mods
