// language template [--out <file>]: the translation template (every text of the remake in English, docs/modding/
// translations.md); without --out it is printed.
// language check <file>: reads a language pack (#269) and reports unknown keys, placeholders, message boxes that are
// too small, characters the game's font cannot show and texts that may not fit; exit 1 when an entry has an error.
#include <array>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include "args.hpp"
#include "command.hpp"
#include "oa4/app/language_pack.hpp"
#include "oa4/core/log.hpp"

namespace {

namespace fs = std::filesystem;

int make_template(const oa4::cli::ParsedArgs& args) {
    const std::string text = oa4::app::language_pack_template();
    const auto out = args.value("--out");
    if (!out) {
        oa4::cli::out(text);
        return oa4::cli::kExitOk;
    }
    std::ofstream file(fs::path(*out), std::ios::binary);  // binary: LF line ends on every system
    file << text;
    if (!file) {
        OA4_LOG_ERROR("cli", "language template: cannot write {}", *out);
        return oa4::cli::kExitError;
    }
    oa4::cli::out(std::format("wrote {}\n", *out));
    return oa4::cli::kExitOk;
}

int check(const oa4::cli::ParsedArgs& args) {
    const fs::path path(args.positional.at(1));
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        OA4_LOG_ERROR("cli", "language check: cannot read {}", path.string());
        return oa4::cli::kExitError;
    }
    const std::string data{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const oa4::app::LanguagePack pack = oa4::app::parse_language_pack(data, path.stem().string());
    for (const oa4::app::PackIssue& i : pack.issues) {
        oa4::cli::out(std::format("{} {}:{}{}: {}\n", i.error ? "error  " : "warning", path.filename().string(), i.line,
                                  i.key.empty() ? "" : " " + i.key, i.message));
    }
    const std::size_t total = static_cast<std::size_t>(oa4::app::Text::count_);
    oa4::cli::out(std::format("{} ({}): {} of {} texts translated, {} error(s), {} warning(s)\n", pack.code, pack.name,
                              pack.texts.size(), total, pack.errors(), pack.issues.size() - pack.errors()));
    return pack.errors() == 0 ? oa4::cli::kExitOk : oa4::cli::kExitError;
}

int run(const oa4::cli::Context& ctx) {
    constexpr std::string_view kUsage = "usage: language template [--out <file>] | language check <file>";
    constexpr std::array<std::string_view, 1> kValues{"--out"};
    std::string error;
    const auto args = oa4::cli::parse_args(ctx.args, kValues, {}, error);
    if (!args || args->positional.empty()) {
        OA4_LOG_ERROR("cli", "language: {} ({})", error.empty() ? "missing subcommand" : error, kUsage);
        return oa4::cli::kExitUsage;
    }
    const std::string& sub = args->positional[0];
    if (sub == "template" && args->positional.size() == 1) {
        return make_template(*args);
    }
    if (sub == "check" && args->positional.size() == 2) {
        return check(*args);
    }
    OA4_LOG_ERROR("cli", "language: unknown or incomplete subcommand '{}' ({})", sub, kUsage);
    return oa4::cli::kExitUsage;
}

const oa4::cli::Registration kRegistration{
    {"language", "template [--out <file>] | check <file>", "translation pack template and check (#269)", &run}};

}  // namespace
