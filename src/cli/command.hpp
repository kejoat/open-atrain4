#pragma once
// Subcommand registry of openA4-cli.
//
// Adding a subcommand: create src/cli/commands/<name>.cpp (picked up by CMake automatically, re-run configure) with
//
//   namespace {
//   int run(const oa4::cli::Context& ctx) { ...; return oa4::cli::kExitOk; }
//   const oa4::cli::Registration kRegistration{{"name", "<args>", "one-line summary", &run}};
//   }  // namespace
//
// Logging and the crash handler are already set up when run() is called; exceptions that escape run() are logged
// by main() and end with kExitError.

#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace oa4::cli {

inline constexpr int kExitOk = 0;
inline constexpr int kExitError = 1;   // the command failed (details are in the log)
inline constexpr int kExitUsage = 2;   // bad command line
inline constexpr int kExitSource = 3;  // source not recognised, incomplete or modified (identify, import)

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct Context {
    std::span<const std::string_view> args{};  // arguments after the subcommand name
    std::filesystem::path log_file{};          // empty if no log file
    std::filesystem::path crash_dir{};
};
// NOLINTEND(readability-redundant-member-init)

using Handler = int (*)(const Context& context);

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct Command {
    std::string_view name{};
    std::string_view arguments{};  // usage text after the name, e.g. "<out-dir> [file...]"
    std::string_view summary{};
    Handler run = nullptr;
};
// NOLINTEND(readability-redundant-member-init)

// Registers a command during static initialisation (one namespace-scope constant per command file).
class Registration {
public:
    explicit Registration(const Command& command);
};

// All registered commands, sorted by name.
[[nodiscard]] std::vector<Command> commands();
[[nodiscard]] const Command* find_command(std::string_view name);

}  // namespace oa4::cli
