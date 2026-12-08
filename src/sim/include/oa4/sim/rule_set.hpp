#pragma once
// RuleSet: the catalogue of every tunable number of the rules (design docs/design/mod-api.md section 7, roadmap
// M8.1) with a stable key, the original field's type and range, where the vanilla value comes from and the spec
// section, plus the current values and the effective rules hash.
//
// Vanilla values come from two places:
// - "exe": a DGROUP field of the player's own _.EXE, read at run time into transport::Tables / city::CityTables. The
//   repository never contains these values (ADR 0002, 0009); without tables they are unknown.
// - "spec": a constant the code uses (an immediate of the original's code) as the spec names it.
// Range = what the original's field can hold (u8, i8, u16, i16, i32, or the bits of a bit field), so values patched by
// mods (M8.6) stay representable in the original's files. Patched values reach the simulation in two ways: spec keys
// through RuleParams (rule_params.hpp, RuleOptions::params), EXE keys through the tables (apply_to).
//
// Effective rules hash: SHA-256 of a canonical text of the catalogue version, every key = value and every active
// rule option (rules.hpp). With vanilla values and no options it equals vanilla_rules_hash() of the same tables.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/sim/currency.hpp"
#include "oa4/sim/rules.hpp"

namespace oa4::sim {

namespace transport {
class Tables;
}
namespace city {
class CityTables;
}

// Bump when keys, types, ranges or the canonical text change: every rules hash changes with it.
inline constexpr unsigned kRulesCatalogueVersion = 3;  // 2: economy.milestone2.<n>.down, 3: economy.currency

enum class RuleType : std::uint8_t { u8, i8, u16, i16, i32, bits };
enum class RuleSource : std::uint8_t { spec, exe_transport, exe_city };

struct RuleDef {
    std::string key;     // e.g. "transport.model.18.fare"
    std::string family;  // key pattern with placeholders, e.g. "transport.model.<m>.fare"
    std::string index;   // the family's index ranges as text, e.g. "m = 0..54" ("" for single keys)
    std::string where;   // vanilla source as text: "DS:0x00EA + 2m" (exe) or "spec constant"
    RuleType type = RuleType::i32;
    std::int64_t min = 0;
    std::int64_t max = 0;
    RuleSource source = RuleSource::spec;
    std::uint32_t ds = 0;       // exe: DGROUP offset of the field
    std::uint8_t mask = 0;      // bits: mask of the field inside its byte (value = (byte & mask) >> shift)
    std::int64_t constant = 0;  // spec: the value the code uses
    std::string_view spec;      // spec reference
    std::string_view summary;   // what the number does
};

[[nodiscard]] std::string_view to_string(RuleType type) noexcept;
[[nodiscard]] std::string_view to_string(RuleSource source) noexcept;

class RuleSet {
public:
    // The catalogue in its fixed order (families in the order of the docs, keys by index inside a family).
    [[nodiscard]] static std::span<const RuleDef> catalogue();
    [[nodiscard]] static const RuleDef* find(std::string_view key);

    // Vanilla values: spec constants, and the EXE fields from the tables (null tables: those keys stay unknown). The
    // money keys take the values of `currency`, the edition whose EXE the tables come from (currency.hpp, #274).
    [[nodiscard]] static RuleSet vanilla(const transport::Tables* transport, const city::CityTables* city,
                                         Currency currency = Currency::dm);

    [[nodiscard]] bool exe_loaded() const noexcept { return exe_loaded_; }
    // Value of `key`; nullopt for an unknown key or an EXE value without tables.
    [[nodiscard]] std::optional<std::int64_t> get(std::string_view key) const;
    // Sets `key` after the range check; false (and `error` filled) for an unknown key, an out-of-range value or an
    // EXE key of a set without tables.
    bool set(std::string_view key, std::int64_t value, std::string* error = nullptr);

    // The spec-constant keys as the numbers the simulation reads (rule_params.hpp). Vanilla set = RuleParams{}.
    [[nodiscard]] RuleParams params() const;
    // Writes every EXE key back into the tables the simulation reads (call before the world is built from them).
    // Without loaded EXE values it does nothing. Keys that were never changed leave the table bytes as they are.
    void apply_to(transport::Tables& transport, city::CityTables& city) const;
    // Keys whose value differs from `vanilla` (same catalogue), in catalogue order.
    [[nodiscard]] std::vector<std::string> changed_keys(const RuleSet& vanilla) const;

    // Canonical text: "openA4-rules <version>\n", then "exe=<0|1>\n", every "key=value\n" (EXE keys "key=?" without
    // tables), then "option.<id>=<value>\n" for every active option (rules.hpp active_options()).
    [[nodiscard]] std::string canonical(const RuleOptions& options) const;
    // "sha256:<64 hex digits>" of canonical().
    [[nodiscard]] std::string hash(const RuleOptions& options) const;

private:
    std::vector<std::int64_t> values_;
    bool exe_loaded_ = false;
};

// Hash of the vanilla rules of these tables with no options (what a game without options and mods records).
[[nodiscard]] std::string vanilla_rules_hash(const transport::Tables* transport, const city::CityTables* city,
                                             Currency currency = Currency::dm);

}  // namespace oa4::sim
