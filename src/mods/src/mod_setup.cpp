#include "oa4/mods/mod_setup.hpp"

#include "oa4/core/log.hpp"
#include "oa4/core/version.hpp"
#include "oa4/mods/vfs_layer.hpp"

namespace oa4::mods {

Semver running_game_version() {
    const auto v = oa4::version();
    return {.major = static_cast<std::uint32_t>(v.major),
            .minor = static_cast<std::uint32_t>(v.minor),
            .patch = static_cast<std::uint32_t>(v.patch),
            .prerelease = {}};
}

LoadedMods::LoadedMods(const std::filesystem::path& mods_dir, const ModLoadOptions& options)
    : originals_(OriginalFiles::from(content::EditionDb::builtin())),
      catalog_(scan_mods_dir(mods_dir, {.limits = {}, .originals = &originals_})) {
    OA4_LOG_SCOPE("LoadedMods", "dir={}", mods_dir.string());
    const auto available = catalog_.available();
    resolution_ = resolve(available, {.game_version = running_game_version(),
                                      .api = kSupportedApi,
                                      .edition = options.edition,
                                      .enabled = options.enabled});
    OA4_LOG_INFO("mods", "{} mod(s) in {}, {} loaded", catalog_.entries.size(), mods_dir.string(),
                 resolution_.load_order.size());
}

void LoadedMods::mount(content::Vfs& vfs, std::uint8_t classes) const {
    mount_mods(vfs, resolution_, classes);
}

}  // namespace oa4::mods
