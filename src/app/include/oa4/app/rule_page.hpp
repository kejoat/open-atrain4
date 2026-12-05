#pragma once
// The "Rule options" page of the Extras menu (roadmap M8.2, design docs/design/mod-api.md section 7, decision D2):
// the model behind the window, without drawing. A master switch "fix original bugs", an expandable list of all
// `fix.*` options grouped by area, and the `tweak.*` options with their number fields. At a new game the page edits a
// RuleOptions; in a running game it only shows the game's options (read-only).
//
// Group visibility (owner decision D2): every fix is implemented, but a group is shown only once the owner approved
// it. `RuleGroup::visible` is the per-group flag; today every group is visible. A hidden group is not listed and the
// master switch leaves its options alone, so they stay off.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/sim/rules.hpp"

namespace oa4::app {

struct RuleGroup {
    std::string_view area;  // the area of the ids: "fix.<area>.<name>"
    std::string_view de;
    std::string_view en;
    bool visible = true;  // owner approval of the group (D2); true until the owner decides otherwise
};

// The groups in display order.
[[nodiscard]] std::span<const RuleGroup> rule_groups() noexcept;

// Short label of an option (switch or parameter) in the game's encoding; empty for an id without a label.
[[nodiscard]] std::string rule_option_label(std::string_view id, Language language);

enum class RowKind : std::uint8_t { master, group, option, number, heading };

struct RuleRow {
    RowKind kind = RowKind::option;
    std::string label;  // game encoding
    std::string value;  // "EIN", "AUS", "TEILS", "50.000.000 DM", "100 %" or the digits being typed
    int indent = 0;     // 0..2
    bool expandable = false;
    bool expanded = false;
    bool editable = false;  // the value can be changed (not read-only, a value row)
    std::size_t group = 0;  // RowKind::group, and options: index into the groups
    const sim::OptionInfo* info = nullptr;
};

class RulePage {
public:
    // `options` must outlive the page. `groups` defaults to rule_groups() (tests pass their own visibility).
    RulePage(sim::RuleOptions& options, Language language, bool read_only,
             std::span<const RuleGroup> groups = rule_groups());

    [[nodiscard]] bool read_only() const noexcept { return read_only_; }
    // Every row that is currently shown (collapsed groups hide their options), in order.
    [[nodiscard]] std::vector<RuleRow> rows() const;

    // Expand / collapse the master list, a group or nothing (other rows). Also valid when read-only.
    void toggle_expand(const RuleRow& row);
    // Value click: switches toggle (master and groups: all on, or all off when all are on), a number field starts
    // being typed. No effect when read-only.
    void activate(const RuleRow& row);
    // Digits and backspace go to the number field being typed; true when the key was used.
    bool key(char c);
    // Back to the original: every option off. No effect when read-only.
    void clear_all();
    void finish_edit() noexcept;
    [[nodiscard]] bool editing() const noexcept { return edit_ != nullptr; }

    [[nodiscard]] const sim::RuleOptions& options() const noexcept { return *options_; }

    // Shared state of a switch group: how many of its (visible) options are on.
    struct Tally {
        std::size_t on = 0;
        std::size_t total = 0;
    };
    [[nodiscard]] Tally tally_all() const;
    [[nodiscard]] Tally tally_group(std::size_t group) const;

private:
    [[nodiscard]] std::size_t group_of(const sim::OptionInfo& info) const noexcept;
    [[nodiscard]] std::string tri_state(Tally t) const;
    [[nodiscard]] std::string number_text(const sim::OptionInfo& info) const;
    void set_group(std::size_t group, bool on);

    sim::RuleOptions* options_;
    Language language_;
    bool read_only_;
    std::span<const RuleGroup> groups_;
    bool master_expanded_ = false;
    std::vector<bool> group_expanded_;
    const sim::OptionInfo* edit_ = nullptr;  // number field being typed
    std::string typed_;
};

}  // namespace oa4::app
