#include "mod_assets.hpp"

#include "data_set.hpp"
#include "oa4/core/log.hpp"

namespace oa4::viewer {

ModAssets::ModAssets(const std::filesystem::path& data_root, const std::filesystem::path& mods_dir,
                     const std::optional<std::vector<std::string>>& enabled, const std::string& lang)
    : mods_(mods_dir, {.edition = {}, .enabled = enabled}), replacements_(vfs_) {
    OA4_LOG_SCOPE("ModAssets", "data={} mods={} lang={}", data_root.string(), mods_dir.string(), lang);
    vfs_.mount(std::make_shared<content::DataLayer>(data_root));
    mods_.mount(vfs_, content::kCosmeticContent);
    texts_ = mods::ModTexts::load(vfs_, lang);
}

std::string text_language(const DataSet& data) {
    for (const AssetFile& f : data.files()) {
        if (f.edition.starts_with("de")) {
            return "de";
        }
    }
    return data.find("LIESMICH.TXT") != nullptr ? "de" : "en";
}

std::unique_ptr<ModAssets> make_mod_assets(const DataSet& data, const std::filesystem::path& mods_dir,
                                           const std::vector<std::string>& enable) {
    if (mods_dir.empty()) {
        return nullptr;
    }
    std::optional<std::vector<std::string>> enabled;
    if (!enable.empty()) {
        enabled = enable;
    }
    return std::make_unique<ModAssets>(data.root(), mods_dir, enabled, text_language(data));
}

std::size_t ModAssets::rejected() const noexcept {
    return replacements_.rejections().size() + texts_.rejections().size();
}

}  // namespace oa4::viewer
