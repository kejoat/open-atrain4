// map generate [--params <file|inline JSON>] [--seed N] [--slot 1..10] [--name NAME] --out <folder> [--exe <_.EXE>]
//              [--force]: generates a random map (docs/design/random-map-generator.md) and saves it as an editor map
//              folder (the same files as `map edit`). --drive-c <DOSBox drive C> also copies it into the slot --slot
//              (MAPnn; an own map there is replaced only with --replace-slot, --backup saves it first, --save-slot
//              <1..10> adds the scenario as SAVnn for start cash and date). --seed, --slot and --name override the
//              parameter set; without a seed one is drawn and printed, so the run can be repeated. The result passes
//              `map validate`.
// Exit code 0 = saved, 1 = generation or saving failed, 2 = usage or invalid parameters, 3 = a file cannot be read.
#include <array>
#include <charconv>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include "args.hpp"
#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/export.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/preview.hpp"
#include "oa4/world/exe_tables.hpp"

namespace oa4::cli {

int report_export(const editor::ExportResult& r);  // map_export.cpp

namespace {

constexpr std::string_view kUsage =
    "usage: map generate [--params <file|inline JSON>] [--seed N] [--slot 1..10] [--name NAME] --out <folder> "
    "[--exe <_.EXE>] [--force] [--drive-c <DOSBox drive C> [--replace-slot] [--backup] [--save-slot 1..10]]";

template <class T>
bool parse_number(const std::string& text, T& out) {
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
    return ec == std::errc{} && ptr == text.data() + text.size();
}

}  // namespace

int run_map_generate(const Context& ctx) {
    std::string error;
    constexpr std::array<std::string_view, 8> kValues{"--params", "--seed", "--slot",    "--name",
                                                      "--out",    "--exe",  "--drive-c", "--save-slot"};
    constexpr std::array<std::string_view, 3> kFlags{"--force", "--replace-slot", "--backup"};
    const auto args = parse_args(ctx.args, kValues, kFlags, error);
    // positional[0] is the subcommand name itself ("generate").
    if (!args || args->positional.size() != 1 || !args->value("--out")) {
        OA4_LOG_ERROR("cli", "map generate: {} ({})",
                      error.empty() ? "expected --out <folder> and no other positional argument" : error, kUsage);
        return kExitUsage;
    }
    const std::filesystem::path out_dir(*args->value("--out"));
    OA4_LOG_SCOPE("MapGenerate", "out={}", log::path_str(out_dir));

    // Parameter set: inline JSON when it starts with '{', otherwise a file.
    std::string text = "{}";
    if (const auto source = args->value("--params")) {
        const std::size_t first = source->find_first_not_of(" \t\r\n");
        if (first != std::string::npos && (*source)[first] == '{') {
            text = *source;
        } else {
            std::ifstream in{std::filesystem::path(*source), std::ios::binary};
            if (!in) {
                OA4_LOG_ERROR("cli", "map generate: cannot read the parameter file {}", *source);
                return kExitSource;
            }
            text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
    }
    mapgen::ParseResult parsed = mapgen::from_json_text(text);
    mapgen::Params& params = parsed.params;
    std::vector<std::string> errors = std::move(parsed.errors);
    if (const auto v = args->value("--seed")) {
        std::uint64_t seed = 0;
        if (parse_number(*v, seed)) {
            params.seed = seed;
        } else {
            errors.push_back(std::format("--seed: '{}' is not an unsigned 64-bit integer", *v));
        }
    }
    if (const auto v = args->value("--slot")) {
        if (!parse_number(*v, params.slot)) {
            errors.push_back(std::format("--slot: '{}' is not a number", *v));
        }
    }
    if (const auto v = args->value("--name")) {
        params.name = *v;
    }
    std::optional<unsigned> save_slot;
    if (const auto v = args->value("--save-slot")) {
        unsigned n = 0;
        if (parse_number(*v, n) && n >= 1 && n <= 10 && args->value("--drive-c")) {
            save_slot = n;
        } else {
            errors.push_back(std::format("--save-slot: '{}' is not 1..10, or --drive-c is missing", *v));
        }
    }
    if (errors.empty()) {  // the overrides are checked too; a parse error was reported already
        errors = mapgen::validate(params);
    }
    if (!errors.empty()) {
        for (const std::string& e : errors) {
            OA4_LOG_ERROR("cli", "map generate: {}", e);
        }
        return kExitUsage;
    }
    if (!params.seed) {
        params.seed = mapgen::random_seed();
    }
    out(std::format("seed {}\n", *params.seed));

    std::error_code ec;
    if (std::filesystem::exists(out_dir, ec) && !args->has("--force")) {
        OA4_LOG_ERROR("cli", "map generate: {} exists (--force overwrites it)", log::path_str(out_dir));
        return kExitError;
    }
    editor::Tables tables{};
    if (const auto exe = args->value("--exe")) {
        try {
            tables = editor::tables_from_game(world::read_exe_tables(formats::FileSource(*exe)));
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("cli", "map generate: cannot read the tables of {}: {}", *exe, e.what());
            return kExitSource;
        }
    }
    try {
        const auto doc = mapgen::generate(params, tables);
        const save::IoReport report = doc->save(out_dir);
        if (!report.ok()) {
            OA4_LOG_ERROR("cli", "map generate: saving {} failed: {}", log::path_str(out_dir), report.summary());
            return kExitError;
        }
        mapgen::write_preview(*doc, out_dir);  // THUMB.PNG for the Own maps list and the editor dialog
        out(std::format("map '{}' state {}\nsaved {}\n", doc->display_name(), doc->state_hash(),
                        log::path_str(out_dir)));
        if (const auto drive = args->value("--drive-c")) {
            // Exported through a scratch folder inside the output folder; removed again.
            const std::filesystem::path staging = out_dir / "dosbox-staging";
            const editor::ExportResult r = editor::export_to_dosbox(*doc, *drive, params.slot, staging,
                                                                    {.validate = {},
                                                                     .replace = args->has("--replace-slot"),
                                                                     .backup = args->has("--backup"),
                                                                     .save_slot = save_slot});
            std::filesystem::remove_all(staging, ec);
            return report_export(r);
        }
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("cli", "map generate: {}", e.what());
        return kExitError;
    }
    return kExitOk;
}

}  // namespace oa4::cli
