// map validate <folder> [--exe <_.EXE>] [--quiet]: runs the map validator (docs/design/map-editor.md 4) over a MAPnn
// or SAVnn folder. Exit code 0 = no errors (warnings and info are listed), 1 = errors, 2 = usage, 3 = unreadable.
// map rules: the rule catalogue as a markdown table (the generated part of docs/modding/map-rules.md).
#include <array>
#include <exception>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include "args.hpp"
#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/world/exe_tables.hpp"

namespace oa4::cli {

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
    constexpr std::array<std::string_view, 1> kValues{"--exe"};
    constexpr std::array<std::string_view, 1> kFlags{"--quiet"};
    const auto args = parse_args(ctx.args, kValues, kFlags, error);
    if (!args || args->positional.size() != 2) {
        OA4_LOG_ERROR("cli", "map validate: {} (usage: map validate <folder> [--exe <_.EXE>] [--quiet])",
                      error.empty() ? "expected one folder" : error);
        return kExitUsage;
    }
    const std::filesystem::path folder(args->positional[1]);
    OA4_LOG_SCOPE("MapValidate", "folder={}", folder.string());

    const auto print = [&](const editor::Finding& f) {
        const std::string cell = f.has_cell() ? std::format(" ({}, {})", f.x, f.y) : std::string{};
        out(std::format("{}: {} [{}]{}: {}\n", editor::severity_name(f.severity), folder.string(), f.rule, cell,
                        f.message));
    };

    std::vector<editor::Finding> findings = editor::validate_folder(folder);
    if (editor::count_severity(findings, editor::Severity::error) != 0) {
        for (const auto& f : findings) {
            print(f);
        }
        out(std::format("{}: the folder cannot be loaded: {} errors\n", folder.string(),
                        editor::count_severity(findings, editor::Severity::error)));
        return kExitError;
    }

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
    try {
        save::IoReport report;
        const auto doc = editor::Document::open(folder, tables, report);
        findings = editor::validate(*doc, options);
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("cli", "map validate: {} cannot be opened: {}", folder.string(), e.what());
        return kExitSource;
    }
    const bool quiet = args->has("--quiet");
    for (const auto& f : findings) {
        if (!quiet || f.severity != editor::Severity::info) {
            print(f);
        }
    }
    const unsigned errors = editor::count_severity(findings, editor::Severity::error);
    out(std::format("{}: {} errors, {} warnings, {} info\n", folder.string(), errors,
                    editor::count_severity(findings, editor::Severity::warning),
                    editor::count_severity(findings, editor::Severity::info)));
    return errors == 0 ? kExitOk : kExitError;
}

}  // namespace oa4::cli
