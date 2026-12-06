// mod validate <folder|zip>: checks a mod package (files, zip safety rules, original-file guard, mod.json, the layout
// and PNG rules of HD art below hd/).
// mod list [--mods-dir <dir>]: the mods folder with each mod's status, load order and reason (design
// docs/design/mod-api.md section 8).
// mod rules [--markdown] [--exe <_.EXE>]: prints the rule catalogue (RuleSet keys with type, range, vanilla source and
// spec reference, then the fix.* / tweak.* rule options). Without --exe no vanilla values are printed (they come from
// the player's EXE and are never committed); with --exe every key is listed with its value, plus the vanilla rules
// hash. --markdown writes the tables of docs/modding/rules.md.
// mod check <folder|zip> [--days N] [--strict]: the whole check of mod_check.hpp (docs/modding/mod-check.md);
// mod lint-rules [--markdown] lists its lint rules (the generated table of that page).
// mod api [--markdown] [--out <file>]: the Lua API reference from the API registry and the hook catalogue (M8.9);
// --markdown is the text of docs/modding/lua-api.md, --out writes it to a file (LF line ends).
// mod index build|verify: a local mod index for testing (design docs/design/mod-index.md): build writes index.json for
// a folder of zip packages (sign it with minisign), verify checks signature, structure and the listed packages.
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "args.hpp"
#include "command.hpp"
#include "edition_db.hpp"
#include "mod_check.hpp"
#include "mod_rules.hpp"
#include "mods_folder.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/core/version.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/mods/art_check.hpp"
#include "oa4/mods/index_client.hpp"
#include "oa4/mods/minisign.hpp"
#include "oa4/mods/mod_index.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/mods/resolver.hpp"
#include "oa4/scripting/api.hpp"
#include "oa4/scripting/lua_lint.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4/world/exe_tables.hpp"

namespace fs = std::filesystem;

namespace {

int validate(const oa4::cli::ParsedArgs& args) {
    const fs::path path(args.positional.at(1));
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        OA4_LOG_ERROR("cli", "mod validate: {} not found (expected a mod folder or .zip)", oa4::log::path_str(path));
        return oa4::cli::kExitUsage;
    }
    const auto originals = oa4::mods::OriginalFiles::from(oa4::cli::load_edition_db(args));
    auto package = oa4::mods::read_package(path, {.limits = {}, .originals = &originals});
    if (package.ok()) {
        // HD art (D6 (b)): layout and PNG rules; size and palette are checked against the player's data at load.
        auto art = oa4::mods::check_hd_art(package);
        package.errors.insert(package.errors.end(), art.begin(), art.end());
    }
    if (!package.ok()) {
        std::string text;
        for (const auto& error : package.errors) {
            OA4_LOG_WARN("mods", "mod package {} rejected: {}", package.label(), error.to_string());
            text += std::format("{}\n", error.to_string());
        }
        oa4::cli::out(text);
        oa4::cli::out(std::format("{}: {} error(s)\n", package.label(), package.errors.size()));
        return oa4::cli::kExitError;
    }
    const auto& m = *package.manifest;
    oa4::cli::out(std::format("{}: OK, mod '{}' version {} ({} files, {} dependencies, {} settings, package hash {})\n",
                              oa4::log::path_str(path), m.id, m.version.to_string(), package.files.size(),
                              m.dependencies.size(), m.settings.size(), package.hash));
    return oa4::cli::kExitOk;
}

