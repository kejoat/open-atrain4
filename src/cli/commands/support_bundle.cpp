// support-bundle <out-dir> [file...]: collects logs, crash reports and extra files for a bug report.
#include <filesystem>
#include <string>
#include <vector>

#include "command.hpp"
#include "oa4/core/crash.hpp"
#include "oa4/core/log.hpp"

namespace {

int run(const oa4::cli::Context& ctx) {
    if (ctx.args.empty()) {
        OA4_LOG_ERROR("cli", "support-bundle: missing output folder (usage: support-bundle <out-dir> [file...])");
        return oa4::cli::kExitUsage;
    }
    const std::filesystem::path out_dir{ctx.args[0]};
    std::vector<std::filesystem::path> extra;
    for (const auto arg : ctx.args.subspan(1)) {
        extra.emplace_back(arg);
    }
    const auto folder = oa4::crash::write_support_bundle(out_dir, extra);
    return folder.empty() ? oa4::cli::kExitError : oa4::cli::kExitOk;
}

const oa4::cli::Registration kRegistration{{.name = "support-bundle",
                                            .arguments = "<out-dir> [file...]",
                                            .summary = "copy logs, crash reports and files into a folder",
                                            .run = &run}};

}  // namespace
