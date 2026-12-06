#include "oa4/mods/mod_setup.hpp"

#include <format>
#include <system_error>

#include "oa4/core/log.hpp"
#include "oa4/core/version.hpp"
#include "oa4/mods/vfs_layer.hpp"

namespace oa4::mods {

namespace {

std::string short_hash(const std::string& hash) {
    return hash.empty() ? std::string{"-"} : "sha256:" + hash.substr(0, 16);
}

}  // namespace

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

std::vector<std::pair<std::string, std::string>> installed_mods_info(
    const std::filesystem::path& dir, const OriginalFiles* originals,
    const std::optional<std::vector<std::string>>& enabled) {
    namespace fs = std::filesystem;
    std::vector<std::pair<std::string, std::string>> out;
    out.emplace_back("mods.folder", log::path_str(dir));
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        out.emplace_back("mods.installed", "(none: no mods folder)");
        return out;
    }
    const Catalog catalog = scan_mods_dir(dir, {.limits = {}, .originals = originals});
    const auto available = catalog.available();
    const Resolution resolution = resolve(
        available, {.game_version = running_game_version(), .api = kSupportedApi, .edition = {}, .enabled = enabled});
    std::size_t n = 0;
    const auto add = [&](const std::string& text) { out.emplace_back(std::format("mods.installed[{}]", ++n), text); };
    std::size_t position = 0;
    for (const LoadedMod& m : resolution.load_order) {
        const Package& p = *m.package;
        add(std::format("{} {} {} ({}; on, load order {})", p.manifest->id, p.manifest->version.to_string(),
                        short_hash(p.hash), printable_path(log::path_str(p.location.filename())), ++position));
    }
    for (const ExcludedMod& x : resolution.excluded) {
        add(std::format("{} {} - ({}; excluded: {})", x.id, x.version.empty() ? "-" : x.version,
                        x.file.empty() ? std::string{"-"} : printable_path(log::path_str(x.file.filename())),
                        log::untrusted(x.to_string(), 200)));
    }
    for (const CatalogEntry& e : catalog.entries) {
        if (e.status == PackageStatus::ok) {
            continue;
        }
        const Package& p = e.package;
        const std::string reason =
            e.status == PackageStatus::rejected && !p.errors.empty() ? p.errors.front().to_string() : e.reason;
        add(std::format("{} {} {} ({}; {}: {})", p.manifest ? p.manifest->id : std::string{"?"},
                        p.manifest ? p.manifest->version.to_string() : std::string{"-"}, short_hash(p.hash),
                        printable_path(log::path_str(p.location.filename())),
                        e.status == PackageStatus::rejected ? "error" : "shadowed", log::untrusted(reason, 200)));
    }
    if (n == 0) {
        out.emplace_back("mods.installed", "(none)");
    }
    return out;
}

}  // namespace oa4::mods