int list(const oa4::cli::ParsedArgs& args) {
    const fs::path dir =
        args.value("--mods-dir").has_value() ? fs::path(*args.value("--mods-dir")) : oa4::cli::default_mods_dir();
    const auto originals = oa4::mods::OriginalFiles::from(oa4::cli::load_edition_db(args));
    const auto catalog = oa4::mods::scan_mods_dir(dir, {.limits = {}, .originals = &originals});
    const auto available = catalog.available();
    oa4::mods::ResolveRequest request{.game_version = oa4::cli::game_semver(),
                                      .api = oa4::mods::kSupportedApi,
                                      .edition = args.value("--edition").value_or(""),
                                      .enabled = {}};
    if (const auto order = args.all("--enable"); !order.empty()) {
        request.enabled = order;
    }
    const auto resolution = oa4::mods::resolve(available, request);

    std::string text = std::format("mods folder: {}\n", oa4::log::path_str(dir));
    std::size_t position = 0;
    for (const auto& loaded : resolution.load_order) {
        const auto& p = *loaded.package;
        text += std::format("{:>3}. on        {} {} ({}) hash {}\n", ++position, p.manifest->id,
                            p.manifest->version.to_string(), oa4::log::path_str(p.location), p.hash.substr(0, 16));
        for (const auto& id : loaded.missing_optional) {
            text += std::format("              optional dependency '{}' not loaded\n", id);
        }
    }
    for (const auto& ex : resolution.excluded) {
        const bool disabled = ex.reason == oa4::mods::ExclusionReason::disabled;
        text += std::format("     {:<9} {} {} ({}): {}\n", disabled ? "off" : "excluded", ex.id,
                            ex.version.empty() ? "-" : ex.version,
                            ex.file.empty() ? std::string("-") : oa4::log::path_str(ex.file), ex.to_string());
    }
    for (const auto& entry : catalog.entries) {
        if (entry.status == oa4::mods::PackageStatus::ok) {
            continue;
        }
        const auto& p = entry.package;
        text += std::format("     {:<9} {} {} ({}): {}\n",
                            entry.status == oa4::mods::PackageStatus::rejected ? "error" : "shadowed",
                            p.manifest ? p.manifest->id : std::string("?"),
                            p.manifest ? p.manifest->version.to_string() : std::string("-"),
                            oa4::log::path_str(p.location), entry.reason);
    }
    text += std::format("{} loaded, {} excluded, {} package(s) with errors or shadowed\n", resolution.load_order.size(),
                        resolution.excluded.size(), catalog.entries.size() - available.size());
    oa4::cli::out(text);
    // Rejected packages are errors (CI can rely on it); shadowed duplicates and excluded mods are not.
    const bool rejected = std::ranges::any_of(
        catalog.entries, [](const auto& e) { return e.status == oa4::mods::PackageStatus::rejected; });
    return rejected ? oa4::cli::kExitError : oa4::cli::kExitOk;
}

std::string range_text(const oa4::sim::RuleDef& d) {
    return std::format("{}..{}", d.min, d.max);
}

// One row per family (keys that differ only by their index).
std::string catalogue_text(bool markdown) {
    using oa4::sim::RuleSet;
    std::string text;
    if (markdown) {
        text += "| Key | Index | Type | Range | Vanilla source | Spec | Meaning |\n|---|---|---|---|---|---|---|\n";
    }
    std::string_view last;
    for (const oa4::sim::RuleDef& d : RuleSet::catalogue()) {
        if (d.family == last) {
            continue;
        }
        last = d.family;
        if (markdown) {
            text += std::format("| `{}` | {} | {} | {} | {} | {} | {} |\n", d.family, d.index,
                                oa4::sim::to_string(d.type), range_text(d), d.where, d.spec, d.summary);
        } else {
            text += std::format("{:<40} {:<18} {:<5} {:<26} {:<30} {}\n", d.family, d.index,
                                oa4::sim::to_string(d.type), range_text(d), d.where, d.spec);
        }
    }
    return text;
}

std::string options_text(bool markdown) {
    std::string text;
    if (markdown) {
        text += "| Option | Kind | Spec | When on |\n|---|---|---|---|\n";
    }
    for (const oa4::sim::OptionInfo& o : oa4::sim::option_catalogue()) {
        const std::string kind = o.is_switch() ? (o.kind == oa4::sim::OptionKind::fix ? "fix" : "tweak")
                                               : std::format("number {}..{} (with `{}`)", o.min, o.max, o.parent);
        if (markdown) {
            text += std::format("| `{}` | {} | {} | {} |\n", o.id, kind, o.spec, o.summary);
        } else {
            text += std::format("{:<42} {:<6} {:<34} {}\n", o.id, o.is_switch() ? kind : "number", o.spec, o.summary);
        }
    }
    return text;
}

