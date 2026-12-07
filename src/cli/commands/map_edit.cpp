// map edit <folder> | --blank [--profile N] [--name NAME] --script <file> --out <folder> [--exe <_.EXE>] [--force]
//          [--keep-going] [--strictness game_rules|format_only]: runs an editor script on a document and saves it (Save
//          as, E8). Builds test maps for the DOSBox acceptance (roadmap M9.13) and bug reports without the GUI; `map
//          export` then writes the MAPnn folder.
//
// Script: one JSON object per line; empty lines and lines starting with '#' are skipped. Every line is one undo step.
//   {"cmd": "set_map_name", "name": "TEST"}                     any editor or sim command, as in the journal
//   {"tool": "rail", "from": [40, 40], "to": [40, 52], "level": 3}  track drag (rail, road, tunnel_rail, tunnel_road,
//                                                               bridge_rail, bridge_road, monorail; "remove": true)
//   {"tool": "slope", "road": false, "variant": 1, "at": [x, y], "level": 3}
//   {"tool": "station", "bus": false, "type": 1, "at": [x, y], "level": 3}  cursor cell of the station tool
//   {"tool": "stage", "at": [x, y], "level": 3, "expand": true}    EXPAND / REDUCE the station there
//   {"tool": "place", "slot": 0, "at": [x, y], "level": 3}          vehicle placement; "level" optional (vehicle_level)
// "tool" lines follow the editor's tier rule like the GUI tools (editor::tier_refusal): with the default strictness
// "game_rules" EXPAND / REDUCE of a small station is refused; `--strictness format_only` allows REDUCE there (the same
// as the editor's Settings). "cmd" lines are journal commands and are not checked here.
// Exit code 0 = saved, 1 = a line was refused (nothing saved unless --keep-going) or saving failed, 2 = usage,
// 3 = the source or the script cannot be read.
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "args.hpp"
#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/editor/vehicle_tools.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/save/json.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/world/exe_tables.hpp"

