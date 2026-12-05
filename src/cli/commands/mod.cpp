// mod validate <folder|zip>: checks the mod.json of a mod package (design docs/design/mod-api.md section 8).
// mod rules [--markdown] [--exe <_.EXE>]: prints the rule catalogue (RuleSet keys with type, range, vanilla source and
// spec reference, then the fix.* / tweak.* rule options). Without --exe no vanilla values are printed (they come from
// the player's EXE and are never committed); with --exe every key is listed with its value, plus the vanilla rules
// hash. --markdown writes the tables of docs/modding/rules.md.
#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <filesystem>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#include "args.hpp"
#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/mods/manifest.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4/world/exe_tables.hpp"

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

std::string range_text(const oa4::sim::RuleDef& d) {
    return std::format("{}..{}", d.min, d.max);
}

// One row per family (keys that differ only by their index).
std::string catalogue_text(bool markdown) {
    using oa4::sim::RuleSet;
    std::string text;
    if (markdown) {
        text += "| Key | Index | Type | Range | Vanilla source | Spec | Meaning |\n|---|---|---|---|---|---|---|\n";
    }
    std::string_view last;
    for (const oa4::sim::RuleDef& d : RuleSet::catalogue()) {
        if (d.family == last) {
            continue;
        }
        last = d.family;
        if (markdown) {
            text += std::format("| `{}` | {} | {} | {} | {} | {} | {} |\n", d.family, d.index,
                                oa4::sim::to_string(d.type), range_text(d), d.where, d.spec, d.summary);
        } else {
            text += std::format("{:<40} {:<18} {:<5} {:<26} {:<30} {}\n", d.family, d.index,
                                oa4::sim::to_string(d.type), range_text(d), d.where, d.spec);
        }
    }
    return text;
}

std::string options_text(bool markdown) {
    std::string text;
    if (markdown) {
        text += "| Option | Kind | Spec | When on |\n|---|---|---|---|\n";
    }
    for (const oa4::sim::OptionInfo& o : oa4::sim::option_catalogue()) {
        const std::string kind = o.is_switch() ? (o.kind == oa4::sim::OptionKind::fix ? "fix" : "tweak")
                                               : std::format("number {}..{} (with `{}`)", o.min, o.max, o.parent);
        if (markdown) {
            text += std::format("| `{}` | {} | {} | {} |\n", o.id, kind, o.spec, o.summary);
        } else {
            text += std::format("{:<42} {:<6} {:<34} {}\n", o.id, o.is_switch() ? kind : "number", o.spec, o.summary);
        }
    }
    return text;
}

int rules(std::span<const std::string_view> argv) {
    std::string error;
    constexpr std::array<std::string_view, 1> kValues{"--exe"};
    constexpr std::array<std::string_view, 1> kFlags{"--markdown"};
    const auto args = oa4::cli::parse_args(argv, kValues, kFlags, error);
    if (!args || !args->positional.empty()) {
        OA4_LOG_ERROR("cli", "mod rules: {} (usage: mod rules [--markdown] [--exe <_.EXE>])",
                      error.empty() ? "unexpected argument" : error);
        return oa4::cli::kExitUsage;
    }
    const bool markdown = args->has("--markdown");
    const auto exe = args->value("--exe");
    if (!exe) {
        oa4::cli::out(std::format("{}rule catalogue version {}, {} keys\n{}", markdown ? "" : "# ",
                                  oa4::sim::kRulesCatalogueVersion, oa4::sim::RuleSet::catalogue().size(),
                                  markdown ? "\n" : ""));
        oa4::cli::out(catalogue_text(markdown));
        oa4::cli::out(markdown ? "\n" : "\n# rule options\n");
        oa4::cli::out(options_text(markdown));
        return oa4::cli::kExitOk;
    }
    // Vanilla values of the player's own EXE: printed, never stored.
    oa4::world::GameTables tables;
    try {
        tables = oa4::world::read_exe_tables(oa4::formats::FileSource(std::filesystem::path(*exe)));
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("cli", "mod rules: cannot read the tables of {}: {}", *exe, e.what());
        return oa4::cli::kExitSource;
    }
    oa4::sim::transport::Tables tt;
    for (const oa4::world::DgroupWindow& w : tables.transport.windows) {
        tt.load(w.ds, w.bytes);
    }
    oa4::sim::city::CityTables ct;
    for (const oa4::world::DgroupWindow& w : tables.city_windows) {
        ct.load(w.ds, w.bytes);
    }
    if (!tt.fully_loaded() || !ct.fully_loaded()) {
        OA4_LOG_ERROR("cli", "mod rules: the EXE reader did not cover all table ranges of {}", *exe);
        return oa4::cli::kExitError;
    }
    const auto set = oa4::sim::RuleSet::vanilla(&tt, &ct);
    std::string text = std::format("# vanilla rules of {} (catalogue version {})\n# rules hash {}\n", *exe,
                                   oa4::sim::kRulesCatalogueVersion, set.hash({}));
    for (const oa4::sim::RuleDef& d : oa4::sim::RuleSet::catalogue()) {
        text += std::format("{:<44} {:>12}  {:<5} {:<26} {}\n", d.key, set.get(d.key).value_or(0),
                            oa4::sim::to_string(d.type), range_text(d), d.where);
    }
    oa4::cli::out(text);
    return oa4::cli::kExitOk;
}

int run(const oa4::cli::Context& ctx) {
    if (!ctx.args.empty() && ctx.args[0] == "rules") {
        return rules(ctx.args.subspan(1));
    }
    if (ctx.args.size() != 2 || ctx.args[0] != "validate") {
        OA4_LOG_ERROR("cli", "mod: usage: mod validate <folder|zip> | mod rules [--markdown] [--exe <_.EXE>]");
        return oa4::cli::kExitUsage;
    }
    return validate(std::filesystem::path(ctx.args[1]));
}

const oa4::cli::Registration kRegistration{
    {.name = "mod",
     .arguments = "validate <folder|zip> | rules [--markdown] [--exe <_.EXE>]",
     .summary = "validate: check a mod's mod.json (exit 1 on errors, one per line with JSON pointer); rules: print the "
                "rule catalogue and options (vanilla values only with --exe)",
     .run = &run}};

}  // namespace