int rules(std::span<const std::string_view> argv) {
    std::string error;
    constexpr std::array<std::string_view, 1> kValues{"--exe"};
    constexpr std::array<std::string_view, 1> kFlags{"--markdown"};
    const auto args = oa4::cli::parse_args(argv, kValues, kFlags, error);
    if (!args || !args->positional.empty()) {
        OA4_LOG_ERROR("cli", "mod rules: {} (usage: mod rules [--markdown] [--exe <_.EXE>])",
                      error.empty() ? "unexpected argument" : error);
        return oa4::cli::kExitUsage;
    }
    const bool markdown = args->has("--markdown");
    const auto exe = args->value("--exe");
    if (!exe) {
        oa4::cli::out(std::format("{}rule catalogue version {}, {} keys\n{}", markdown ? "" : "# ",
                                  oa4::sim::kRulesCatalogueVersion, oa4::sim::RuleSet::catalogue().size(),
                                  markdown ? "\n" : ""));
        oa4::cli::out(catalogue_text(markdown));
        oa4::cli::out(markdown ? "\n" : "\n# rule options\n");
        oa4::cli::out(options_text(markdown));
        return oa4::cli::kExitOk;
    }
    // Vanilla values of the player's own EXE: printed, never stored.
    oa4::world::GameTables tables;
    try {
        tables = oa4::world::read_exe_tables(oa4::formats::FileSource(std::filesystem::path(*exe)));
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("cli", "mod rules: cannot read the tables of {}: {}", *exe, e.what());
        return oa4::cli::kExitSource;
    }
    oa4::sim::transport::Tables tt;
    for (const oa4::world::DgroupWindow& w : tables.transport.windows) {
        tt.load(w.ds, w.bytes);
    }
    oa4::sim::city::CityTables ct;
    for (const oa4::world::DgroupWindow& w : tables.city_windows) {
        ct.load(w.ds, w.bytes);
    }
    if (!tt.fully_loaded() || !ct.fully_loaded()) {
        OA4_LOG_ERROR("cli", "mod rules: the EXE reader did not cover all table ranges of {}", *exe);
        return oa4::cli::kExitError;
    }
    const auto set = oa4::sim::RuleSet::vanilla(&tt, &ct);
    std::string text = std::format("# vanilla rules of {} (catalogue version {})\n# rules hash {}\n", *exe,
                                   oa4::sim::kRulesCatalogueVersion, set.hash({}));
    for (const oa4::sim::RuleDef& d : oa4::sim::RuleSet::catalogue()) {
        text += std::format("{:<44} {:>12}  {:<5} {:<26} {}\n", d.key, set.get(d.key).value_or(0),
                            oa4::sim::to_string(d.type), range_text(d), d.where);
    }
    oa4::cli::out(text);
    return oa4::cli::kExitOk;
}

int api(std::span<const std::string_view> argv) {
    std::string error;
    constexpr std::array<std::string_view, 1> kValues{"--out"};
    constexpr std::array<std::string_view, 1> kFlags{"--markdown"};
    const auto args = oa4::cli::parse_args(argv, kValues, kFlags, error);
    if (!args || !args->positional.empty()) {
        OA4_LOG_ERROR("cli", "mod api: {} (usage: mod api [--markdown] [--out <file>])",
                      error.empty() ? "unexpected argument" : error);
        return oa4::cli::kExitUsage;
    }
    const std::string text = args->has("--markdown") ? oa4::scripting::api_markdown() : oa4::scripting::api_text();
    const auto out = args->value("--out");
    if (!out) {
        oa4::cli::out(text);
        return oa4::cli::kExitOk;
    }
    std::ofstream file(fs::path(std::string(*out)), std::ios::binary);
    file << text;
    if (!file.flush()) {
        OA4_LOG_ERROR("cli", "mod api: cannot write {}", *out);
        return oa4::cli::kExitError;
    }
    OA4_LOG_INFO("cli", "mod api: wrote {} ({} bytes)", *out, text.size());
    return oa4::cli::kExitOk;
}

