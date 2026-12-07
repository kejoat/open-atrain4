#pragma once
// The two rule pages of the Extras menu (roadmap M8.2, design docs/design/mod-api.md section 7, decision D2): the model
// behind the windows, without drawing. "Bug fixes" lists every `fix.*` option, grouped by area, each with its own
// switch plus "Fix all" / "None"; "Gameplay tweaks" lists the `tweak.*` options with their number fields. Mods get
// their own entry later (M8.11). At a new game a page edits a RuleOptions; in a running game it edits a view of the
// game's options, which the game sends as set_rule commands (issue #148); the rules that cannot change now are locked.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/sim/commands/execute.hpp"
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

// The reason texts of the running game's locks (#148): nullopt for a rule that may change. The MidGame form gives only
// the static locks (sim::mid_game_locked); the RuleLock form the reason of a refused set_rule.
[[nodiscard]] std::optional<Text> rule_lock_text(sim::MidGame m) noexcept;
[[nodiscard]] std::optional<Text> rule_lock_text(sim::cmd::RuleLock l) noexcept;

enum class RuleMode : std::uint8_t { fixes, tweaks };
enum class RowKind : std::uint8_t { option, number, heading };

// The rule-changing remake extras on the tweaks page (#101): switches of Settings::extras, not rule options. Like the
// other remake settings they act at once, also in a running game (never locked there), and a game
// that used one is marked remake-only ("remake_extras").
inline constexpr std::string_view kExtraAutoConnect = "extra.auto_connect";
inline constexpr std::string_view kExtraStationRails = "extra.station_rails";  // #116
inline constexpr std::string_view kExtraProjectMap = "extra.project_map";
inline constexpr std::string_view kExtraBuildOver = "extra.build_over";
inline constexpr std::string_view kExtraSpBuildOver = "extra.sp_build_over";
inline constexpr std::string_view kExtraReserve = "extra.reserve_buildings";  // #230
// The "Endlosspiel" preset row of the tweaks page (#58): ON switches the four game-end tweaks on, OFF switches them
// off; it shows ON only while all four are on (sim::endless_game).
inline constexpr std::string_view kPresetEndless = "preset.endless";

struct RuleRow {
    RowKind kind = RowKind::option;
    std::string label;      // game encoding
    std::string value;      // "ON", "OFF", "50.000.000 DM", "100 %" or the digits being typed
    int indent = 0;         // 0..2
    bool editable = false;  // the value can be changed (not read-only, a value row)
    // A running game's rule that cannot change now (#148, RulePage::lock_reason): drawn dimmed, no clicks.
    bool locked = false;
    std::string_view id;  // option or extra id (labels, info texts); empty for a heading
    const sim::OptionInfo* info = nullptr;
    bool* extra = nullptr;  // a remake extra's switch (then info is null)
    bool preset = false;    // the Endlosspiel preset (kPresetEndless; info and extra are null)
};

class RulePage {
public:
    // `options` (and `profile`, `extras`, when given) must outlive the page. On the fixes page the profile follows the
    // player: Fix all = all, None = none, a single toggle = custom. With `extras` the tweaks page also lists the
    // rule-changing remake extras (none in a Classic run).
    RulePage(sim::RuleOptions& options, Language language, bool read_only, RuleMode mode,
             FixesProfile* profile = nullptr, Extras* extras = nullptr);
    [[nodiscard]] FixesProfile profile() const noexcept {
        return profile_ != nullptr ? *profile_ : FixesProfile::custom;
    }

    [[nodiscard]] RuleMode mode() const noexcept { return mode_; }
    // The page of a running game (`read_only` of the constructor): no ALLES EIN / AUS, the locked rules take no
    // clicks; the others change the game at once (#148).
    [[nodiscard]] bool read_only() const noexcept { return read_only_; }
    // Why a running game's option cannot change now (#148): the text of the reason, nullopt when it may change (always
    // at a new game). Asks the lock check when one is set, else the option's static class (sim::mid_game_locked).
    using LockCheck = std::function<std::optional<Text>(const sim::OptionInfo&)>;
    void set_lock_check(LockCheck check) { lock_check_ = std::move(check); }
    [[nodiscard]] std::optional<Text> lock_reason(const sim::OptionInfo& info) const;
    // True when `info`'s value cannot change on this page (lock_reason has a value).
    [[nodiscard]] bool locked(const sim::OptionInfo& info) const { return lock_reason(info).has_value(); }
    [[nodiscard]] Language language() const noexcept { return language_; }
    // Every row of the page, in order: a heading per group, then its options (fixes by area; tweaks by topic, the
    // remake extras in the construction group); a number row follows its switch while that is on.
    [[nodiscard]] std::vector<RuleRow> rows() const;
    // Whether a switch row is on: an option, a remake extra or the preset (all four game-end tweaks on).
    [[nodiscard]] bool on(const RuleRow& row) const;

    // Value click: a switch toggles, a number field starts being typed (a field being typed is committed first). No
    // effect on a locked rule (a running game's, #148); the remake extras always switch.
    void activate(const RuleRow& row);
    // Digits and backspace go to the number field being typed (the value changes on commit); true when the key was
    // used.
    bool key(char c);
    // "Fix all": every `fix.*` option on (fixes page only). No effect when read-only.
    void fix_all();
    // "All on" (ALLES EIN, #103): every switch of this page on (fixes: = fix_all; tweaks: every tweak and the remake
    // extras). No effect when read-only.
    void all_on();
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
    Extras* extras_;
    LockCheck lock_check_;
    const sim::OptionInfo* edit_ = nullptr;  // number field being typed
    std::string typed_;
    std::string hint_;
};

}  // namespace oa4::app
