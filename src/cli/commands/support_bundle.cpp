// support-bundle <out-dir> [file...] [--mods-dir <dir>] [--editions <dir>]: collects logs, crash reports and extra
// files for a bug report. The manifest's [app info] also lists the installed mods of the mods folder (default: the
// per-user one) with version, package hash and state (M8.12), as a running game lists the game's mods.
#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "args.hpp"
#include "command.hpp"
#include "edition_db.hpp"
#include "mods_folder.hpp"
#include "oa4/core/crash.hpp"
#include "oa4/core/log.hpp"
#include "oa4/mods/mod_setup.hpp"
#include "oa4/mods/package.hpp"

namespace {

int run(const oa4::cli::Context& ctx) {
    constexpr std::string_view kUsage = "usage: support-bundle <out-dir> [file...] [--mods-dir <dir>]";
    constexpr std::array<std::string_view, 2> kValues{"--mods-dir", "--editions"};
    std::string error;
    const auto args = oa4::cli::parse_args(ctx.args, kValues, {}, error);
    if (!args || args->positional.empty()) {
        OA4_LOG_ERROR("cli", "support-bundle: {} ({})", error.empty() ? "missing output folder" : error, kUsage);
        return oa4::cli::kExitUsage;
    }
    const std::filesystem::path out_dir{args->positional[0]};
    std::vector<std::filesystem::path> extra;
    for (std::size_t i = 1; i < args->positional.size(); ++i) {
        extra.emplace_back(args->positional[i]);
    }
    const std::filesystem::path mods_dir =
        args->value("--mods-dir") ? std::filesystem::path(*args->value("--mods-dir")) : oa4::cli::default_mods_dir();
    const auto originals = oa4::mods::OriginalFiles::from(oa4::cli::load_edition_db(*args));
    const oa4::crash::AppInfo mods = oa4::mods::installed_mods_info(mods_dir, &originals);
    const auto folder = oa4::crash::write_support_bundle(out_dir, extra, nullptr, mods);
    if (folder.empty()) {
        return oa4::cli::kExitError;
    }
    oa4::cli::out(oa4::log::path_str(folder) + "\n");
    return oa4::cli::kExitOk;
}

const oa4::cli::Registration kRegistration{
    {.name = "support-bundle",
     .arguments = "<out-dir> [file...] [--mods-dir <dir>]",
     .summary = "copy logs, crash reports and files into a folder; the manifest lists the installed mods",
     .run = &run}};

}  // namespace
