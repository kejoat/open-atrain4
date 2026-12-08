// import --source <src> [--source <src2> ...] --target <dir>: the importer of ADR 0004 (docs/installer.md).
// import --probe --source <src> ...: only identify and check the sources (the setup wizard's check page, #172).
// --json-progress prints one JSON object per line on stdout (events and progress) for the Windows setup.
#include <array>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>

#include "args.hpp"
#include "command.hpp"
#include "edition_db.hpp"
#include "oa4/content/importer.hpp"
#include "oa4/content/json.hpp"
#include "oa4/core/log.hpp"

namespace {

using oa4::content::ImportStatus;

constexpr std::string_view kUsage =
    "usage: import --source <cd image|floppy image(s)|drive|folder> [--source ...] --target <dir>\n"
    "              [--silent] [--json-log <file>] [--json-progress] [--no-audio] [--force] [--flac-level 0-8]\n"
    "              [--editions <dir>]\n"
    "       import --probe --source <src> [--source ...] [--silent | --json-progress] [--editions <dir>]\n"
    "exit codes: 0 ok, 1 error, 2 usage, 3 source not recognised/incomplete/modified\n";

// One line on stdout, flushed at once: the setup reads the lines while the import runs.
void print_line(const std::string& line) {
    const std::string text = line + "\n";
    static_cast<void>(std::fwrite(text.data(), 1, text.size(), stdout));
    static_cast<void>(std::fflush(stdout));
}

// --json-progress: a "progress" line whenever the stage or the whole percent changes.
class JsonProgress {
public:
    void operator()(std::string_view stage, std::string_view item, std::uint64_t done, std::uint64_t total) {
        const int percent = total == 0 ? 100 : static_cast<int>(done * 100 / total);
        if (stage == stage_ && percent == last_) {
            return;
        }
        stage_ = stage;
        last_ = percent;
        oa4::content::JsonWriter w;
        w.begin_object().key("type").value("progress").key("stage").value(stage).key("item").value(item);
        w.key("done").value(done).key("total").value(total).key("percent").value(percent).end_object();
        print_line(w.str());
    }

private:
    std::string stage_;
    int last_ = -1;
};

// Prints a line whenever a stage starts or advances by 5 %.
class ProgressPrinter {
public:
    void operator()(std::string_view stage, std::string_view item, std::uint64_t done, std::uint64_t total) {
        const int percent = total == 0 ? 100 : static_cast<int>(done * 100 / total);
        if (stage != stage_ || percent >= last_ + 5 || (percent == 100 && last_ != 100)) {
            stage_ = stage;
            last_ = percent;
            oa4::cli::out(std::format("  {:<8} {:3} %  {}\n", stage, percent, item));
        }
    }

private:
    std::string stage_;
    int last_ = -100;
};

std::string summary(const oa4::content::ImportResult& r) {
    std::string s;
    for (const auto& src : r.sources) {
        s += "\n" + src.report;
    }
    for (const auto& e : r.editions) {
        std::uint64_t pcm = 0;
        std::uint64_t flac = 0;
        std::size_t reference = 0;
        for (const auto& a : e.audio) {
            pcm += a.pcm_bytes;
            flac += a.flac_bytes;
            reference += a.matches_reference ? 1U : 0U;
        }
        s += std::format("\n{} ({}): {} files, {} MB ({} copied, {} already verified), {} audio tracks", e.id, e.name,
                         e.files_total, e.bytes_total >> 20U, e.files_copied, e.files_skipped, e.audio.size());
        if (pcm > 0) {
            s += std::format(" ({} MB PCM -> {} MB FLAC, {:.1f} %; {} of {} match the reference rip)", pcm >> 20U,
                             flac >> 20U, 100.0 * static_cast<double>(flac) / static_cast<double>(pcm), reference,
                             e.audio.size());
        }
        s += std::format(", {:.1f} s\n", e.seconds);
    }
    if (!r.available.empty()) {
        s += "\navailable editions:";
        for (const auto& a : r.available) {
            s += " " + a;
        }
        s += std::format("\nprimary: {}, music: {}\nmaps:\n", r.primary, r.music);
        for (const auto& m : r.maps) {
            s += std::format("  {:<22} {:<16} {}\n", m.edition + "/" + m.folder, m.name,
                             m.duplicate_of.empty() ? std::string{} : "(same map as " + m.duplicate_of + ")");
        }
    }
    for (const auto& w : r.warnings) {
        s += "warning: " + w + "\n";
    }
    s += std::format("\n{}: {} ({:.1f} s)\n", to_string(r.status), r.message, r.seconds);
    return s;
}

std::string probe_summary(const oa4::content::ProbeResult& r) {
    std::string s;
    for (const auto& src : r.sources) {
        if (!src.error.empty()) {
            s += std::format("{}: cannot be read: {}\n", src.source, src.error);
        } else if (src.edition.empty()) {
            s += std::format("{} ({}): not a known edition\n", src.source, src.type);
        } else {
            s += std::format("{} ({}): {} ({}, {}{}){}{}\n", src.source, src.type, src.edition, src.name,
                             src.exe_match ? "recognised by the EXE" : "closest match",
                             src.installed_layout ? ", installed copy" : "", src.audio ? ", CD music" : "",
                             src.exe_only ? " - file list not recorded yet" : (src.usable ? "" : " - incomplete"));
        }
    }
    for (const auto& e : r.editions) {
        s += std::format(
            "{}: {} file(s), {} MB, {} map folder(s), {} audio track(s): {}\n", e.id, e.files, e.bytes >> 20U, e.maps,
            e.audio_tracks,
            e.complete ? std::string{"complete"} : std::format("{} file(s) missing or different", e.missing_count));
    }
    s += std::format("\n{}: {} ({:.1f} s)\n", to_string(r.status), r.message, r.seconds);
    return s;
}

int exit_code(ImportStatus status);

int run(const oa4::cli::Context& ctx) {
    std::string error;
    constexpr std::array<std::string_view, 5> kValues{"--source", "--target", "--json-log", "--flac-level",
                                                      "--editions"};
    constexpr std::array<std::string_view, 5> kFlags{"--silent", "--no-audio", "--force", "--probe", "--json-progress"};
    const auto args = oa4::cli::parse_args(ctx.args, kValues, kFlags, error);
    const bool probe = args && args->has("--probe");
    if (!args || !args->positional.empty() || args->all("--source").empty() || (!probe && !args->value("--target"))) {
        OA4_LOG_ERROR("cli", "import: {}",
                      error.empty() ? (probe ? "--source is required" : "--source and --target are required") : error);
        static_cast<void>(std::fwrite(kUsage.data(), 1, kUsage.size(), stderr));
        return oa4::cli::kExitUsage;
    }
    const bool json_progress = args->has("--json-progress");
    const bool silent = args->has("--silent") || json_progress;
    oa4::content::ImportOptions options;
    for (const auto& s : args->all("--source")) {
        options.sources.emplace_back(s);
    }
    options.target = std::filesystem::path(args->value("--target").value_or(""));
    options.audio = !args->has("--no-audio");
    options.force = args->has("--force");
    if (const auto level = args->value("--flac-level")) {
        if (level->size() != 1 || (*level)[0] < '0' || (*level)[0] > '8') {
            OA4_LOG_ERROR("cli", "import: --flac-level '{}' must be 0..8", *level);
            return oa4::cli::kExitUsage;
        }
        options.flac_level = static_cast<std::uint32_t>((*level)[0] - '0');
    }
    std::ofstream json_log;
    if (const auto log_path = args->value("--json-log")) {
        json_log.open(std::filesystem::path(*log_path), std::ios::binary | std::ios::app);
        if (!json_log) {
            OA4_LOG_ERROR("cli", "import: cannot open JSON log '{}'", *log_path);
            return oa4::cli::kExitError;
        }
    }
    if (json_log.is_open() || json_progress) {
        options.event = [&json_log, json_progress](const std::string& line) {
            if (json_log.is_open()) {
                json_log << line << "\n" << std::flush;
            }
            if (json_progress) {
                print_line(line);
            }
        };
    }
    auto printer = std::make_shared<ProgressPrinter>();
    auto json_printer = std::make_shared<JsonProgress>();
    if (json_progress) {
        options.progress = [json_printer](std::string_view stage, std::string_view item, std::uint64_t done,
                                          std::uint64_t total) { (*json_printer)(stage, item, done, total); };
    } else if (!silent) {
        options.progress = [printer](std::string_view stage, std::string_view item, std::uint64_t done,
                                     std::uint64_t total) { (*printer)(stage, item, done, total); };
    }

    const oa4::content::EditionDb db = oa4::cli::load_edition_db(*args);
    if (probe) {
        const oa4::content::ProbeResult result = oa4::content::probe_sources(options, db);
        if (!json_progress) {
            oa4::cli::out(silent ? result.to_json() + "\n" : probe_summary(result));
        }
        return exit_code(result.status);
    }
    const oa4::content::ImportResult result = oa4::content::run_import(options, db);
    if (!json_progress) {
        oa4::cli::out(silent ? result.to_json() + "\n" : summary(result));
    }
    return exit_code(result.status);
}

int exit_code(ImportStatus status) {
    switch (status) {
        case ImportStatus::ok:
            return oa4::cli::kExitOk;
        case ImportStatus::invalid_arguments:
            return oa4::cli::kExitUsage;
        case ImportStatus::source_problem:
            return oa4::cli::kExitSource;
        case ImportStatus::failed:
            break;
    }
    return oa4::cli::kExitError;
}

const oa4::cli::Registration kRegistration{
    {.name = "import",
     .arguments = "[--probe] --source <src> [--source ...] --target <dir> [--silent] [--json-progress]",
     .summary = "identify, copy and verify the original's files, CD audio to FLAC (exit 3: bad source)",
     .run = &run}};

}  // namespace
