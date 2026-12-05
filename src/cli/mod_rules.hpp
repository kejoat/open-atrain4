#pragma once
// Rule patches of the mods folder for CLI commands (M8.6): `--mods-dir <dir>` (with `--enable <id>`..., `--edition
// <id>`, `--editions <dir>`) resolves the mods like `mod list` and merges their rules/*.json over a RuleSet. Without
// --mods-dir no mod is loaded (a plain run stays vanilla and reproducible).
#include <filesystem>
#include <format>
#include <string>

#include "args.hpp"
#include "edition_db.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/version.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/mods/resolver.hpp"
#include "oa4/mods/rule_patch.hpp"
#include "oa4/sim/rule_set.hpp"

namespace oa4::cli {

inline mods::Semver game_semver() {
    const auto v = version();
    return {.major = static_cast<std::uint32_t>(v.major),
            .minor = static_cast<std::uint32_t>(v.minor),
            .patch = static_cast<std::uint32_t>(v.patch),
            .prerelease = {}};
}

// Patches `set` with the rule files of the resolved mods; returns the report (empty without --mods-dir).
inline mods::RulePatchReport patch_rules_from_mods(const ParsedArgs& args, sim::RuleSet& set) {
    const auto dir = args.value("--mods-dir");
    if (!dir) {
        return {};
    }
    const auto originals = mods::OriginalFiles::from(load_edition_db(args));
    const auto catalog = mods::scan_mods_dir(std::filesystem::path(*dir), {.limits = {}, .originals = &originals});
    const auto available = catalog.available();
    mods::ResolveRequest request{.game_version = game_semver(),
                                 .api = mods::kSupportedApi,
                                 .edition = args.value("--edition").value_or(""),
                                 .enabled = {}};
    if (const auto order = args.all("--enable"); !order.empty()) {
        request.enabled = order;
    }
    const auto resolution = mods::resolve(available, request);
    return mods::apply_rule_patches(set, resolution.load_order);
}

// One summary line for the log and the run output.
inline std::string rule_patch_summary(const mods::RulePatchReport& r) {
    return std::format("rule patches: {} file(s) applied, {} key(s) set, {} file(s) rejected, {} conflict(s)",
                       r.files_applied, r.keys_set, r.rejected_files.size(), r.conflicts.size());
}

}  // namespace oa4::cli
