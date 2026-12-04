// save info|roundtrip|newgame|to-save <folder> [--out <dir>]: inspect, round-trip and start games from original-format
// map/save folders (docs/spec/formats/saves.md).
#include <array>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "args.hpp"
#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/save/new_game.hpp"
#include "oa4/save/save_set.hpp"

namespace {

using namespace oa4::save;

constexpr std::string_view kUsage =
    "usage: save info <folder>\n"
    "       save roundtrip <folder> [--out <dir>] [--verbose]\n"
    "       save to-save <map folder> --out <dir>\n"
    "       save newgame <folder> --out <dir> [--scenario <1..10>]\n"
    "  info       list the files, the AV.DAT header and the check value\n"
    "  roundtrip  read, decode AV.DAT, encode it again and compare every file byte for byte; with --out also write\n"
    "             the set there and compare the re-read copy\n"
    "  to-save    write a map folder as a complete save folder (CE/CI/CJ in the reset state) without starting a\n"
    "             new game: the map's stored date and cash are kept\n"
    "  newgame    start a new game from a map folder (MAPnn) and write it as a save set to --out\n";

void print_report(const IoReport& report) {
    for (const FileIssue& i : report.issues) {
        oa4::cli::out(std::format("  issue: {}: {}\n", i.file, i.message));
    }
}

std::vector<std::uint8_t> slurp(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void print_header(const SaveSet& set) {
    const AvImage av = set.av();
    const auto& s = av.state;
    oa4::cli::out(std::format("  {}: scenario {}, name '{}', date {:03}-{:02}-{:02} {:02}:{:03}, cash {} units\n",
                              set.is_save() ? "save" : "map", av.scenario(), av.name(), s.year, s.month, s.day, s.hour,
                              s.sub_tick, s.cash));
    const auto stored = static_cast<std::int16_t>(av.word(av::check_value));
    oa4::cli::out(std::format("  check value: stored {}, computed {}{}\n", stored, av_check_value(av),
                              stored == av_check_value(av) ? "" : "  (differs; never checked by the game)"));
    if (const auto err = s.validate()) {
        oa4::cli::out(std::format("  state: {}\n", *err));
    }
    if (set.has_sidecar()) {
        const Sidecar& sc = *set.sidecar_opt();
        oa4::cli::out(std::format("  sidecar: version {}, release '{}', {}\n", sc.version, sc.release,
                                  sc.vanilla ? "vanilla" : "remake only"));
    }
}

int info(const std::filesystem::path& folder) {
    IoReport report;
    const SaveSet set = SaveSet::read(folder, SetKind::detect, report);
    oa4::cli::out(std::format("{}\n", folder.string()));
    print_header(set);
    print_report(report);
    if (set.marker_name()) {
        oa4::cli::out(std::format("  marker file: {} ({} bytes)\n", *set.marker_name(), set.marker_data().size()));
    }
    oa4::cli::out(std::format("  original loader would {}\n", report.original_failed ? "report an error" : "succeed"));
    return oa4::cli::kExitOk;
}

// Compares two sets file by file; returns the number of differing files.
int compare(const SaveSet& a, const SaveSet& b, bool verbose) {
    int differing = 0;
    const std::size_t count = a.is_save() ? kFileCount : kMapFileCount;
    for (std::size_t i = 0; i < count; ++i) {
        const FileSpec& spec = file_specs()[i];
        const auto& x = a.file(spec.id);
        const auto& y = b.file(spec.id);
        if (x != y) {
            ++differing;
            std::size_t at = 0;
            while (at < x.size() && at < y.size() && x[at] == y[at]) {
                ++at;
            }
            oa4::cli::out(std::format("  DIFF {}: first difference at offset 0x{:04X}\n", spec.name, at));
        } else if (verbose) {
            oa4::cli::out(std::format("  same {}\n", spec.name));
        }
    }
    return differing;
}

std::string upper(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

int roundtrip(const std::filesystem::path& folder, const std::optional<std::string>& out, bool verbose) {
    IoReport report;
    const SaveSet src = SaveSet::read(folder, SetKind::detect, report);
    oa4::cli::out(std::format("{}\n", folder.string()));
    print_report(report);

    // 1. Codec: AV.DAT must survive decode + encode unchanged; the other files are carried as they are.
    SaveSet copy = src;
    copy.set_av(src.av(), AvWriteMode::preserve);
    int bad = compare(src, copy, verbose);

    // 2. Against the files on disk (only where the file has the full size; a short file cannot round-trip).
    const std::size_t count = src.is_save() ? kFileCount : kMapFileCount;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        const std::string leaf = upper(entry.path().filename().string());
        for (std::size_t i = 0; i < count; ++i) {
            const FileSpec& spec = file_specs()[i];
            if (leaf == spec.name && entry.file_size() == spec.size && slurp(entry.path()) != copy.file(spec.id)) {
                ++bad;
                oa4::cli::out(std::format("  DIFF {} differs from the file on disk\n", spec.name));
            }
        }
    }

    // 3. Through the file system.
    if (out) {
        IoReport wr;
        copy.write(*out, src.is_save() ? WriteKind::save_folder : WriteKind::map_folder, wr);
        print_report(wr);
        IoReport rr;
        const SaveSet again = SaveSet::read(*out, src.is_save() ? SetKind::save : SetKind::map, rr);
        print_report(rr);
        bad += compare(src, again, verbose);
        bad += static_cast<int>(wr.issues.size());
    }
    oa4::cli::out(bad == 0 ? "  round trip: identical\n" : std::format("  round trip: {} problem(s)\n", bad));
    return bad == 0 ? oa4::cli::kExitOk : oa4::cli::kExitError;
}

int newgame(const std::filesystem::path& folder, const std::string& out, const std::optional<std::string>& scenario) {
    IoReport report;
    SaveSet set = SaveSet::read(folder, SetKind::map, report);
    print_report(report);
    unsigned number = scenario_from_folder_name(folder.string());
    if (scenario) {
        number = static_cast<unsigned>(std::stoul(*scenario));
    }
    if (number == 0) {
        OA4_LOG_ERROR("cli", "save newgame: no scenario number in '{}'; pass --scenario", folder.string());
        return oa4::cli::kExitUsage;
    }
    static_cast<void>(start_new_game(set, number));
    static_cast<void>(set.sidecar());  // a default sidecar marks the set as written by the remake
    IoReport wr;
    set.write(out, WriteKind::save_folder, wr);
    print_report(wr);
    print_header(set);
    oa4::cli::out(std::format("  written to {}\n", out));
    return wr.ok() ? oa4::cli::kExitOk : oa4::cli::kExitError;
}

int to_save(const std::filesystem::path& folder, const std::string& out) {
    IoReport report;
    SaveSet set = SaveSet::read(folder, SetKind::map, report);
    print_report(report);
    static_cast<void>(set.sidecar());
    IoReport wr;
    set.write(out, WriteKind::save_folder, wr);
    print_report(wr);
    print_header(set);
    oa4::cli::out(std::format("  written to {} as a save\n", out));
    return wr.ok() ? oa4::cli::kExitOk : oa4::cli::kExitError;
}

int run(const oa4::cli::Context& ctx) {
    std::string error;
    constexpr std::array<std::string_view, 2> kValues{"--out", "--scenario"};
    constexpr std::array<std::string_view, 1> kFlags{"--verbose"};
    const auto args = oa4::cli::parse_args(ctx.args, kValues, kFlags, error);
    if (!args || args->positional.size() != 2) {
        OA4_LOG_ERROR("cli", "save: {}", error.empty() ? "expected: info|roundtrip|newgame <folder>" : error);
        static_cast<void>(std::fwrite(kUsage.data(), 1, kUsage.size(), stderr));
        return oa4::cli::kExitUsage;
    }
    const std::string& action = args->positional[0];
    const std::filesystem::path folder(args->positional[1]);
    OA4_LOG_SCOPE("SaveCommand", "action={} folder={}", action, folder.string());
    if (action == "info") {
        return info(folder);
    }
    if (action == "roundtrip") {
        return roundtrip(folder, args->value("--out"), args->has("--verbose"));
    }
    if (action == "to-save") {
        const auto out = args->value("--out");
        if (!out) {
            OA4_LOG_ERROR("cli", "save to-save: --out <dir> is required");
            return oa4::cli::kExitUsage;
        }
        return to_save(folder, *out);
    }
    if (action == "newgame") {
        const auto out = args->value("--out");
        if (!out) {
            OA4_LOG_ERROR("cli", "save newgame: --out <dir> is required");
            return oa4::cli::kExitUsage;
        }
        return newgame(folder, *out, args->value("--scenario"));
    }
    OA4_LOG_ERROR("cli", "save: unknown action '{}'", action);
    static_cast<void>(std::fwrite(kUsage.data(), 1, kUsage.size(), stderr));
    return oa4::cli::kExitUsage;
}

const oa4::cli::Registration kRegistration{{"save", "info|roundtrip|newgame|to-save <folder> [--out <dir>]",
                                            "inspect, round-trip and start games from original-format map/save folders",
                                            &run}};

}  // namespace
