#pragma once
// The ui context of the Lua API v1 (design docs/design/mod-api.md sections 4.2 and 6.4, roadmap M8.9, "mods_ui"):
// one sandboxed state per mod for presentation, run between ticks on the game thread. It reads a snapshot of the
// game (refresh()), shows messages, adds entries to the mod's Extras page, opens simple dialogs, and changes the game
// only by issuing player commands (oa4.commands.<name>{...}, the M8.0 command layer, recorded for replays).
//
// The results are plain data (no ui/render types): the app takes the messages and dialogs, lists the Extras entries
// and reports clicks back (activate_extras, close_dialog) and screen changes (notify).
//
//   ModsUi ui([&sim](std::string_view mod, const sim::cmd::Command& c) { sim.submit(c); });
//   ui.add_mod(info, "scripts/ui.lua");
//   ui.refresh(sim.state(), world);  // between ticks
//   for (const UiMessage& m : ui.take_messages()) { ... }

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/scripting/api.hpp"
#include "oa4/scripting/mod_info.hpp"
#include "oa4/scripting/sandbox.hpp"
#include "oa4/sim/commands/command.hpp"
#include "oa4/sim/game_state.hpp"

namespace oa4::scripting {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ExtrasEntry {
    int id = 0;
    std::string mod{};
    std::string label{};  // resolved text
};

struct UiDialogField {  // a number field
    std::string id{};
    std::string label{};
    std::int64_t value = 0;
    std::int64_t min = 0;
    std::int64_t max = 0;
};

struct UiDialogButton {
    std::string id{};
    std::string label{};
};

struct UiDialog {
    int id = 0;
    std::string mod{};
    std::string title{};
    std::string text{};
    std::vector<UiDialogField> fields{};
    std::vector<UiDialogButton> buttons{};
};
// NOLINTEND(readability-redundant-member-init)

enum class UiEvent : std::uint8_t { screen_opened, window_opened, message_shown };

// Receives the player commands a ui script issues (the app submits them to the simulation).
using CommandSink = std::function<void(std::string_view mod, const sim::cmd::Command& command)>;

class ModsUi {
public:
    explicit ModsUi(CommandSink sink, Limits limits = {}, ApiConfig api = default_api());
    ModsUi(const ModsUi&) = delete;
    ModsUi& operator=(const ModsUi&) = delete;
    ModsUi(ModsUi&&) = delete;
    ModsUi& operator=(ModsUi&&) = delete;
    ~ModsUi();

    // Creates the mod's ui-context sandbox, binds the API and runs `main` (a file of info.source).
    CallResult add_mod(ModInfo info, std::string_view main = "scripts/ui.lua");

    // Takes a snapshot of the game state for the read API (call between ticks, before running ui scripts).
    void refresh(const sim::GameState& state, const WorldView& world = {});
    // ui.screen_opened / ui.window_opened / ui.message_shown: ev.name and ev.id.
    void notify(UiEvent event, std::string_view name, std::int64_t id = 0);

    [[nodiscard]] std::vector<UiMessage> take_messages() { return std::exchange(messages_, {}); }
    [[nodiscard]] const std::vector<ExtrasEntry>& extras_entries() const noexcept { return extras_; }
    // The player chose an Extras entry: runs its callback. False for an unknown id.
    bool activate_extras(int id);
    // Dialogs opened since the last call (the app shows them).
    [[nodiscard]] std::vector<UiDialog> take_dialogs() { return std::exchange(new_dialogs_, {}); }
    // Mods whose ui sandbox was suspended since the last call (D5). A ui suspension lasts for the session only: the
    // ui context never touches the simulation, so it is not saved and cannot change a game's course.
    [[nodiscard]] std::vector<ModSuspension> take_suspensions();
    // The player closed dialog `id` with `button`: runs its on_close(button, values) with the number fields
    // (clamped to their ranges; missing ones keep their value). False for an unknown dialog or button.
    bool close_dialog(int id, std::string_view button,
                      std::span<const std::pair<std::string, std::int64_t>> values = {});

    [[nodiscard]] std::size_t mod_count() const noexcept { return mods_.size(); }
    [[nodiscard]] const Sandbox* sandbox(std::string_view mod_id) const noexcept;
    [[nodiscard]] std::vector<std::string> bound_api(std::string_view mod_id);

    struct Mod;
    struct OpenDialog;

private:
    Mod* find(std::string_view mod_id) const noexcept;
    // Game date of the snapshot for error records ("" before the first refresh).
    [[nodiscard]] std::string date() const;

    CommandSink sink_;
    Limits limits_;
    ApiConfig api_;
    sim::GameState snapshot_{};
    bool have_snapshot_ = false;
    WorldView world_{};
    std::vector<std::unique_ptr<Mod>> mods_;
    std::vector<UiMessage> messages_;
    std::vector<ExtrasEntry> extras_;
    std::map<int, std::pair<Mod*, int>> extras_refs_;  // entry id -> mod and registry ref of its callback
    std::vector<UiDialog> new_dialogs_;
    std::map<int, std::unique_ptr<OpenDialog>> open_dialogs_;
    int next_id_ = 1;
    std::size_t call_commands_ = 0;  // player commands of the running ui call
    int closing_chain_ = -1;         // chain of the dialog whose on_close runs (-1: none)
};

}  // namespace oa4::scripting
