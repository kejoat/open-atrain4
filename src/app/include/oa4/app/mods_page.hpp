#pragma once
// The mod manager (roadmap M8.11, design docs/design/mod-api.md 8.2 / 9.1, owner decision D3 (c)): System > Mods.
//
// ModsPage is the logic behind the window (no drawing): the installed mods with their status, the details of one mod,
// the player's choices (enabled, order, default settings) and the D3 (c) rule: mods that change the game itself can
// only be changed outside a running game, cosmetic ones at any time. build_mods_window() draws it in the original's
// window style (app_window.hpp). Every error state of a package or of the resolver is a row with its reason; nothing
// here throws for bad mods.
//
// In a running game the page also lists the Extras entries of the mods' ui scripts (oa4.ui.extras_entry, design
// 6.4: "the mod's page in the Extras menu"): a mod with entries gets an EXTRAS page; choosing an entry closes the
// window and runs its callback. SUPPORT-PAKET / SUPPORT BUNDLE writes the support bundle (as openA4-cli
// support-bundle) into the user folder and shows where.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "oa4/app/app_window.hpp"
#include "oa4/app/game_mods.hpp"
#include "oa4/app/mod_index_page.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/mods/resolver.hpp"
#include "oa4/scripting/mods_ui.hpp"

namespace oa4::app {

enum class ModState : std::uint8_t {
    on,                  // loads
    off,                 // installed, not enabled
    error,               // rejected package, conflict, cycle, enabled but not installed
    incompatible,        // game / API / edition does not fit
    missing_dependency,  // a dependency is missing, disabled, excluded or out of range
};

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ModRow {
    std::string id{};
    std::string name{};     // manifest name in the menu language, or the file name of a broken package
    std::string version{};  // "" when unknown
    ModState state = ModState::off;
    std::string reason{};  // why the state is not "on" (with the values), UTF-8; empty for on / off
    std::string file{};    // package file or folder name
    const mods::Package* package = nullptr;
    bool game_affecting = false;
    bool enabled = false;  // in the player's enabled list
};

struct ModSettingRow {
    std::string id{};
    std::string name{};   // UTF-8
    std::string value{};  // "ON", "OFF", "5", the choice
};
// NOLINTEND(readability-redundant-member-init)

class ModsPage {
public:
    // `mods`: the installed mods of the game (may have no catalog); `choices`: the player's selection, edited here;
    // `running`: a game is running (D3 (c): changes to game-affecting mods are refused).
    ModsPage(std::shared_ptr<const GameMods> mods, ModChoices choices, Language language, bool running);

    [[nodiscard]] const std::vector<ModRow>& rows() const noexcept { return rows_; }
    [[nodiscard]] const ModChoices& choices() const noexcept { return choices_; }
    [[nodiscard]] Language language() const noexcept { return language_; }
    [[nodiscard]] bool running() const noexcept { return running_; }

    // Selection: index into rows(), -1 for none. Moving keeps it inside the list.
    [[nodiscard]] int selected() const noexcept { return selected_; }
    void select(int row);
    void select_step(int step);
    [[nodiscard]] const ModRow* current() const noexcept;
    // The selected row cannot be changed now (running game and a game-affecting mod).
    [[nodiscard]] bool locked(const ModRow& row) const noexcept;

    // Actions on the selected row; false (with message() set) when refused. Each change that works updates choices(),
    // the statuses and changed().
    bool toggle();
    bool move(int delta);  // -1 up, +1 down within the enabled mods
    // Last refusal or confirmation, UTF-8, shown under the list; empty = none.
    [[nodiscard]] const std::string& message() const noexcept { return message_; }

    // Details of the selected row, wrapped to `columns` characters, in the game's encoding.
    [[nodiscard]] std::vector<std::string> detail_lines(std::size_t columns) const;

    // Settings of the selected mod and the page of them (the "mod settings" button).
    [[nodiscard]] bool has_settings() const noexcept;
    [[nodiscard]] std::vector<ModSettingRow> setting_rows() const;
    // Steps setting `index` of the selected mod: boolean toggles, integer +-1 (wraps min..max), choice next / previous.
    bool step_setting(std::size_t index, int delta);

