#pragma once
// Mod packages as layers of the content VFS (M8.5, design docs/design/mod-api.md section 7). Files are read straight
// from the folder or zip and must still match the hash recorded when the package was read (read_package_file).

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/content/vfs.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/mods/resolver.hpp"

namespace oa4::mods {

class PackageLayer final : public content::Layer {
public:
    // Keeps its own copy of the package record (the catalog may go away). The package must be ok().
    explicit PackageLayer(Package package);

    [[nodiscard]] const std::string& id() const noexcept override { return id_; }
    [[nodiscard]] const std::string& label() const noexcept override { return label_; }
    [[nodiscard]] const std::vector<std::string>& files() const noexcept override { return files_; }
    [[nodiscard]] std::optional<std::string> read(std::string_view path, std::vector<std::uint8_t>& out) const override;
    [[nodiscard]] const Package& package() const noexcept { return package_; }

private:
    Package package_;
    std::string id_;
    std::string label_;
    std::vector<std::string> files_;
};

// Mounts the loaded mods of `resolution` on top of `vfs`, in load order, for the content `classes` (D3: the player's
// current selection for kCosmeticContent, the mods recorded for the game for kGameContent).
void mount_mods(content::Vfs& vfs, const Resolution& resolution, std::uint8_t classes = content::kAllContent);

}  // namespace oa4::mods