// mod check <folder|zip> [--days N] [--strict] [--migrate-from <version>] [--editions <dir>]: every stage of
// mod_check.hpp; findings one per line (warnings, then errors), the notes of each stage, a summary. Exit 0 = no errors
// (with --strict: no warnings either), 1 = errors, 2 = usage or the path does not exist.
int check(std::span<const std::string_view> argv) {
    std::string error;
    constexpr std::array<std::string_view, 3> kValues{"--days", "--editions", "--migrate-from"};
    constexpr std::array<std::string_view, 1> kFlags{"--strict"};
    const auto args = oa4::cli::parse_args(argv, kValues, kFlags, error);
    constexpr std::string_view kUsage =
        "usage: mod check <folder|zip> [--days N] [--strict] [--migrate-from <version>] [--editions <dir>]";
    if (!args || args->positional.size() != 1) {
        OA4_LOG_ERROR("cli", "mod check: {} ({})", error.empty() ? "expected one mod folder or zip" : error, kUsage);
        return oa4::cli::kExitUsage;
    }
    oa4::cli::CheckOptions options;
    if (const auto days = args->value("--days")) {
        std::uint32_t value = 0;
        const auto [end, ec] = std::from_chars(days->data(), days->data() + days->size(), value);
        if (ec != std::errc{} || end != days->data() + days->size() || value > 3650) {
            OA4_LOG_ERROR("cli", "mod check: --days {} is not a number of days from 0 to 3650 ({})", *days, kUsage);
            return oa4::cli::kExitUsage;
        }
        options.days = value;
    }
    options.migrate_from = args->value("--migrate-from").value_or("");
    const fs::path path(args->positional[0]);
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        OA4_LOG_ERROR("cli", "mod check: {} not found (expected a mod folder or .zip)", oa4::log::path_str(path));
        return oa4::cli::kExitUsage;
    }
    const auto originals = oa4::mods::OriginalFiles::from(oa4::cli::load_edition_db(*args));
    options.originals = &originals;
    const oa4::cli::CheckReport report = oa4::cli::check_mod(path, options);

    std::string text = std::format("mod check {}\n", report.label);
    for (const std::string& note : report.notes) {
        text += std::format("  info    {}\n", note);
    }
    for (const auto severity : {oa4::cli::CheckSeverity::warning, oa4::cli::CheckSeverity::error}) {
        for (const oa4::cli::CheckFinding& f : report.findings) {
            if (f.severity == severity) {
                text += f.to_string() + "\n";
            }
        }
    }
    const std::size_t errors = report.count(oa4::cli::CheckSeverity::error);
    const std::size_t warnings = report.count(oa4::cli::CheckSeverity::warning);
    const bool failed = errors > 0 || (args->has("--strict") && warnings > 0);
    text += std::format("{}: {}, {} error(s), {} warning(s){}\n", oa4::log::path_str(path), failed ? "FAILED" : "OK",
                        errors, warnings, args->has("--strict") && errors == 0 && warnings > 0 ? " (--strict)" : "");
    oa4::cli::out(text);
    return failed ? oa4::cli::kExitError : oa4::cli::kExitOk;
}

// mod lint-rules [--markdown]: the lint rules of mod check (the table of docs/modding/mod-check.md).
int lint_rules(std::span<const std::string_view> argv) {
    std::string error;
    constexpr std::array<std::string_view, 1> kFlags{"--markdown"};
    const auto args = oa4::cli::parse_args(argv, {}, kFlags, error);
    if (!args || !args->positional.empty()) {
        OA4_LOG_ERROR("cli", "mod lint-rules: {} (usage: mod lint-rules [--markdown])",
                      error.empty() ? "unexpected argument" : error);
        return oa4::cli::kExitUsage;
    }
    if (args->has("--markdown")) {
        oa4::cli::out(oa4::scripting::lint_rules_markdown());
        return oa4::cli::kExitOk;
    }
    std::string text;
    for (const oa4::scripting::LintRule& r : oa4::scripting::lint_rules()) {
        text += std::format("{:<22} {:<8} {}\n", r.id, oa4::scripting::to_string(r.severity), r.summary);
    }
    oa4::cli::out(text);
    return oa4::cli::kExitOk;
}

