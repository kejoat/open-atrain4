#include "mods_folder.hpp"

#include <cstdlib>
#include <format>
#include <memory>
#include <system_error>

#include "oa4/core/log.hpp"
#include "oa4/mods/mod_setup.hpp"
#include "oa4/mods/resolver.hpp"

namespace fs = std::filesystem;

namespace oa4::cli {

namespace {

std::string env(const char* name) {
#ifdef _WIN32
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) {
        return {};
    }
    const std::unique_ptr<char, decltype(&std::free)> owner{value, &std::free};
    return std::string{value};
#else
    const char* value = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once at start
    return value == nullptr ? std::string{} : std::string{value};
#endif
}

std::string short_hash(const std::string& hash) {
    return hash.empty() ? std::string{"-"} : "sha256:" + hash.substr(0, 16);
}

}  // namespace

fs::path default_mods_dir() {
#ifdef _WIN32
    if (const auto appdata = env("APPDATA"); !appdata.empty()) {
        return fs::path(appdata) / "OpenA4" / "mods";
    }
#else
    if (const auto xdg = env("XDG_DATA_HOME"); !xdg.empty()) {
        return fs::path(xdg) / "OpenA4" / "mods";
    }
    if (const auto home = env("HOME"); !home.empty()) {
        return fs::path(home) / ".local" / "share" / "OpenA4" / "mods";
    }
#endif
    return fs::path("userdata") / "mods";
}

std::vector<std::pair<std::string, std::string>> installed_mods_info(const fs::path& dir,
                                                                     const mods::OriginalFiles* originals) {
    std::vector<std::pair<std::string, std::string>> out;
    out.emplace_back("mods.folder", log::path_str(dir));
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        out.emplace_back("mods.installed", "(none: no mods folder)");
        return out;
    }
    const mods::Catalog catalog = mods::scan_mods_dir(dir, {.limits = {}, .originals = originals});
    const auto available = catalog.available();
    const mods::Resolution resolution = mods::resolve(available, {.game_version = mods::running_game_version(),
                                                                  .api = mods::kSupportedApi,
                                                                  .edition = {},
                                                                  .enabled = std::nullopt});
    std::size_t n = 0;
    const auto add = [&](const std::string& text) { out.emplace_back(std::format("mods.installed[{}]", ++n), text); };
    std::size_t position = 0;
    for (const mods::LoadedMod& m : resolution.load_order) {
        const mods::Package& p = *m.package;
        add(std::format("{} {} {} ({}; on, load order {})", p.manifest->id, p.manifest->version.to_string(),
                        short_hash(p.hash), log::path_str(p.location.filename()), ++position));
    }
    for (const mods::ExcludedMod& x : resolution.excluded) {
        add(std::format("{} {} - ({}; excluded: {})", x.id, x.version.empty() ? "-" : x.version,
                        x.file.empty() ? std::string{"-"} : log::path_str(x.file.filename()),
                        log::untrusted(x.to_string(), 200)));
    }
    for (const mods::CatalogEntry& e : catalog.entries) {
        if (e.status == mods::PackageStatus::ok) {
            continue;
        }
        const mods::Package& p = e.package;
        const std::string reason =
            e.status == mods::PackageStatus::rejected && !p.errors.empty() ? p.errors.front().to_string() : e.reason;
        add(std::format("{} {} {} ({}; {}: {})", p.manifest ? p.manifest->id : std::string{"?"},
                        p.manifest ? p.manifest->version.to_string() : std::string{"-"}, short_hash(p.hash),
                        log::path_str(p.location.filename()),
                        e.status == mods::PackageStatus::rejected ? "error" : "shadowed", log::untrusted(reason, 200)));
    }
    if (n == 0) {
        out.emplace_back("mods.installed", "(none)");
    }
    return out;
}

}  // namespace oa4::cli
