#pragma once
// Small option parser for subcommands: positional arguments, "--name value" / "--name=value" options (repeatable)
// and flags.
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::cli {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ParsedArgs {
    std::vector<std::string> positional{};
    std::map<std::string, std::vector<std::string>, std::less<>> values{};
    std::set<std::string, std::less<>> flags{};

    [[nodiscard]] bool has(std::string_view flag) const { return flags.contains(flag); }
    // Last value of an option, or nullopt.
    [[nodiscard]] std::optional<std::string> value(std::string_view option) const;
    [[nodiscard]] std::vector<std::string> all(std::string_view option) const;
};
// NOLINTEND(readability-redundant-member-init)

// Returns nullopt and sets `error` for unknown options or a missing value.
[[nodiscard]] std::optional<ParsedArgs> parse_args(std::span<const std::string_view> args,
                                                   std::span<const std::string_view> value_options,
                                                   std::span<const std::string_view> flag_options, std::string& error);

// Writes text to stdout unbuffered-ish (results; logs go to stderr).
void out(std::string_view text);

}  // namespace oa4::cli