std::int64_t unix_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// SHA-256 and size of a file, read in chunks.
std::optional<std::string> file_sha256(const fs::path& path, std::uint64_t& size) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    oa4::Sha256 hash;
    std::vector<char> buffer(64 * 1024);
    size = 0;
    while (file) {
        file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto n = static_cast<std::size_t>(file.gcount());
        hash.update(std::string_view(buffer.data(), n));
        size += n;
    }
    if (file.bad()) {
        return std::nullopt;
    }
    return oa4::to_hex(hash.finish());
}

std::optional<std::string> read_text_file(const fs::path& path, std::size_t max_bytes) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec || size > max_bytes) {
        return std::nullopt;
    }
    std::ifstream file(path, std::ios::binary);
    std::string text(static_cast<std::size_t>(size), '\0');
    file.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (!file) {
        return std::nullopt;
    }
    return text;
}

// Default and maximum lifetime of a built index (design 5.2); the parser allows up to 366 days after "generated".
constexpr long long kDefaultExpiresDays = 30;
constexpr long long kMaxExpiresDays = 365;

int index_build(const oa4::cli::ParsedArgs& args) {
    const fs::path dir(args.positional.at(1));
    const auto out = args.value("--out");
    if (!out) {
        OA4_LOG_ERROR("cli", "mod index build: --out <index.json> is required");
        return oa4::cli::kExitUsage;
    }
    std::string base_url = args.value("--base-url").value_or("");
    if (!base_url.empty() && !base_url.starts_with("https://") && !base_url.starts_with("file://")) {
        OA4_LOG_ERROR("cli", "mod index build: --base-url must start with https:// or file://");
        return oa4::cli::kExitUsage;
    }
    if (!base_url.empty() && !base_url.ends_with('/')) {
        base_url += '/';
    }
    const std::int64_t now = unix_now();
    oa4::mods::ModIndex index{.format = oa4::mods::kIndexFormat,
                              .name = args.value("--name").value_or("Local test index"),
                              .sequence = now,
                              .generated = now,
                              .expires = now + kDefaultExpiresDays * 86'400,
                              .mods = {}};
    try {
        if (const auto seq = args.value("--sequence")) {
            index.sequence = std::stoll(*seq);
        }
        if (const auto days = args.value("--expires-days")) {
            // Every index expires (freeze protection, design 5.2): a mirror cannot serve an old one for longer.
            const long long n = std::stoll(*days);
            if (n < 1 || n > kMaxExpiresDays) {
                OA4_LOG_ERROR("cli",
                              "mod index build: --expires-days must be 1..{} (got {}); re-sign the index at least "
                              "once a year",
                              kMaxExpiresDays, n);
                return oa4::cli::kExitUsage;
            }
            index.expires = now + n * 86'400;
        }
    } catch (const std::exception&) {
        OA4_LOG_ERROR("cli", "mod index build: --sequence and --expires-days take whole numbers");
        return oa4::cli::kExitUsage;
    }
    std::error_code ec;
    std::vector<fs::path> zips;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".zip") {
            zips.push_back(entry.path());
        }
    }
    if (ec) {
        OA4_LOG_ERROR("cli", "mod index build: cannot list {}: {}", oa4::log::path_str(dir), ec.message());
        return oa4::cli::kExitSource;
    }
    std::ranges::sort(zips);
    const auto originals = oa4::mods::OriginalFiles::from(oa4::cli::load_edition_db(args));
    std::map<std::string, oa4::mods::IndexMod, std::less<>> mods;
    std::map<std::string, oa4::mods::Semver, std::less<>> newest;
    int failures = 0;
    for (const fs::path& zip : zips) {
        const auto package = oa4::mods::read_package(zip, {.limits = {}, .originals = &originals});
        if (!package.ok()) {
            for (const auto& e : package.errors) {
                oa4::cli::out(std::format("{}: {}\n", package.label(), e.to_string()));
            }
            ++failures;
            continue;
        }
        std::uint64_t size = 0;
        const auto sha = file_sha256(zip, size);
        if (!sha) {
            OA4_LOG_ERROR("cli", "mod index build: cannot read {}", oa4::log::path_str(zip));
            ++failures;
            continue;
        }
        const auto& m = *package.manifest;
        auto& mod = mods[m.id];
        if (std::ranges::any_of(mod.versions, [&](const auto& v) { return v.version == m.version; })) {
            oa4::cli::out(
                std::format("{}: '{}' {} is in the folder twice\n", package.label(), m.id, m.version.to_string()));
            ++failures;
            continue;
        }
        const bool is_newest = mod.versions.empty() ||
                               oa4::mods::compare_versions(m.version, newest[m.id]) == std::strong_ordering::greater;
        if (is_newest) {
            // The metadata of a mod comes from its newest version's manifest.
            newest[m.id] = m.version;
            mod.id = m.id;
            mod.name = m.name;
            mod.description = m.description;
            mod.authors = m.authors;
            mod.license = m.license;
            mod.homepage = m.homepage;
        }
        mod.versions.push_back({.version = m.version,
                                .url = base_url + oa4::log::path_str(zip.filename()),
                                .sha256 = *sha,
                                .size = size,
                                .game = m.game,
                                .package_hash = package.hash});
    }
    if (failures != 0) {
        oa4::cli::out(std::format("mod index build: {} package(s) refused; no index written\n", failures));
        return oa4::cli::kExitError;
    }
    for (auto& [id, mod] : mods) {
        std::ranges::sort(mod.versions, [](const auto& a, const auto& b) {
            return oa4::mods::compare_versions(a.version, b.version) == std::strong_ordering::greater;
        });
        index.mods.push_back(std::move(mod));
    }
    const std::string text = oa4::mods::write_mod_index(index);
    // The result must be an index the game accepts (e.g. file names with spaces are not valid relative URLs).
    if (const auto check = oa4::mods::parse_mod_index(text); !check.ok()) {
        for (const auto& e : check.errors) {
            oa4::cli::out(e + "\n");
        }
        oa4::cli::out("mod index build: the result would not be a valid index; nothing written\n");
        return oa4::cli::kExitError;
    }
    std::ofstream file(fs::path(*out), std::ios::binary | std::ios::trunc);
    file << text;
    if (!file.flush()) {
        OA4_LOG_ERROR("cli", "mod index build: cannot write {}", *out);
        return oa4::cli::kExitError;
    }
    OA4_LOG_INFO("cli", "mod index build: wrote {} ({} mods, sequence {})", *out, index.mods.size(), index.sequence);
    oa4::cli::out(std::format("{}: {} mod(s), sequence {}\nsign it with: minisign -S -m {}\n", *out, index.mods.size(),
                              index.sequence, *out));
    return oa4::cli::kExitOk;
}

