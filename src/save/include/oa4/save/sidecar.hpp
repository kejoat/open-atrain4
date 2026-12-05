#pragma once
// OPENA4.JSON: data the original's files have no place for (ADR 0006). The original never reads it. Unknown keys of
// newer releases are kept and written back unchanged, so an older release cannot destroy them.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/save/json.hpp"
#include "oa4/sim/rules.hpp"

namespace oa4::save {

inline constexpr std::uint32_t kSidecarVersion = 1;  // bump with a migration step when the layout changes
inline constexpr std::string_view kSidecarFileName = "OPENA4.JSON";

struct Sidecar {
    std::uint32_t version = kSidecarVersion;  // save-format version of the writer
    std::string release;                      // release of the remake that wrote it ("" = unknown)
    bool vanilla = true;            // false: options or mods are active ("remake only" when not representable)
    Json options = Json::object();  // active rule options by id (options_to_json)
    std::string rules_hash;         // effective rules hash of the game (sim/rule_set.hpp; "" = not recorded)
    Json mods = Json::array();      // mods with versions and hashes (placeholder until M8)
    Json unknown = Json::object();  // top-level keys this release does not know, in source order

    // True when the file was written by a newer sidecar version (the caller warns, loading continues).
    [[nodiscard]] bool newer_than_supported() const noexcept { return version > kSidecarVersion; }

    // Throws formats::FormatError for malformed JSON or a top level that is not an object.
    [[nodiscard]] static Sidecar from_json_text(std::string_view text);
    [[nodiscard]] std::string to_json_text() const;
};

// The "options" object: every switch that is on as "<id>": true, each parameter of such a switch as "<id>": number
// (sim::active_options order). Vanilla = {}.
[[nodiscard]] Json options_to_json(const sim::RuleOptions& options);
// Reads an "options" object. Switches that are false are ignored; unknown ids, wrong value kinds and numbers out of
// range are skipped with a message in `problems` (and a warning in the log). The version-1 names "bank_always_open"
// and "no_tax" of release 0.x are read as tweak.bank_always_open / tweak.no_tax.
[[nodiscard]] sim::RuleOptions options_from_json(const Json& json, std::vector<std::string>* problems = nullptr);

}  // namespace oa4::save
