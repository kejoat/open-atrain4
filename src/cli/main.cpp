// openA4-cli: headless tool (import, identify, self-tests). Parses the global options, sets up logging and the crash
// handler, then dispatches to a subcommand from the registry (command.hpp; one file per command in commands/).
#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "command.hpp"
#include "oa4/core/crash.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/version.hpp"

namespace {

void print(std::FILE* stream, std::string_view text) {
    static_cast<void>(std::fwrite(text.data(), 1, text.size(), stream));
}

void print_usage(std::FILE* stream) {
    print(stream,
          "usage: openA4-cli [options] <command> [arguments]\n"
          "       openA4-cli --version | --help\n"
          "\n"
          "options:\n"
          "  --log-level <spec>  log levels, e.g. \"info,sim=trace,render=warn\" (default: OPENA4_LOG, then the\n"
          "                      build default: info for release, debug for debug builds; warn for `mod`)\n"
          "  --log-file <path>   also write a rotating log file\n"
          "  --crash-dir <dir>   folder for crash reports (default: the log file's folder, else <temp>/OpenA4/crash)\n"
          "\n"
          "commands:\n");
    std::vector<std::pair<std::string, std::string_view>> rows;
    std::size_t width = 0;
    for (const auto& command : oa4::cli::commands()) {
        std::string head = "  " + std::string{command.name};
        if (!command.arguments.empty()) {
            head += " " + std::string{command.arguments};
        }
        width = std::max(width, head.size() + 2);
        rows.emplace_back(std::move(head), command.summary);
    }
    for (auto& [head, summary] : rows) {
        head.resize(width, ' ');
        print(stream, head + std::string{summary} + "\n");
    }
}

struct GlobalOptions {
    std::string log_level;
    std::filesystem::path log_file;
    std::filesystem::path crash_dir;
};

// Accepts "--name value" and "--name=value". Returns true if `arg` was this option.
bool take_option(std::string_view name, std::span<const std::string_view> args, std::size_t& index, std::string& value,
                 std::string& error) {
    const std::string_view arg = args[index];
    if (!arg.starts_with(name)) {
        return false;
    }
    if (arg.size() == name.size()) {
        if (index + 1 >= args.size()) {
            error = "option " + std::string{name} + " needs a value";
            return true;
        }
        value = std::string{args[++index]};
        return true;
    }
    if (arg[name.size()] == '=') {
        value = std::string{arg.substr(name.size() + 1)};
        return true;
    }
    return false;
}

std::filesystem::path default_crash_dir(const GlobalOptions& options) {
    if (!options.crash_dir.empty()) {
        return options.crash_dir;
    }
    if (options.log_file.has_parent_path()) {
        return options.log_file.parent_path();
    }
    if (!options.log_file.empty()) {
        return std::filesystem::current_path();
    }
    std::error_code ec;
    const auto temp = std::filesystem::temp_directory_path(ec);
    return ec ? std::filesystem::path{"crash"} : temp / "OpenA4" / "crash";
}

int run(std::span<const std::string_view> args) {
    GlobalOptions options;
    std::size_t index = 0;
    for (; index < args.size() && args[index].starts_with("-"); ++index) {
        const std::string_view arg = args[index];
        if (arg == "--version") {
            print(stdout, std::string{oa4::version_string()} + "\n");
            return oa4::cli::kExitOk;
        }
        if (arg == "--help" || arg == "-h") {
            print_usage(stdout);
            return oa4::cli::kExitOk;
        }
        std::string value;
        std::string error;
        if (take_option("--log-level", args, index, value, error)) {
            options.log_level = value;
        } else if (take_option("--log-file", args, index, value, error)) {
            options.log_file = std::filesystem::path{value};
        } else if (take_option("--crash-dir", args, index, value, error)) {
            options.crash_dir = std::filesystem::path{value};
        } else {
            error = "unknown option '" + std::string{arg} + "'";
        }
        if (!error.empty()) {
            print(stderr, "openA4-cli: " + error + "\n");
            print_usage(stderr);
            return oa4::cli::kExitUsage;
        }
    }
    if (index >= args.size()) {
        print_usage(stderr);
        return oa4::cli::kExitUsage;
    }
    const std::string_view name = args[index];
    const oa4::cli::Command* command = oa4::cli::find_command(name);
    if (command == nullptr) {
        print(stderr, "openA4-cli: unknown command '" + std::string{name} + "'\n");
        print_usage(stderr);
        return oa4::cli::kExitUsage;
    }

    std::string error;
    if (!oa4::log::parse_level_spec(options.log_level, &error)) {
        print(stderr, "openA4-cli: --log-level: " + error + "\n");
        return oa4::cli::kExitUsage;
    }
    // `mod` prints results for people and scripts: warnings and errors only unless asked (--log-level, OPENA4_LOG)
    const std::string default_levels = name == "mod" ? "warn" : "";
    if (!oa4::log::init(
            {.default_levels = default_levels, .levels = options.log_level, .file = options.log_file, .console = true},
            &error)) {
        print(stderr, "openA4-cli: " + error + "\n");
        return oa4::cli::kExitError;
    }
    std::string command_line = "openA4-cli";
    for (const auto arg : args) {
        command_line += " " + std::string{arg};
    }
    const oa4::cli::Context context{
        .args = args.subspan(index + 1), .log_file = options.log_file, .crash_dir = default_crash_dir(options)};
    oa4::crash::install({.report_dir = context.crash_dir, .app_info = [command_line] {
                             return oa4::crash::AppInfo{{"app", "openA4-cli"}, {"command line", command_line}};
                         }});
    OA4_LOG_DEBUG("cli", "{} running: {}", oa4::version_string(), command_line);

    int result = oa4::cli::kExitError;
    try {
        result = command->run(context);
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("cli", "command '{}' failed: {}", name, e.what());
    }
    oa4::log::shutdown();
    return result;
}

}  // namespace

int main(int argc, char** argv) {
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    return run(args);
}