int index_verify(const oa4::cli::ParsedArgs& args) {
    const fs::path path = fs::absolute(fs::path(args.positional.at(1)));
    const auto text = read_text_file(path, oa4::mods::kMaxIndexBytes);
    if (!text) {
        OA4_LOG_ERROR("cli", "mod index verify: cannot read {} (missing or larger than {} bytes)",
                      oa4::log::path_str(path), oa4::mods::kMaxIndexBytes);
        return oa4::cli::kExitSource;
    }
    const std::span<const std::uint8_t> bytes(reinterpret_cast<const std::uint8_t*>(text->data()), text->size());
    oa4::mods::ModIndex index;
    if (args.has("--skip-signature")) {
        auto parsed = oa4::mods::parse_mod_index(*text);
        if (!parsed.ok()) {
            for (const auto& e : parsed.errors) {
                oa4::cli::out(e + "\n");
            }
            oa4::cli::out(std::format("{}: invalid index\n", oa4::log::path_str(path)));
            return oa4::cli::kExitError;
        }
        index = std::move(*parsed.index);
        oa4::cli::out("signature: NOT checked (--skip-signature)\n");
    } else {
        std::vector<oa4::mods::MinisignPublicKey> keys(oa4::mods::builtin_index_keys().begin(),
                                                       oa4::mods::builtin_index_keys().end());
        for (const auto& key_file : args.all("--pubkey")) {
            std::string error;
            const auto key_text = read_text_file(fs::path(key_file), oa4::mods::kMaxSignatureFileBytes);
            const auto key = key_text ? oa4::mods::parse_minisign_public_key(*key_text, error) : std::nullopt;
            if (!key) {
                OA4_LOG_ERROR("cli", "mod index verify: {}: {}", key_file, key_text ? error : "cannot read");
                return oa4::cli::kExitUsage;
            }
            keys.push_back(*key);
        }
        fs::path sig_path = path;
        sig_path += ".minisig";
        const auto sig = read_text_file(sig_path, oa4::mods::kMaxSignatureFileBytes);
        if (!sig) {
            oa4::cli::out(std::format("{}: no signature file\n", oa4::log::path_str(sig_path)));
            return oa4::cli::kExitError;
        }
        if (auto e = oa4::mods::verify_index(bytes, *sig, keys, oa4::mods::default_signature_backend(),
                                             oa4::log::path_str(path.filename()), {}, unix_now(), index)) {
            oa4::cli::out(std::format("{}: refused: {}\n", oa4::log::path_str(path), *e));
            return oa4::cli::kExitError;
        }
        oa4::cli::out("signature: OK\n");
        // A "url:" field binds the index to its address; the game checks it, here it is only shown.
        std::string ignored;
        if (const auto parsed = oa4::mods::parse_minisign_signature(*sig, ignored)) {
            if (const auto bound = oa4::mods::trusted_comment_field(parsed->trusted_comment, "url")) {
                oa4::cli::out(std::format("bound to: {} (the game accepts it only from this address)\n",
                                          oa4::log::untrusted(*bound, oa4::mods::kMaxIndexUrlChars)));
            }
        }
    }
    const std::string index_url = oa4::mods::path_to_file_url(path);
    const auto originals = oa4::mods::OriginalFiles::from(oa4::cli::load_edition_db(args));
    int problems = 0;
    int checked = 0;
    for (const auto& mod : index.mods) {
        for (const auto& v : mod.versions) {
            const std::string label = std::format("'{}' {}", mod.id, v.version.to_string());
            std::string error;
            const auto url = oa4::mods::resolve_package_url(index_url, v.url, error);
            const auto file =
                url && url->starts_with("file://") ? oa4::mods::file_url_to_path(*url, error) : std::nullopt;
            if (url && !url->starts_with("file://")) {
                oa4::cli::out(std::format("{}: {} not checked (remote URL)\n", label, *url));
                continue;
            }
            if (!file) {
                oa4::cli::out(std::format("{}: {}\n", label, error));
                ++problems;
                continue;
            }
            std::uint64_t size = 0;
            const auto sha = file_sha256(*file, size);
            if (!sha || size != v.size || *sha != v.sha256) {
                oa4::cli::out(std::format("{}: {} is missing or does not match its size and SHA-256\n", label,
                                          oa4::log::path_str(*file)));
                ++problems;
                continue;
            }
            const auto package = oa4::mods::read_package(*file, {.limits = {}, .originals = &originals});
            if (!package.ok() || package.manifest->id != mod.id || !(package.manifest->version == v.version) ||
                (!v.package_hash.empty() && v.package_hash != package.hash)) {
                oa4::cli::out(std::format("{}: {} is not a valid package with this id, version and package hash\n",
                                          label, oa4::log::path_str(*file)));
                ++problems;
                continue;
            }
            ++checked;
        }
    }
    oa4::cli::out(std::format("{}: {} mod(s), sequence {}, {} package(s) checked, {} problem(s)\n",
                              oa4::log::path_str(path), index.mods.size(), index.sequence, checked, problems));
    return problems == 0 ? oa4::cli::kExitOk : oa4::cli::kExitError;
}

