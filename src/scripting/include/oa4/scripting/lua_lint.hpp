#pragma once
// Static checks of mod Lua sources for `openA4-cli mod check` (roadmap M8.14, docs/modding/mod-check.md): a small Lua
// tokenizer (comments and strings skipped) and rules for what the sandbox does not have, floats and iteration order in
// the deterministic sim context, game state kept outside oa4.storage, unknown oa4.* names, rule keys and commands.
//
// The rules are heuristics that point at a line; the real proof is the sandbox load and the determinism run of
// `mod check`. The rule list is the single source of the table in docs/modding/mod-check.md
// (`openA4-cli mod lint-rules --markdown`, ctest cli.lint-rules-doc).
//
//   const LintResult r = lint_lua(text, Context::sim);
//   for (const LintFinding& f : r.findings) { ... f.line, f.rule, f.message ... }

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/scripting/sandbox.hpp"

namespace oa4::scripting {

enum class LintSeverity : std::uint8_t {
    error,    // the call fails when it runs, or the name does not exist
    warning,  // works, but can make the game take another course on another PC or after a save/load
};

[[nodiscard]] std::string_view to_string(LintSeverity severity) noexcept;

struct LintRule {
    std::string_view id;  // stable, printed in brackets after each finding
    LintSeverity severity = LintSeverity::error;
    std::uint8_t contexts = 3;  // api.hpp kInSim / kInUi bits
    std::string_view summary;
};

// Every rule, in the order of the reference table. "text-key" is applied by mod check (it needs the mod's texts).
[[nodiscard]] std::span<const LintRule> lint_rules() noexcept;
[[nodiscard]] const LintRule* find_lint_rule(std::string_view id) noexcept;
// The table of docs/modding/mod-check.md between its generated-part markers.
[[nodiscard]] std::string lint_rules_markdown();

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct LintFinding {
    std::string_view rule{};
    LintSeverity severity = LintSeverity::error;
    int line = 0;
    std::string message{};
};

// A literal text key passed to oa4.text, oa4.messages.show, oa4.ui.message or oa4.ui.extras_entry.
struct TextKeyUse {
    int line = 0;
    std::string function{};
    std::string key{};
};

struct LintResult {
    std::vector<LintFinding> findings{};  // in source order, at most one per rule and line
    std::vector<TextKeyUse> text_keys{};
};
// NOLINTEND(readability-redundant-member-init)

// Checks one Lua source file of a mod for `context` (the ui main script and, in a mod without a sim script, every
// file: ui; everything else: sim). Never throws on bad input: an unterminated string or comment ends the scan with an
// error finding (the sandbox load reports the syntax error itself).
[[nodiscard]] LintResult lint_lua(std::string_view source, Context context);

}  // namespace oa4::scripting
