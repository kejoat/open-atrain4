#pragma once
// Rule patches from data mods (design docs/design/mod-api.md section 7, roadmap M8.6, docs/modding/rule-patches.md).
//
// A mod lists rule files in `contents.rules`; each is `{ "set": { "<RuleSet key>": <integer>, ... } }`. The files are
// merged over the RuleSet in load order (mods in resolver order, files in manifest order):
//  - A file is applied all or nothing: an unknown key, a value that is not an integer, a value outside the key's
//    range (what the original's field can hold), an EXE key without loaded EXE tables, an unknown top-level
//    property or invalid JSON rejects the whole file. Every problem is logged (WARN, module "mods") with mod id and
//    version, file, JSON pointer and value (decision D5); the game goes on without that file.
//  - A key that an earlier file already set (same mod or another) is a conflict: the later file wins and a WARN names
//    both, with their values. Setting a key to the value it already has is not a conflict.
// The patched RuleSet is then handed to the simulation (sim::RuleSet::params(), apply_to()).

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "oa4/mods/resolver.hpp"
#include "oa4/mods/zip_reader.hpp"
#include "oa4/sim/rule_set.hpp"

namespace oa4::mods {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct RulePatchProblem {
    std::string mod{};      // "id version"
    std::string file{};     // path inside the package
    std::string pointer{};  // JSON pointer into the file ("" = the file itself)
    std::string message{};  // what is wrong, with the value
    [[nodiscard]] std::string to_string() const;
};

struct RuleConflict {
    std::string key{};
    std::string first_mod{};  // "id version"
    std::string first_file{};
    std::int64_t first_value = 0;
    std::string second_mod{};  // the later one: its value is used
    std::string second_file{};
    std::int64_t second_value = 0;
    [[nodiscard]] std::string to_string() const;
};

struct RulePatchReport {
    std::size_t files_applied = 0;
    std::size_t keys_set = 0;                   // key assignments that were applied (a conflict counts twice)
    std::vector<std::string> rejected_files{};  // "id version: path"
    std::vector<RulePatchProblem> problems{};   // every reason a file was rejected
    std::vector<RuleConflict> conflicts{};

    [[nodiscard]] bool clean() const noexcept { return problems.empty() && conflicts.empty(); }
};
// NOLINTEND(readability-redundant-member-init)

// Applies rule files one at a time (the order of the calls is the load order).
class RulePatcher {
public:
    explicit RulePatcher(sim::RuleSet& set) : set_(&set) {}

    // `mod` = "id version" for the messages. Returns true when the file was applied.
    bool apply_file(std::string_view mod, std::string_view file, std::string_view json_text);

    // Records a file that could not even be read (counts like an invalid one).
    void reject(std::string_view mod, std::string_view file, std::string message);

    [[nodiscard]] const RulePatchReport& report() const noexcept { return report_; }

private:
    struct Owner {
        std::string mod;
        std::string file;
        std::int64_t value = 0;
    };
    sim::RuleSet* set_;
    RulePatchReport report_;
    std::unordered_map<std::string, Owner> owners_;
};

// Reads the `contents.rules` files of every mod of `load_order` and applies them to `set`. A file that cannot be
// read is a rejected file like an invalid one.
RulePatchReport apply_rule_patches(sim::RuleSet& set, std::span<const LoadedMod> load_order,
                                   const PackageLimits& limits = {});

}  // namespace oa4::mods
