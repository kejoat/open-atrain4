#pragma once
// Mods for the asset viewer (M8.5): the data folder as the base layer of a VFS with the loaded mods of a mods folder
// on top (cosmetic content, D3), their asset replacements and texts. The viewer shows the replaced assets so a mod
// author can check them; every rejection is logged (D5) and counted.
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "oa4/content/replacements.hpp"
#include "oa4/content/vfs.hpp"
#include "oa4/mods/mod_setup.hpp"
#include "oa4/mods/mod_texts.hpp"

namespace oa4::viewer {

class DataSet;
class ModAssets;

// The language of the mod texts for a data folder: "de" for a German edition (or a plain folder with LIESMICH.TXT),
// else "en".
[[nodiscard]] std::string text_language(const DataSet& data);

// ModAssets for --mods-dir/--enable, or nullptr without a mods folder.
[[nodiscard]] std::unique_ptr<ModAssets> make_mod_assets(const DataSet& data, const std::filesystem::path& mods_dir,
                                                         const std::vector<std::string>& enable);

class ModAssets {
public:
    // `enabled`: the mods to load in this order; nullopt = every installed mod. `lang`: "de" or "en" for the texts.
    // Throws content::ContentError when `data_root` is not a folder.
    ModAssets(const std::filesystem::path& data_root, const std::filesystem::path& mods_dir,
              const std::optional<std::vector<std::string>>& enabled, const std::string& lang);
    ModAssets(const ModAssets&) = delete;
    ModAssets& operator=(const ModAssets&) = delete;
    ModAssets(ModAssets&&) = delete;
    ModAssets& operator=(ModAssets&&) = delete;
    ~ModAssets() = default;

    [[nodiscard]] const mods::LoadedMods& mods() const noexcept { return mods_; }
    [[nodiscard]] const content::Vfs& vfs() const noexcept { return vfs_; }
    [[nodiscard]] content::Replacements& replacements() noexcept { return replacements_; }
    [[nodiscard]] mods::ModTexts& texts() noexcept { return texts_; }
    // Replacements used and rejected (assets and texts), for the self test.
    [[nodiscard]] std::size_t rejected() const noexcept;

private:
    mods::LoadedMods mods_;
    content::Vfs vfs_;
    content::Replacements replacements_;
    mods::ModTexts texts_;
};

}  // namespace oa4::viewer
