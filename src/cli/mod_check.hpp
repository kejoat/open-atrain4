#pragma once
// `openA4-cli mod check <folder|zip>` (roadmap M8.14, docs/modding/mod-check.md): everything a mod author can check
// without the game data, in stages:
//
//   package      the package rules and mod.json (as `mod validate`); later stages need a valid package
//   compat       this OpenA4 version and Lua API against `game` / `api`; missing dependencies are warnings (the mod
//                is checked alone)
//   rules        every rules/*.json over the rule catalogue (keys, integer values, ranges; EXE keys are checked
//                against their ranges with placeholder values, not against your EXE)
//   texts        texts/de.json and texts/en.json (format, characters of the game font)
//   maps         maps/*/map.json and the original-file guard
//   scripts      the sim and ui scripts load in the sandbox (syntax, require, registration of hooks)
//   lint         static rules over every .lua file (scripting/lua_lint.hpp) and the literal text keys
//   determinism  the sim script on a synthetic economy (no map, no game data) for N days: twice, and once with a
//                save/load in the middle; game state, storage and messages must match every game hour
//   migrate      only with --migrate-from <version>: a save "written by" that version is loaded, so game.migrate runs
//
// Errors make the check fail; warnings point at things that work but are risky (`--strict` fails on them too).

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "oa4/mods/package.hpp"

namespace oa4::cli {

enum class CheckSeverity : std::uint8_t { error, warning };

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct CheckFinding {
    CheckSeverity severity = CheckSeverity::error;
    std::string stage{};    // package, compat, rules, texts, maps, scripts, lint, determinism
    std::string where{};    // "scripts/main.lua:12", "rules/upkeep.json /set/x", "mod.json /id" or ""
    std::string message{};  // one line
    std::string rule{};     // lint rule id or ""
    std::string detail{};   // more lines (a Lua traceback), may be empty

    // "error   scripts      scripts/main.lua:3: ... [rule]" plus the detail lines, indented.
    [[nodiscard]] std::string to_string() const;
};

struct CheckOptions {
    const mods::OriginalFiles* originals = nullptr;  // original-file guard (nullptr: not checked)
    std::uint32_t days = 120;                        // determinism run; 0 = no run
    std::string migrate_from{};                      // non-empty: also run game.migrate as from this mod version
};

struct CheckReport {
    std::string label{};  // the package as logs name it
    std::string id{};
    std::string version{};
    std::string hash{};
    std::vector<std::string> notes{};  // what each stage checked ("rules: 1 file, 3 keys set")
    std::vector<CheckFinding> findings{};

    [[nodiscard]] std::size_t count(CheckSeverity severity) const noexcept;
};
// NOLINTEND(readability-redundant-member-init)

[[nodiscard]] CheckReport check_mod(const std::filesystem::path& path, const CheckOptions& options);

}  // namespace oa4::cli
