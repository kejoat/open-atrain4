#pragma once
// The mods of a game (roadmap M8.10, design docs/design/mod-api.md 9.1, owner decision D3 (c)): game-affecting
// content (rule patches, maps, sim scripts and their settings) is fixed per game, cosmetic content (pictures, sounds,
// texts, ui scripts) follows the installed mods.
//
//   new game   every installed game-affecting mod with its default settings; rule patches, then game.init
//   save       one OPENA4.JSON record per mod (version, package hash, API, settings, storage, generator, suspension)
//              plus the hook events waiting for the next flush; records of missing mods are written back unchanged
//   load       the recorded mods that are installed, in load order, with their saved settings; game.migrate for
//              another version, then game.load; missing or changed mods are listed for a dialog (comparison())
//
// The player's selection (mod manager, M8.11; ModChoices in user_data.hpp) decides which installed mods are enabled,
// their order and the default settings of a new game; without a stored choice every installed mod counts as enabled.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/mods/manifest.hpp"
#include "oa4/mods/mod_setup.hpp"
#include "oa4/mods/mod_texts.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/save/sidecar.hpp"
#include "oa4/scripting/mod_info.hpp"
#include "oa4/scripting/mods_ui.hpp"
#include "oa4/scripting/sandbox.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/mod_hooks.hpp"
#include "oa4/sim/rule_set.hpp"

namespace oa4::scripting {
class LuaModHooks;
}

namespace oa4::app {

// True when the mod changes the game itself (D3 (c)): rule patches, maps or a sim script.
[[nodiscard]] bool is_game_affecting(const mods::ModManifest& manifest) noexcept;

// A mod problem the player is told about in a message box (D5, roadmap M8.12). The box is short and names the mod
// (id, version, file) and the reason; the log has the details (error record with traceback, JSON pointer, ...).
enum class ModNoticeKind : std::uint8_t {
    suspended,     // a script was suspended for the rest of the game (sim) or the session (ui)
    cannot_start,  // a sim script of the game could not start (main script error, newer API, ...)
    not_loaded,    // an installed mod is rejected (package/manifest error) or excluded by the resolver
};

// NOLINTBEGIN(readability-redundant-member-init)
struct ModNotice {
    ModNoticeKind kind = ModNoticeKind::suspended;
    std::string id{};
    std::string version{};
    std::string file{};  // file name of the package in the mods folder ("" if not known)
    scripting::SuspendCause cause = scripting::SuspendCause::errors;  // suspended only
    std::string hook{};                                               // suspended: the call that caused it
    std::string reason{};  // cannot_start / not_loaded: the exact reason; suspended: the last error message
    int errors = 0;        // suspended: script errors counted
    bool operator==(const ModNotice&) const = default;
};
// NOLINTEND(readability-redundant-member-init)

// The message box text in the game's encoding (texts.hpp), e.g. "MOD DEMO 1.0.0 (DEMO.ZIP) ANGEHALTEN: 3
// SKRIPTFEHLER, ZULETZT IN TIME.MONTH. DETAILS IM LOG."
[[nodiscard]] std::string mod_notice_text(const ModNotice& notice, Language language);

// The installed mods of the player's mods folder, loaded once at start.
class GameMods {
public:
    GameMods() = default;  // no mods
    // Never throws: a folder that cannot be read leaves the set empty (ERROR in module "mods"). `language` picks the
    // mods' texts ("de", "en").
    explicit GameMods(const std::filesystem::path& mods_dir, std::string language = "en", ModChoices choices = {});
    GameMods(const GameMods&) = delete;
    GameMods& operator=(const GameMods&) = delete;
    GameMods(GameMods&&) = delete;
    GameMods& operator=(GameMods&&) = delete;
    ~GameMods();

    // nullptr when the folder could not be read.
    [[nodiscard]] const mods::LoadedMods* loaded() const noexcept { return loaded_.get(); }
    // The loaded game-affecting mods in load order (copies; the session keeps them for the whole game).
    [[nodiscard]] std::vector<mods::Package> game_affecting() const;
    // The loaded mods with a ui script, in load order (cosmetic, D3 (c): they follow the installed mods, not the save).
    [[nodiscard]] std::vector<mods::Package> with_ui_scripts() const;
    [[nodiscard]] const std::string& language() const noexcept { return language_; }
    // The selection this set was loaded with.
    [[nodiscard]] const ModChoices& choices() const noexcept { return choices_; }
    // Installed mods that cannot load: rejected packages and mods the resolver excluded for another reason than the
    // player's choice (D5; the log and the mod manager have the details).
    [[nodiscard]] std::vector<ModNotice> load_problems() const;

private:
    ModChoices choices_;
    std::unique_ptr<mods::LoadedMods> loaded_;
    std::string language_ = "en";
};

// The sidecar record of `package` with `settings` (id, version, package hash, API, remake_only; no storage yet).
[[nodiscard]] save::SidecarMod mod_record(const mods::Package& package, const scripting::ModInfo& info);

// The mod side of one running game. Not movable (the scripts' callbacks point into it).
class SessionMods {
public:
    // New game: every installed game-affecting mod, default settings.
    [[nodiscard]] static std::unique_ptr<SessionMods> for_new_game(const GameMods& mods);
    // Loaded game: see the header comment. `sidecar` may be null (a save of the original: no mods).
    [[nodiscard]] static std::unique_ptr<SessionMods> for_load(const GameMods& mods, const save::Sidecar* sidecar);
    SessionMods(const SessionMods&) = delete;
    SessionMods& operator=(const SessionMods&) = delete;
    SessionMods(SessionMods&&) = delete;
    SessionMods& operator=(SessionMods&&) = delete;
    ~SessionMods();

