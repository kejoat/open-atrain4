#pragma once
// The two rule pages of the Extras menu (roadmap M8.2, design docs/design/mod-api.md section 7, decision D2): the model
// behind the windows, without drawing. "Bug fixes" lists every `fix.*` option, grouped by area, each with its own
// switch plus "Fix all" / "None"; "Gameplay tweaks" lists the `tweak.*` options with their number fields. Mods get
// their own entry later (M8.11). At a new game a page edits a RuleOptions; in a running game it only shows the game's
// options (read-only).
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/sim/rules.hpp"

namespace oa4::app {

struct RuleGroup {
    std::string_view area;  // the area of the ids: "fix.<area>.<name>"
    std::string_view de;
    std::string_view en;
};

// The groups in display order.
[[nodiscard]] std::span<const RuleGroup> rule_groups() noexcept;

// Short label of an option (switch or parameter) in the game's encoding; empty for an id without a label.
[[nodiscard]] std::string rule_option_label(std::string_view id, Language language);

// Longer explanation of an option for the info box: the quirk of the original and what the option changes, paragraphs
// separated by '\n' (game encoding); empty for an id without one.
[[nodiscard]] std::string rule_option_detail(std::string_view id, Language language);
// Greedy word wrap into lines of at most `columns` characters (a longer word stays whole); '\n' starts a paragraph,
// with a blank line between paragraphs.
[[nodiscard]] std::vector<std::string> wrap_text(std::string_view text, std::size_t columns);

enum class RuleMode : std::uint8_t { fixes, tweaks };
enum class RowKind : std::uint8_t { option, number, heading };

struct RuleRow {
    RowKind kind = RowKind::option;
    std::string label;      // game encoding
    std::string value;      // "ON", "OFF", "50.000.000 DM", "100 %" or the digits being typed
    int indent = 0;         // 0..1
    bool editable = false;  // the value can be changed (not read-only, a value row)
    const sim::OptionInfo* info = nullptr;
};

class RulePage {
public:
    // `options` (and `profile`, when given) must outlive the page. On the fixes page the profile follows the player:
    // Fix all = all, None = none, a single toggle = custom.
    RulePage(sim::RuleOptions& options, Language language, bool read_only, RuleMode mode,
             FixesProfile* profile = nullptr);
    [[nodiscard]] FixesProfile profile() const noexcept {
        return profile_ != nullptr ? *profile_ : FixesProfile::custom;
    }

    [[nodiscard]] RuleMode mode() const noexcept { return mode_; }
    [[nodiscard]] bool read_only() const noexcept { return read_only_; }
    // Every row of the page, in order (fixes: a heading per area, then its options; all are always shown).
    [[nodiscard]] std::vector<RuleRow> rows() const;

    // Value click: a switch toggles, a number field starts being typed (a field being typed is committed first). No
    // effect when read-only.
    void activate(const RuleRow& row);
    // Digits and backspace go to the number field being typed (the value changes on commit); true when the key was
    // used.
    bool key(char c);
    // "Fix all": every `fix.*` option on (fixes page only). No effect when read-only.
    void fix_all();
    // "None" / "All off": every option of this page off. No effect when read-only.
    void clear_all();
    // Enter or a click elsewhere (issue #104): the typed digits become the value, clamped to the option's range (then
    // hint() says so); nothing typed keeps the value. Ends the edit.
    void finish_edit();
    // Esc: ends the edit, the value stays as it was.
    void cancel_edit() noexcept;
    [[nodiscard]] bool editing() const noexcept { return edit_ != nullptr; }
    // Note of the last commit (game encoding), e.g. that the value was clamped to the range; empty otherwise.
    [[nodiscard]] const std::string& hint() const noexcept { return hint_; }

    [[nodiscard]] const sim::RuleOptions& options() const noexcept { return *options_; }

private:
    [[nodiscard]] std::string number_text(const sim::OptionInfo& info) const;
    void set_all(bool on);

    sim::RuleOptions* options_;
    Language language_;
    bool read_only_;
    RuleMode mode_;
    FixesProfile* profile_;
    const sim::OptionInfo* edit_ = nullptr;  // number field being typed
    std::string typed_;
    std::string hint_;
};

}  // namespace oa4::app
