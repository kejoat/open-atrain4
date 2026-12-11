// map info <folder> [--exe <_.EXE>] [--tv <TV.DAT>] [--cell x,y] [--rotate]: summary of a map/save folder.
// map render ...: see map_render.cpp.
#include <array>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "args.hpp"
#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/world/exe_tables.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::cli {
int run_map_render(const Context& ctx);    // map_render.cpp
int run_map_validate(const Context& ctx);  // map_validate.cpp
int run_map_rules(const Context& ctx);     // map_validate.cpp
int run_map_export(const Context& ctx);    // map_export.cpp
int run_map_dosbox(const Context& ctx);    // map_export.cpp
int run_map_edit(const Context& ctx);      // map_edit.cpp
int run_map_generate(const Context& ctx);  // map_generate.cpp
}  // namespace oa4::cli

namespace {

using oa4::world::MapData;

constexpr std::string_view kUsage =
    "usage: map info <folder> [--exe <_.EXE>] [--tv <TV.DAT>] [--cell x,y] [--rotate]\n"
    "       map validate <folder|package> [--exe <_.EXE>] [--quiet] [--folder <maps folder>] [--days N]\n"
    "                    (exit code 1 = format errors or a failed smoke run; --days N needs --exe)\n"
    "       map rules  (the validator rule catalogue as markdown)\n"
    "       map render <folder> --exe <_.EXE> --out <file.png> [options]  (see: map render --help)\n"
    "       map export <folder|package> --as map|save|package [--out <path>] [--force] [--zip] [--exe <_.EXE>]\n"
    "                  [--id <mod id>] [--version <x.y.z>] [--author <name>] [--license <id>] [--folder <name>]\n"
    "       map dosbox <map folder> --drive-c <DOSBox drive C> --slot <1..10> [--force] [--backup] [--save-slot "
    "<1..10>]\n"
    "       map dosbox --list --drive-c <DOSBox drive C>   (slots, state, profile)\n"
    "       map generate [--params <file|inline JSON>] [--seed N] [--slot 1..10] [--name NAME] --out <folder> "
    "[--force]\n"
    "                    [--drive-c <DOSBox drive C> [--replace-slot] [--backup] [--save-slot <1..10>]]\n"
    "  --exe    the game's _.EXE (German CD build): enables variant resolution for --cell\n"
    "  --tv      TV.DAT for sprite mirroring (default: next to --exe, if present)\n"
    "  --cell    list the sprites of cell x,y (raw ids; resolved ids with --exe)\n"
    "  --rotate  address the map with the 180 degree view rotation\n";

std::optional<std::pair<int, int>> parse_cell(const std::string& text) {
    const std::size_t comma = text.find(',');
    if (comma == std::string::npos) {
        return std::nullopt;
    }
    int x = 0;
    int y = 0;
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto rx = std::from_chars(begin, begin + comma, x);
    const auto ry = std::from_chars(begin + comma + 1, end, y);
    if (rx.ec != std::errc{} || rx.ptr != begin + comma || ry.ec != std::errc{} || ry.ptr != end) {
        return std::nullopt;
    }
    return std::pair{x, y};
}

std::string source_name(oa4::world::SpriteSource s) {
    return s == oa4::world::SpriteSource::cell_type ? "type " : "track";
}

int run(const oa4::cli::Context& ctx) {
    if (!ctx.args.empty() && ctx.args[0] == "render") {
        return oa4::cli::run_map_render(ctx);
    }
    if (!ctx.args.empty() && ctx.args[0] == "validate") {
        return oa4::cli::run_map_validate(ctx);
    }
    if (!ctx.args.empty() && ctx.args[0] == "export") {
        return oa4::cli::run_map_export(ctx);
    }
    if (!ctx.args.empty() && ctx.args[0] == "dosbox") {
        return oa4::cli::run_map_dosbox(ctx);
    }
    if (!ctx.args.empty() && ctx.args[0] == "edit") {
        return oa4::cli::run_map_edit(ctx);
    }
    if (!ctx.args.empty() && ctx.args[0] == "generate") {
        return oa4::cli::run_map_generate(ctx);
    }
    if (!ctx.args.empty() && ctx.args[0] == "rules") {
        return oa4::cli::run_map_rules(ctx);
    }
    std::string error;
    constexpr std::array<std::string_view, 3> kValues{"--exe", "--tv", "--cell"};
    constexpr std::array<std::string_view, 1> kFlags{"--rotate"};
    const auto args = oa4::cli::parse_args(ctx.args, kValues, kFlags, error);
    if (!args || args->positional.size() != 2 || args->positional[0] != "info") {
        OA4_LOG_ERROR("cli", "map: {}", error.empty() ? "expected: info <folder>" : error);
        static_cast<void>(std::fwrite(kUsage.data(), 1, kUsage.size(), stderr));
        return oa4::cli::kExitUsage;
    }
    const std::filesystem::path folder(args->positional[1]);
    OA4_LOG_SCOPE("MapCommand", "folder={}", folder.string());

    std::optional<std::pair<int, int>> cell;
    if (const auto text = args->value("--cell")) {
        cell = parse_cell(*text);
        if (!cell) {
            OA4_LOG_ERROR("cli", "map: --cell expects x,y (got '{}')", *text);
            return oa4::cli::kExitUsage;
        }
    }

    MapData map = MapData::load(folder);
    map.set_rotated(args->has("--rotate"));
    const oa4::world::MapInfo info = map.info();
    oa4::cli::out(std::format("{}: name '{}', date {:04}-{:02}-{:02} {:02}:00\n", folder.string(), info.name, info.year,
                              info.month, info.day, info.hour));

    const std::vector<std::size_t> histogram = map.type_histogram();
    std::size_t kinds = 0;
    for (const std::size_t n : histogram) {
        kinds += n != 0 ? 1 : 0;
    }
    oa4::cli::out(std::format("cell types in use: {} of {}\n", kinds, histogram.size()));
    for (std::size_t type = 0; type < histogram.size(); ++type) {
        if (histogram[type] != 0) {
            oa4::cli::out(std::format("  type {:4} (0x{:03x}): {:5} cells\n", type, type, histogram[type]));
        }
    }

    if (!cell) {
        return oa4::cli::kExitOk;
    }
    const auto [x, y] = *cell;
    oa4::cli::out(
        std::format("cell ({}, {}): type {}, track entry {}, MR 0x{:04x}, height level {} quarter {} flags {}\n", x, y,
                    map.cell_type(x, y), map.track_entry(x, y), map.mr_word(x, y), map.height_level(x, y),
                    map.height_quarter(x, y), map.height_flags(x, y)));

    std::optional<oa4::world::SpriteResolver> resolver;
    if (const auto exe = args->value("--exe")) {
        oa4::world::GameTables tables = oa4::world::read_exe_tables(oa4::formats::FileSource(*exe));
        std::vector<std::uint8_t> tv;
        std::filesystem::path tv_path = args->value("--tv").value_or("");
        if (tv_path.empty()) {
            tv_path = std::filesystem::path(*exe).parent_path() / "TV.DAT";
        }
        std::error_code ec;
        if (std::filesystem::is_regular_file(tv_path, ec)) {
            const oa4::formats::FileSource source(tv_path);
            tv = source.read_vector(0, static_cast<std::size_t>(source.size()));
        } else {
            OA4_LOG_WARN("cli", "map: no TV.DAT at '{}', sprites are not mirrored", tv_path.string());
        }
        resolver.emplace(std::move(tables), std::move(tv));
    }

    if (resolver) {
        for (const auto& s : map.resolved_sprites_at(x, y, *resolver)) {
            oa4::cli::out(std::format("  level {:2} {}  id 0x{:02x} -> {}0x{:03x}\n", s.level, source_name(s.source),
                                      s.stored_id, s.sprite.mirrored ? "mirrored " : "", s.sprite.id));
        }
    } else {
        for (const auto& s : map.sprites_at(x, y)) {
            oa4::cli::out(std::format("  level {:2} {}  id 0x{:02x}\n", s.level, source_name(s.source), s.id));
        }
    }
    return oa4::cli::kExitOk;
}

const oa4::cli::Registration kRegistration{
    {"map", "info|validate|rules|render|edit|generate|export|dosbox [folder] [options]",
     "map folder summary (info), validator (validate, rules), full-size map view as PNG (render), writers (export: "
     "MAPnn, scenario save, mod package; dosbox: copy into a DOSBox slot), editor scripts (edit)",
     &run}};

}  // namespace
