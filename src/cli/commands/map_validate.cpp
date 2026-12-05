// map validate <folder|package> [--exe <_.EXE>] [--quiet] [--folder <maps folder>] [--days N] [--editions <dir>]:
// runs the map validator (docs/design/map-editor.md 4) over a MAPnn or SAVnn folder, or over the maps of a mod package
// (a folder with mod.json or a .zip; --folder picks one map). --days N (needs --exe) adds the headless smoke run:
// the remake's new game and N game days of the transport and economy model (editor::smoke_run).
// Exit code 0 = no errors (warnings and info are listed), 1 = errors or a failed smoke run, 2 = usage, 3 = unreadable.
// map rules: the rule catalogue as a markdown table (the generated part of docs/modding/map-rules.md).
#include <array>
#include <charconv>
#include <exception>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "args.hpp"
#include "command.hpp"
#include "edition_db.hpp"
#include "oa4/core/log.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/export.hpp"
#include "oa4/editor/scenario.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/world/exe_tables.hpp"

namespace oa4::cli {

namespace {

constexpr std::string_view kUsage =
    "usage: map validate <folder|package> [--exe <_.EXE>] [--quiet] [--folder <maps folder>] [--days N] "
    "[--editions <dir>]";

std::optional<unsigned> parse_days(const std::string& text) {
    unsigned v = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
    if (ec != std::errc{} || ptr != text.data() + text.size() || v < 1 || v > 3650) {
        return std::nullopt;
    }
    return v;
}

// Validates one opened document (and runs the smoke run); returns the exit code for it.
int check_document(const editor::Document& doc, const std::string& label, const editor::ValidateOptions& options,
                   bool quiet, std::optional<unsigned> days) {
    const std::vector<editor::Finding> findings = editor::validate(doc, options);
    for (const auto& f : findings) {
        if (!quiet || f.severity != editor::Severity::info) {
            const std::string cell = f.has_cell() ? std::format(" ({}, {})", f.x, f.y) : std::string{};
            out(std::format("{}: {} [{}]{}: {}\n", editor::severity_name(f.severity), label, f.rule, cell, f.message));
        }
    }
    const unsigned errors = editor::count_severity(findings, editor::Severity::error);
    out(std::format("{}: {} errors, {} warnings, {} info\n", label, errors,
                    editor::count_severity(findings, editor::Severity::warning),
                    editor::count_severity(findings, editor::Severity::info)));
    int code = errors == 0 ? kExitOk : kExitError;
    if (days) {
        const editor::SmokeResult r = editor::smoke_run(doc, *days);
        if (r.ok) {
            out(std::format("{}: smoke run ok: {} days, {} moves, {} arrivals, {} boardings, cash {}\n", label, r.days,
                            r.moves, r.arrivals, r.boardings, r.cash));
        } else {
            out(std::format("error: {}: smoke run failed: {}\n", label, r.message));
            code = kExitError;
        }
    }
    return code;
}

}  // namespace

int run_map_rules(const Context& ctx) {
    if (ctx.args.size() > 1) {
        OA4_LOG_ERROR("cli", "map rules: no arguments expected");
        return kExitUsage;
    }
    out(editor::rules_markdown());
    return kExitOk;
}

int run_map_validate(const Context& ctx) {
    std::string error;
    constexpr std::array<std::string_view, 4> kValues{"--exe", "--folder", "--days", "--editions"};
    constexpr std::array<std::string_view, 1> kFlags{"--quiet"};
    const auto args = parse_args(ctx.args, kValues, kFlags, error);
    if (!args || args->positional.size() != 2) {
        OA4_LOG_ERROR("cli", "map validate: {} ({})", error.empty() ? "expected one folder or package" : error, kUsage);
        return kExitUsage;
    }
    std::optional<unsigned> days;
    if (const auto text = args->value("--days")) {
        days = parse_days(*text);
        if (!days || !args->value("--exe")) {
            OA4_LOG_ERROR("cli", "map validate: --days takes 1..3650 and needs --exe (the transport tables) ({})",
                          kUsage);
            return kExitUsage;
        }
    }
    const std::filesystem::path source(args->positional[1]);
    OA4_LOG_SCOPE("MapValidate", "source={} days={}", source.string(), days.value_or(0));

    editor::Tables tables{};
    editor::ValidateOptions options{};
    if (const auto exe = args->value("--exe")) {
        try {
            tables = editor::tables_from_game(world::read_exe_tables(formats::FileSource(*exe)));
            options.track_kinds = true;
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("cli", "map validate: cannot read the tables of {}: {}", *exe, e.what());
            return kExitSource;
        }
    }
    const bool quiet = args->has("--quiet");

    if (editor::looks_like_package(source)) {
        const auto originals = mods::OriginalFiles::from(load_edition_db(*args));
        std::vector<std::string> folders;
        try {
            if (const auto one = args->value("--folder")) {
                folders.push_back(*one);
            } else {
                for (const editor::PackageMap& m : editor::package_maps(source, originals)) {
                    folders.push_back(m.folder);
                }
            }
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("cli", "map validate: {} is not a usable map package: {}", source.string(), e.what());
            return kExitSource;
        }
        if (folders.empty()) {
            OA4_LOG_ERROR("cli", "map validate: the package {} has no maps", source.string());
            return kExitSource;
        }
        int code = kExitOk;
        for (const std::string& folder : folders) {
            const std::string label = std::format("{} maps/{}", source.string(), folder);
            std::unique_ptr<editor::Document> doc;
            try {
                doc = editor::import_package_map(source, folder, tables, originals);
            } catch (const std::exception& e) {
                OA4_LOG_ERROR("cli", "map validate: {} cannot be opened: {}", label, e.what());
                return kExitSource;
            }
            if (check_document(*doc, label, options, quiet, days) != kExitOk) {
                code = kExitError;
            }
        }
        return code;
    }

    const std::vector<editor::Finding> folder_findings = editor::validate_folder(source);
    if (editor::count_severity(folder_findings, editor::Severity::error) != 0) {
        for (const auto& f : folder_findings) {
            out(std::format("{}: {} [{}]: {}\n", editor::severity_name(f.severity), source.string(), f.rule,
                            f.message));
        }
        out(std::format("{}: the folder cannot be loaded: {} errors\n", source.string(),
                        editor::count_severity(folder_findings, editor::Severity::error)));
        return kExitError;
    }
    std::unique_ptr<editor::Document> doc;
    try {
        save::IoReport report;
        doc = editor::Document::open(source, tables, report);
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("cli", "map validate: {} cannot be opened: {}", source.string(), e.what());
        return kExitSource;
    }
    return check_document(*doc, source.string(), options, quiet, days);
}

}  // namespace oa4::cli
