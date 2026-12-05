// mod validate <folder|zip>: checks the mod.json of a mod package (design docs/design/mod-api.md section 8).
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <format>
#include <string>
#include <system_error>

#include "args.hpp"
#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/mods/manifest.hpp"

namespace {

bool has_zip_extension(const std::filesystem::path& path) {
    auto ext = path.extension().string();
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".zip";
}

int validate(const std::filesystem::path& path) {
    std::error_code ec;
    if (has_zip_extension(path) && std::filesystem::is_regular_file(path, ec)) {
        OA4_LOG_ERROR(
            "cli",
            "mod validate: {} is a zip package; zip files are not supported until M8.4 (unpack it to a folder "
            "and validate the folder)",
            oa4::log::path_str(path));
        return oa4::cli::kExitUsage;
    }
    const bool is_dir = std::filesystem::is_directory(path, ec);
    const auto file = is_dir ? path / "mod.json" : path;
    if (!std::filesystem::is_regular_file(file, ec)) {
        OA4_LOG_ERROR("cli", "mod validate: {} not found (expected a folder with a mod.json)",
                      oa4::log::path_str(file));
        return oa4::cli::kExitUsage;
    }
    const auto result = oa4::mods::load_manifest_file(file);
    if (!result.ok()) {
        std::string text;
        for (const auto& error : result.errors) {
            text += std::format("{} {}\n", file.filename().string(), error.to_string());
        }
        oa4::cli::out(text);
        oa4::cli::out(std::format("{}: {} error(s)\n", oa4::log::path_str(file), result.errors.size()));
        return oa4::cli::kExitError;
    }
    const auto& m = *result.manifest;
    oa4::cli::out(std::format("{}: OK, mod '{}' version {} ({} dependencies, {} settings)\n", oa4::log::path_str(file),
                              m.id, m.version.to_string(), m.dependencies.size(), m.settings.size()));
    return oa4::cli::kExitOk;
}

int run(const oa4::cli::Context& ctx) {
    if (ctx.args.size() != 2 || ctx.args[0] != "validate") {
        OA4_LOG_ERROR("cli", "mod: usage: mod validate <folder|zip>");
        return oa4::cli::kExitUsage;
    }
    return validate(std::filesystem::path(ctx.args[1]));
}

const oa4::cli::Registration kRegistration{
    {.name = "mod",
     .arguments = "validate <folder|zip>",
     .summary = "check a mod's mod.json; exit 1 on errors (one per line with JSON pointer), 2 if not readable",
     .run = &run}};

}  // namespace