namespace oa4::cli {

namespace {

namespace tr = sim::transport;
using editor::Command;
using editor::MapCell;
using editor::SimCommand;

constexpr std::array<std::pair<std::string_view, tr::TrackTool>, 7> kTrackTools{{
    {"rail", tr::TrackTool::rail},
    {"road", tr::TrackTool::road},
    {"tunnel_rail", tr::TrackTool::tunnel_rail},
    {"tunnel_road", tr::TrackTool::tunnel_road},
    {"bridge_rail", tr::TrackTool::bridge_rail},
    {"bridge_road", tr::TrackTool::bridge_road},
    {"monorail", tr::TrackTool::monorail},
}};

std::optional<std::int32_t> int_field(const save::Json& j, std::string_view key) {
    const save::Json* v = j.find(key);
    if (v == nullptr || v->kind() != save::Json::Kind::number) {
        return std::nullopt;
    }
    return static_cast<std::int32_t>(v->as_int(0));
}

bool bool_field(const save::Json& j, std::string_view key) {
    const save::Json* v = j.find(key);
    return v != nullptr && v->as_bool(false);
}

std::optional<MapCell> cell_field(const save::Json& j, std::string_view key) {
    const save::Json* v = j.find(key);
    if (v == nullptr || !v->is_array() || v->items().size() != 2) {
        return std::nullopt;
    }
    return MapCell{static_cast<std::int32_t>(v->items()[0].as_int(-1)),
                   static_cast<std::int32_t>(v->items()[1].as_int(-1))};
}

// The command of a script line, or nullopt with `error` naming the problem.
std::optional<Command> line_command(const editor::Document& doc, const save::Json& j, std::string& error) {
    if (j.find("cmd") != nullptr) {
        return editor::from_json(j, error);
    }
    const save::Json* tool_json = j.find("tool");
    if (tool_json == nullptr || tool_json->kind() != save::Json::Kind::string) {
        error = "expected \"cmd\" or \"tool\"";
        return std::nullopt;
    }
    const std::string& tool = tool_json->as_string();
    const std::optional<std::int32_t> level = int_field(j, "level");
    const std::optional<MapCell> at = cell_field(j, "at");
    for (const auto& [name, kind] : kTrackTools) {
        if (tool == name) {
            const auto from = cell_field(j, "from");
            const auto to = cell_field(j, "to");
            if (!from || !to || !level) {
                error = std::format("tool {} needs \"from\": [x, y], \"to\": [x, y] and \"level\"", tool);
                return std::nullopt;
            }
            return SimCommand{
                editor::track_drag_command(doc.network().tables, kind, bool_field(j, "remove"), *from, *to, *level)};
        }
    }
    if (!at) {
        error = std::format("tool {} needs \"at\": [x, y]", tool);
        return std::nullopt;
    }
    if (tool == "place") {
        const auto slot = int_field(j, "slot");
        if (!slot) {
            error = "tool place needs \"slot\"";
            return std::nullopt;
        }
        return SimCommand{editor::place_command(*slot, *at, level.value_or(editor::vehicle_level(doc.map(), *at, {})))};
    }
    if (!level) {
        error = std::format("tool {} needs \"level\"", tool);
        return std::nullopt;
    }
    if (tool == "slope") {
        return SimCommand{editor::slope_command(bool_field(j, "road"), int_field(j, "variant").value_or(1),
                                                bool_field(j, "remove"), *at, *level)};
    }
    if (tool == "station") {
        return SimCommand{editor::station_command(bool_field(j, "bus"), int_field(j, "type").value_or(0),
                                                  bool_field(j, "remove"), *at, *level)};
    }
    if (tool == "stage") {
        auto stage = editor::stage_command(doc.network(), *at, *level, bool_field(j, "expand"));
        if (!stage) {
            error = std::format("tool stage: no station at ({}, {}) level {}", at->x, at->y, *level);
            return std::nullopt;
        }
        return SimCommand{*stage};
    }
    error = std::format("unknown tool '{}'", tool);
    return std::nullopt;
}

void print_summary(const editor::Document& doc) {
    const tr::Network& net = doc.network();
    std::size_t stations = 0;
    std::size_t stops = 0;
    std::size_t vehicles = 0;
    std::size_t placed = 0;
    for (std::size_t i = 0; i < net.stations.count(); ++i) {
        stations += net.stations.active(i) ? 1U : 0U;
    }
    for (std::size_t i = 0; i < net.bus_stops.count(); ++i) {
        stops += net.bus_stops.active(i) ? 1U : 0U;
    }
    for (const tr::Vehicle& v : net.vehicles) {
        vehicles += v.model != 0 ? 1U : 0U;
        placed += v.on_map() ? 1U : 0U;
    }
    out(std::format("map '{}': {} station(s), {} bus stop(s), {} vehicle(s) bought, {} on the map; state {}\n",
                    doc.display_name(), stations, stops, vehicles, placed, doc.state_hash()));
}

}  // namespace

int run_map_edit(const Context& ctx) {
    std::string error;
    constexpr std::array<std::string_view, 6> kValues{"--script",  "--out",  "--exe",
                                                      "--profile", "--name", "--strictness"};
    constexpr std::array<std::string_view, 3> kFlags{"--blank", "--force", "--keep-going"};
    const auto args = parse_args(ctx.args, kValues, kFlags, error);
    const bool blank = args && args->has("--blank");
    if (!args || args->positional.size() != (blank ? 1U : 2U) || !args->value("--script") || !args->value("--out")) {
        OA4_LOG_ERROR(
            "cli",
            "map edit: {} (usage: map edit <folder> | --blank [--profile 1..10] [--name <name>] --script "
            "<file> --out <folder> [--exe <_.EXE>] [--force] [--keep-going] [--strictness game_rules|format_only])",
            error.empty() ? "expected a source folder or --blank, --script and --out" : error);
        return kExitUsage;
    }
    editor::Strictness strictness = editor::Strictness::game_rules;
    if (const auto name = args->value("--strictness")) {
        if (*name == "format_only") {
            strictness = editor::Strictness::format_only;
        } else if (*name != "game_rules") {
            OA4_LOG_ERROR("cli", "map edit: --strictness is game_rules or format_only, not '{}'", *name);
            return kExitUsage;
        }
    }
    const std::filesystem::path script_path(*args->value("--script"));
    const std::filesystem::path out_dir(*args->value("--out"));
    OA4_LOG_SCOPE("MapEdit", "script={} out={}", log::path_str(script_path), log::path_str(out_dir));

    editor::Tables tables{};
    if (const auto exe = args->value("--exe")) {
        try {
            tables = editor::tables_from_game(world::read_exe_tables(formats::FileSource(*exe)));
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("cli", "map edit: cannot read the tables of {}: {}", *exe, e.what());
            return kExitSource;
        }
    }
    std::error_code ec;
    if (std::filesystem::exists(out_dir, ec) && !args->has("--force")) {
        OA4_LOG_ERROR("cli", "map edit: {} exists (--force overwrites it)", log::path_str(out_dir));
        return kExitError;
    }
    std::ifstream script_file(script_path, std::ios::binary);
    if (!script_file) {
        OA4_LOG_ERROR("cli", "map edit: cannot read the script {}", log::path_str(script_path));
        return kExitSource;
    }

    std::unique_ptr<editor::Document> doc;
    try {
        if (blank) {
            const auto profile = static_cast<unsigned>(std::stoul(args->value("--profile").value_or("1")));
            doc = editor::Document::create_blank(tables, profile, args->value("--name").value_or("NEW MAP"));
        } else {
            save::IoReport io;
            doc = editor::Document::open(args->positional[1], tables, io);
        }
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("cli", "map edit: {}", e.what());
        return kExitSource;
    }

    std::size_t refused = 0;
    std::size_t applied = 0;
    std::string line;
    for (std::size_t line_no = 1; std::getline(script_file, line); ++line_no) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.find_first_not_of(" \t") == std::string::npos || line[line.find_first_not_of(" \t")] == '#') {
            continue;
        }
        std::optional<editor::Command> command;
        std::string problem;
        std::string refusal;
        bool is_tool_line = false;
        try {
            const save::Json j = save::Json::parse(line);
            if (j.is_object()) {
                is_tool_line = j.find("tool") != nullptr;
                command = line_command(*doc, j, problem);
            } else {
                problem = "a line must be one JSON object";
            }
        } catch (const std::exception& e) {
            problem = e.what();
        }
        if (!command) {
            OA4_LOG_ERROR("cli", "map edit: {} line {}: {}", log::path_str(script_path), line_no, problem);
            return kExitSource;
        }
        editor::Result r;
        if (is_tool_line && !(refusal = editor::tier_refusal(doc->network(), *command, strictness)).empty()) {
            r = {.refusal = editor::Refusal::invalid_argument, .message = refusal};
        } else {
            r = doc->execute(*command);
        }
        if (r.ok()) {
            ++applied;
            continue;
        }
        ++refused;
        out(std::format("line {}: {} refused ({}): {}\n", line_no, editor::to_string(*command),
                        editor::refusal_name(r.refusal), r.message));
        if (!args->has("--keep-going")) {
            out("nothing saved (--keep-going saves the commands that passed)\n");
            return kExitError;
        }
    }
    out(std::format("{} line(s) applied, {} refused\n", applied, refused));
    print_summary(*doc);

    const save::IoReport report = doc->save(out_dir);
    if (!report.ok()) {
        OA4_LOG_ERROR("cli", "map edit: saving {} failed: {}", log::path_str(out_dir), report.summary());
        return kExitError;
    }
    out(std::format("saved {}\n", log::path_str(out_dir)));
    return refused == 0 ? kExitOk : kExitError;
}

}  // namespace oa4::cli
