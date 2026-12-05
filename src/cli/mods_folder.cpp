#include "mods_folder.hpp"

#include <cstdlib>
#include <memory>
#include <string>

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

}  // namespace oa4::cli