    // Extras entries of the mods' ui scripts in the running game (empty outside a game); set by the game.
    void set_extras(std::vector<scripting::ExtrasEntry> entries) { extras_ = std::move(entries); }
    // The entries of the selected mod, in the order the script added them.
    [[nodiscard]] std::vector<scripting::ExtrasEntry> extras() const;
    [[nodiscard]] bool has_extras() const;

    // The choices differ from those the page was opened with / from the stored ones in a way that needs a new game.
    [[nodiscard]] bool changed() const noexcept { return !(choices_ == initial_); }
    // A game-affecting mod changed: applies to the next new game only (D3 (c)).
    [[nodiscard]] bool game_change_pending() const noexcept { return game_changed_; }
    // A newly enabled mod brings maps that only appear after a restart.
    [[nodiscard]] bool restart_for_maps() const noexcept { return maps_need_restart_; }
    // The mods folder was read again (a package was installed from the online index): new rows, same choices.
    void reload(std::shared_ptr<const GameMods> mods);

private:
    void rebuild();
    [[nodiscard]] std::vector<std::string> enabled_list() const;
    [[nodiscard]] const std::vector<std::string>& rule_keys(const mods::Package& package) const;
    [[nodiscard]] std::string settings_value_text(const mods::Setting& s, const ModSettingValue& v) const;
    [[nodiscard]] ModSettingValue effective_setting(const std::string& mod, const mods::Setting& s) const;

    std::shared_ptr<const GameMods> mods_;
    ModChoices choices_;
    ModChoices initial_;
    Language language_;
    bool running_;
    std::vector<const mods::Package*> available_;
    mods::Resolution resolution_;
    std::vector<ModRow> rows_;
    int selected_ = -1;
    std::string message_;
    std::vector<scripting::ExtrasEntry> extras_;
    bool game_changed_ = false;
    bool maps_need_restart_ = false;
    mutable std::map<std::string, std::vector<std::string>> rule_key_cache_;  // by package hash
};

// What the window needs from the game.
struct ModsHooks {
    // A change happened: store the choices (openA4.json). Called after every change that works.
    std::function<void(const ModChoices&)> changed;
    // Opens the mods folder in the file manager; false when that is not possible.
    std::function<bool()> open_folder;
    // The window content changed: replace caption and buttons of the open window (WindowHost) with `fresh`.
    std::function<void(const ModalWindow& fresh)> refresh;
    // The Online page (mod index, design docs/design/mod-index.md); empty = no ONLINE button.
    std::function<std::unique_ptr<OnlinePage>()> make_online;
    // The online settings changed (store openA4.json).
    std::function<void(const ModIndexSettings&)> online_settings;
    // A package was installed from the index: read the mods folder again (ModsPage::reload).
    std::function<void()> installed;
    // Text of the system clipboard (PASTE while editing the URL or key); empty = no clipboard.
    std::function<std::string()> clipboard;
    // Set by build_mods_window: call once per frame; picks up finished online jobs and refreshes the window. Returns
    // true when it did.
    std::shared_ptr<std::function<bool()>> poll = std::make_shared<std::function<bool()>>();
    // The player chose Extras entry `id` (ExtrasEntry::id); the window closes and the game runs its callback.
    std::function<void(int id)> activate_extras;
    // SUPPORT-PAKET: the window closes, the game writes the bundle and shows where.
    std::function<void()> support_bundle;
};

// The Mods window at `at` (canvas coordinates) for `page`. The page and hooks must outlive the window.
[[nodiscard]] ModalWindow build_mods_window(ModsPage& page, const ModsHooks& hooks, render::Point at);

inline constexpr render::Size kModsWindowSize{600, 362};
inline constexpr std::int32_t kModsWindowId =
    2090;  // background id (the remake's windows use 2000.., the original's stay below)

}  // namespace oa4::app
