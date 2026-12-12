// map export <folder> --as map|save|package [--out <path>] ...: the editor's writers (roadmap M9.11,
// docs/design/map-editor.md 5.3). The validator must pass; refusals print the reason and the blocking findings.
// map dosbox <map-folder> --drive-c <dir> --slot <1..10> [--force]: copies a written map folder into a DOSBox slot
// C:\INFOGRAM\A4\MAPnn (local helper; never writes into the game media). An own map in the slot is replaced only with
// --force, --backup copies it to C:\INFOGRAM\BACKUP first, --save-slot <1..10> also writes the scenario as SAVnn
// (start cash and date), --list shows the ten MAPnn and SAVnn slots of the drive with their state and profile.
// Exit code 0 = written, 1 = refused or failed, 2 = usage, 3 = the source cannot be read.
#include <array>
#include <charconv>
#include <exception>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>

#include "args.hpp"
#include "command.hpp"
#include "edition_db.hpp"
#include "oa4/core/log.hpp"
#include "oa4/editor/autosave.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/export.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/world/exe_tables.hpp"

namespace oa4::cli {

int report_export(const editor::ExportResult& r) {
    for (const editor::Finding& f : r.blocking) {
        const std::string cell = f.has_cell() ? std::format(" ({}, {})", f.x, f.y) : std::string{};
        out(std::format("{}: [{}]{}: {}\n", editor::severity_name(f.severity), f.rule, cell, f.message));
    }
    for (const std::string& n : r.notes) {
        out(std::format("note: {}\n", n));
    }
    out(r.message + "\n");
    return r.ok ? kExitOk : kExitError;
}

void print_dosbox_slots(const std::filesystem::path& drive_c) {
    for (const editor::SlotKind kind : {editor::SlotKind::map, editor::SlotKind::save}) {
        for (const editor::DosboxSlot& s : editor::list_dosbox_slots(drive_c, kind)) {
            const char* state = s.state == editor::SlotState::empty
                                    ? "free"
                                    : (s.state == editor::SlotState::own ? "own map" : "original (kept)");
            const std::string leaf = std::format("{}{:02}", kind == editor::SlotKind::map ? "MAP" : "SAV", s.slot);
            out(std::format("{}  {:<16} {}{}\n", leaf, state, s.name,
                            kind == editor::SlotKind::map ? std::format("  (profile {})", s.profile) : std::string{}));
        }
    }
}

namespace {

std::optional<unsigned> parse_slot(const std::string& text) {
    unsigned v = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
    if (ec != std::errc{} || ptr != text.data() + text.size() || v < 1 || v > 10) {
        return std::nullopt;
    }
    return v;
}

}  // namespace

int run_map_export(const Context& ctx) {
    std::string error;
    constexpr std::array<std::string_view, 9> kValues{"--as",     "--out",     "--exe",    "--id",      "--version",
                                                      "--author", "--license", "--folder", "--editions"};
    constexpr std::array<std::string_view, 2> kFlags{"--force", "--zip"};
    const auto args = parse_args(ctx.args, kValues, kFlags, error);
    const std::string as = args ? args->value("--as").value_or("") : std::string{};
    if (!args || args->positional.size() != 2 || (as != "map" && as != "save" && as != "package")) {
        OA4_LOG_ERROR("cli",
                      "map export: {} (usage: map export <folder|package> --as map|save|package [--out <path>] "
                      "[--exe <_.EXE>] [--force] [--zip] [--id <mod id>] [--version <x.y.z>] [--author <name>] "
                      "[--license <id>] [--folder <maps folder>] [--editions <dir>])",
                      error.empty() ? "expected one source and --as map|save|package" : error);
        return kExitUsage;
    }
    const std::filesystem::path source(args->positional[1]);
    OA4_LOG_SCOPE("MapExport", "source={} as={}", log::path_str(source), as);

    editor::Tables tables{};
    editor::ExportOptions options{.validate = {}, .overwrite = args->has("--force")};
    if (const auto exe = args->value("--exe")) {
        try {
            tables = editor::tables_from_game(world::read_exe_tables(formats::FileSource(*exe)));
            options.validate.track_kinds = true;
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("cli", "map export: cannot read the tables of {}: {}", *exe, e.what());
            return kExitSource;
        }
    }
    const auto originals = mods::OriginalFiles::from(load_edition_db(*args));
    std::unique_ptr<editor::Document> doc;
    try {
        if (editor::looks_like_package(source)) {
            doc = editor::import_package_map(source, args->value("--folder").value_or(""), tables, originals);
        } else {
            save::IoReport io;
            doc = editor::Document::open(source, tables, io);
        }
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("cli", "map export: {}", e.what());
        return kExitSource;
    }

    if (as == "map") {
        const std::filesystem::path out_dir =
            args->value("--out").value_or(std::format("MAP{:02}", doc->av().scenario()));
        return report_export(editor::export_map(*doc, out_dir, options));
    }
    if (as == "save") {
        return report_export(editor::export_scenario_save(*doc, args->value("--out").value_or("SAV01"), options));
    }
    editor::PackageSettings s;
    s.mod_id = args->value("--id").value_or("");
    s.version = args->value("--version").value_or("1.0.0");
    s.author = args->value("--author").value_or("");
    s.license = args->value("--license").value_or("");
    s.folder = editor::looks_like_package(source) ? std::string{} : args->value("--folder").value_or("");
    std::filesystem::path out_path = args->value("--out").value_or(editor::folder_name(doc->name()));
    s.zip = args->has("--zip") || out_path.extension() == ".zip";
    if (s.zip && out_path.extension() != ".zip") {
        out_path += ".zip";
    }
    return report_export(editor::export_package(*doc, out_path, s, originals, options));
}

// GCC 13 -O2 flags the guarded std::optional<unsigned> payload as maybe-uninitialized (false positive; value_or and
// copies did not help), and the Linux package job builds with -Werror.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
int run_map_dosbox(const Context& ctx) {
    std::string error;
    constexpr std::array<std::string_view, 3> kValues{"--drive-c", "--slot", "--save-slot"};
    constexpr std::array<std::string_view, 3> kFlags{"--force", "--backup", "--list"};
    const auto args = parse_args(ctx.args, kValues, kFlags, error);
    constexpr std::string_view usage =
        "usage: map dosbox <map folder> --drive-c <DOSBox drive C folder> --slot <1..10> [--force] [--backup] "
        "[--save-slot <1..10>]  |  map dosbox --list --drive-c <folder>";
    if (args && args->has("--list") && args->value("--drive-c") && args->positional.size() == 1) {
        print_dosbox_slots(*args->value("--drive-c"));
        return kExitOk;
    }
    const auto slot = args ? parse_slot(args->value("--slot").value_or("")) : std::nullopt;
    const auto save_text = args ? args->value("--save-slot") : std::nullopt;
    const auto save_slot = save_text ? parse_slot(*save_text) : std::nullopt;
    if (!args || args->positional.size() != 2 || !args->value("--drive-c") || !slot || (save_text && !save_slot)) {
        OA4_LOG_ERROR("cli", "map dosbox: {} ({})",
                      error.empty() ? "expected one map folder, --drive-c and --slot 1..10 (--save-slot 1..10)" : error,
                      usage);
        return kExitUsage;
    }
    const std::filesystem::path drive_c(*args->value("--drive-c"));
    OA4_LOG_SCOPE("MapDosbox", "map={} drive_c={} slot={} save_slot={}", args->positional[1], log::path_str(drive_c),
                  *slot, save_slot ? static_cast<int>(*save_slot) : 0);
    editor::ExportResult r =
        editor::copy_to_dosbox(args->positional[1], drive_c, *slot, args->has("--force"), args->has("--backup"));
    if (!r.ok || !save_slot) {
        return report_export(r);
    }
    const auto save_no = save_slot.value_or(0U);  // value_or: avoids a false maybe-uninitialized under -O2
    // The SAVnn needs the map as a document (start cash and date come from its OPENA4.JSON).
    try {
        save::IoReport io;
        const auto doc = editor::Document::open(args->positional[1], {}, io);
        const editor::ExportResult sv = editor::export_scenario_save_to_dosbox(
            *doc, drive_c, save_no, {.validate = {}, .overwrite = args->has("--force")}, args->has("--backup"));
        const int map_code = report_export(r);
        const int save_code = report_export(sv);
        return map_code == kExitOk ? save_code : map_code;
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("cli", "map dosbox: the map was copied but the save export failed: {}", e.what());
        return kExitError;
    }
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

}  // namespace oa4::cli