    // Applies the active mods' rule patches (mods::apply_rule_patches, load order).
    void patch_rules(sim::RuleSet& set) const;
    // Starts the sim scripts of the active mods; returns the hooks for Simulation::set_hooks, nullptr when no active
    // mod has a sim script. A script that cannot start is logged and left out; its record stays as loaded.
    [[nodiscard]] sim::ModHooks* start_scripts(const scripting::WorldView& world);
    // Starts the ui scripts of the installed mods (scripting/mods_ui.hpp) with their default settings (the player's
    // stored defaults first); `sink` receives the player commands they issue. A script that cannot start becomes a
    // cannot_start notice. Without mods that have a ui script nothing is created.
    void start_ui(scripting::CommandSink sink, const scripting::WorldView& world);
    // Runs the ui scripts' handlers of `event` (ui.screen_opened / ui.window_opened / ui.message_shown) after
    // refreshing their snapshot of `state`. Their messages and suspensions come with take_messages / take_notices.
    void notify_ui(scripting::UiEvent event, std::string_view name, const sim::GameState& state);
    // The ui context (nullptr without ui scripts); for tests and diagnostics.
    [[nodiscard]] scripting::ModsUi* ui() noexcept { return ui_.get(); }
    // Lifecycle (scripting/lua_hooks.hpp): new game after set-up / loaded game after the load rules. game_load also
    // queues the saved pending events again.
    void game_init(const sim::GameState& state, std::uint64_t seed);
    void game_load(const sim::GameState& state, const save::Sidecar* sidecar, std::uint64_t seed);
    // Writes mods, pending events and remake_only into `sidecar` (runs game.save).
    void write(save::Sidecar& sidecar, const sim::GameState& state);

    // Load: differences between the save's mods and the installed ones (empty for a new game).
    [[nodiscard]] const save::ModComparison& comparison() const noexcept { return comparison_; }
    // Ids of the mods this game uses, in load order.
    [[nodiscard]] std::vector<std::string> active_ids() const;
    // Records of missing mods, written back unchanged.
    [[nodiscard]] const std::vector<save::SidecarMod>& kept() const noexcept { return kept_; }
    // A mod of the game (active or kept) is marked remake_only.
    [[nodiscard]] bool remake_only() const noexcept;
    [[nodiscard]] bool empty() const noexcept { return active_.empty() && kept_.empty(); }
    // Message boxes the mods asked for since the last call, sim context first (texts resolved, UTF-8).
    [[nodiscard]] std::vector<scripting::UiMessage> take_messages();
    // Dialogs the ui scripts opened since the last call (oa4.ui.dialog; the app shows them one after another).
    [[nodiscard]] std::vector<scripting::UiDialog> take_dialogs();
    // Mods suspended (sim or ui context) and scripts that could not start since the last call (D5).
    [[nodiscard]] std::vector<ModNotice> take_notices();
    // Lines for crash reports and support bundles: one "mods.active[n]" per mod of the game (id, version, package
    // hash, running / suspended / missing) or "mods.active: (none)", then one "mods.ui[n]" per ui script (id,
    // version, running / suspended). The running hook is in the report's scopes ("mod_hook").
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> crash_info() const;
    // The Lua sim context (nullptr before start_scripts or without sim scripts); for tests and diagnostics.
    [[nodiscard]] scripting::LuaModHooks* scripts() noexcept { return lua_.get(); }

private:
    struct Active {
        mods::Package package;
        scripting::ModInfo info;  // effective settings; source and texts are bound by start_scripts
        save::SidecarMod record;  // as saved (load) or fresh (new game)
    };

    SessionMods();
    void add(mods::Package package, const save::SidecarMod* saved, const ModChoices* choices = nullptr);

    std::vector<Active> active_;
    std::vector<save::SidecarMod> kept_;
    save::ModComparison comparison_;
    std::string language_ = "en";
    mods::ModTexts texts_;     // the mods' texts in the menu language
    mods::ModTexts texts_en_;  // English fallback (empty when the language is English)
    std::unique_ptr<scripting::LuaModHooks> lua_;
    std::vector<ModNotice> notices_;          // cannot_start notices of start_scripts / start_ui, until taken
    std::vector<mods::Package> ui_packages_;  // installed mods with a ui script (start_ui)
    ModChoices choices_;                      // the player's default settings for the ui scripts
    mods::ModTexts ui_texts_;                 // the ui mods' texts in the menu language
    mods::ModTexts ui_texts_en_;              // English fallback
    scripting::WorldView ui_world_{};
    std::unique_ptr<scripting::ModsUi> ui_;
};

// crash_info() of the newest SessionMods that is still alive (empty without one), for the crash handler's app info.
[[nodiscard]] std::vector<std::pair<std::string, std::string>> mods_crash_info();

}  // namespace oa4::app
