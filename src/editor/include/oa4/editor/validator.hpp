#pragma once
// Map validator (docs/design/map-editor.md 4, roadmap M9.10): "will this load and run in the original?". A catalogue
// of rules, each with an id, a tier, a default severity and a spec reference; validate() runs them over a Document and
// returns findings with cell coordinates so the UI can jump to the cell.
//
// Tiers: format (F: breaking it corrupts the original's buffers), buildable (B: a player could not have built it with
// the game's tools), remake-only (R: data DOSBox ignores). Severities follow E3: F = error, B = warning, R = info.
// Rules marked `oddity` are known to fire on shipped maps; on an unchanged document opened from an original folder
// their findings are reported as info, so "the 12 original maps report no format errors" stays true and edited copies
// still get the full severity.
//
// E7 (DC counters): F-DC-MISMATCH is info on an unchanged original (kept byte-identical), a warning on an edited
// document, whose save() repairs the counters (Document::dc_repairs lists them).

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/editor/document.hpp"

namespace oa4::editor {

enum class RuleTier : std::uint8_t { format, buildable, remake_only };
enum class Severity : std::uint8_t { error, warning, info };

[[nodiscard]] std::string_view tier_name(RuleTier t) noexcept;
[[nodiscard]] std::string_view severity_name(Severity s) noexcept;

struct RuleInfo {
    std::string_view id;  // stable, e.g. "F-TERRAIN-SPREAD"
    RuleTier tier;
    Severity severity;         // default severity
    std::string_view spec;     // where the rule comes from
    std::string_view summary;  // one line
    bool oddity;               // fires on shipped maps; info there (see above)
    bool needs_tables;         // only checked with the EXE's transport tables (ValidateOptions::track_kinds)
};

// All rules in catalogue order.
[[nodiscard]] std::span<const RuleInfo> rule_catalogue() noexcept;
[[nodiscard]] const RuleInfo* find_rule(std::string_view id) noexcept;

struct Finding {
    std::string_view rule;  // RuleInfo::id
    Severity severity = Severity::error;
    int x = -1;  // cell to jump to; -1 when the finding has no cell
    int y = -1;
    std::string message{};  // with the values
    [[nodiscard]] bool has_cell() const noexcept { return x >= 0 && y >= 0; }
};

struct ValidateOptions {
    // Check track kinds against the transport tables of the document (needs the player's EXE; synthetic tables are
    // all zero, which would pass trivially).
    bool track_kinds = false;
};

// Runs every rule; findings are ordered by rule, then by cell (y, x).
[[nodiscard]] std::vector<Finding> validate(const Document& doc, const ValidateOptions& options = {});
// Folder rules (4.10) on a folder that may not even open: all 13 files present with exactly their sizes.
[[nodiscard]] std::vector<Finding> validate_folder(const std::filesystem::path& folder);

[[nodiscard]] unsigned count_severity(std::span<const Finding> findings, Severity s) noexcept;

// docs/modding/map-rules.md: the generated table of the catalogue (`openA4-cli map rules`).
[[nodiscard]] std::string rules_markdown();

}  // namespace oa4::editor