int index_command(std::span<const std::string_view> argv) {
    constexpr std::string_view kUsage =
        "mod index: usage: mod index build <packages-dir> --out <index.json> [--base-url <url>] [--sequence <n>] "
        "[--name <text>] [--expires-days <n>] [--editions <dir>] | mod index verify <index.json> [--pubkey <file>]... "
        "[--skip-signature] [--editions <dir>]";
    constexpr std::array<std::string_view, 7> kValues{"--out",          "--base-url", "--sequence", "--name",
                                                      "--expires-days", "--pubkey",   "--editions"};
    constexpr std::array<std::string_view, 1> kFlags{"--skip-signature"};
    std::string error;
    const auto args = oa4::cli::parse_args(argv, kValues, kFlags, error);
    if (!args || args->positional.size() != 2) {
        OA4_LOG_ERROR("cli", "{}{}", error.empty() ? "" : error + "\n", kUsage);
        return oa4::cli::kExitUsage;
    }
    if (args->positional[0] == "build") {
        return index_build(*args);
    }
    if (args->positional[0] == "verify") {
        return index_verify(*args);
    }
    OA4_LOG_ERROR("cli", "{}", kUsage);
    return oa4::cli::kExitUsage;
}

int run(const oa4::cli::Context& ctx) {
    if (!ctx.args.empty() && ctx.args[0] == "rules") {
        return rules(ctx.args.subspan(1));
    }
    if (!ctx.args.empty() && ctx.args[0] == "check") {
        return check(ctx.args.subspan(1));
    }
    if (!ctx.args.empty() && ctx.args[0] == "lint-rules") {
        return lint_rules(ctx.args.subspan(1));
    }
    if (!ctx.args.empty() && ctx.args[0] == "api") {
        return api(ctx.args.subspan(1));
    }
    if (!ctx.args.empty() && ctx.args[0] == "index") {
        return index_command(ctx.args.subspan(1));
    }
    constexpr std::string_view kUsage =
        "mod: usage: mod validate <folder|zip> [--editions <dir>] | mod check <folder|zip> [--days N] [--strict] "
        "[--migrate-from <version>] [--editions <dir>] | mod list [--mods-dir <dir>] [--edition <id>] [--enable "
        "<id>]... "
        "[--editions <dir>] | mod rules [--markdown] [--exe <_.EXE>] | mod api [--markdown] [--out <file>] | mod "
        "lint-rules [--markdown] | "
        "mod index build|verify ...";
    constexpr std::string_view kValues[] = {"--mods-dir", "--edition", "--enable", "--editions"};
    std::string error;
    const auto args = oa4::cli::parse_args(ctx.args, kValues, {}, error);
    if (!args) {
        OA4_LOG_ERROR("cli", "{}\n{}", error, kUsage);
        return oa4::cli::kExitUsage;
    }
    const auto& pos = args->positional;
    if (pos.size() == 2 && pos[0] == "validate") {
        return validate(*args);
    }
    if (pos.size() == 1 && pos[0] == "list") {
        return list(*args);
    }
    OA4_LOG_ERROR("cli", "{}", kUsage);
    return oa4::cli::kExitUsage;
}

const oa4::cli::Registration kRegistration{
    {.name = "mod",
     .arguments = "validate <folder|zip> | check <folder|zip> [--days N] [--strict] [--migrate-from <version>] | list "
                  "[--mods-dir <dir>] [--edition <id>] [--enable <id>]... | rules [--markdown] [--exe <_.EXE>] | api "
                  "[--markdown] [--out "
                  "<file>] | lint-rules [--markdown] | index build <dir> --out <index.json> [--base-url <url>] | index "
                  "verify <index.json> [--pubkey <file>] [--skip-signature]",
     .summary = "validate a mod package (exit 1 on errors, one per line), check a mod completely (package, rules, "
                "texts, maps, script load, lint, determinism run; exit 1 on errors), list the mods folder with each "
                "mod's status, load order and reason, or print the rule catalogue and options (rules: vanilla values "
                "only with --exe), or print the Lua API reference (api --markdown = docs/modding/lua-api.md), or "
                "build / verify a local mod index (docs/design/mod-index.md)",
     .run = &run}};

}  // namespace
