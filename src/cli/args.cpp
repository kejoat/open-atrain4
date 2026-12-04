#include "args.hpp"

#include <algorithm>
#include <cstdio>

namespace oa4::cli {

std::optional<std::string> ParsedArgs::value(std::string_view option) const {
    const auto it = values.find(option);
    if (it == values.end() || it->second.empty()) {
        return std::nullopt;
    }
    return it->second.back();
}

std::vector<std::string> ParsedArgs::all(std::string_view option) const {
    const auto it = values.find(option);
    return it == values.end() ? std::vector<std::string>{} : it->second;
}

std::optional<ParsedArgs> parse_args(std::span<const std::string_view> args,
                                     std::span<const std::string_view> value_options,
                                     std::span<const std::string_view> flag_options, std::string& error) {
    ParsedArgs parsed;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        if (!arg.starts_with("--")) {
            parsed.positional.emplace_back(arg);
            continue;
        }
        const std::size_t eq = arg.find('=');
        const std::string_view name = arg.substr(0, eq);
        if (std::ranges::find(flag_options, name) != flag_options.end() && eq == std::string_view::npos) {
            parsed.flags.emplace(name);
        } else if (std::ranges::find(value_options, name) != value_options.end()) {
            if (eq != std::string_view::npos) {
                parsed.values[std::string{name}].emplace_back(arg.substr(eq + 1));
            } else if (i + 1 < args.size()) {
                parsed.values[std::string{name}].emplace_back(args[++i]);
            } else {
                error = "option " + std::string{name} + " needs a value";
                return std::nullopt;
            }
        } else {
            error = "unknown option '" + std::string{arg} + "'";
            return std::nullopt;
        }
    }
    return parsed;
}

void out(std::string_view text) {
    static_cast<void>(std::fwrite(text.data(), 1, text.size(), stdout));
    static_cast<void>(std::fflush(stdout));
}

}  // namespace oa4::cli
