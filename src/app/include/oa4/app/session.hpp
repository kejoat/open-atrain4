#pragma once
// One running game: the original-format file set (SaveSet), the simulation (economy core, docs/spec/economy.md) and,
// when the executable's tables are available, the transport model of M6 (docs/spec/transport.md) inside the city,
// market and news model of M7 (docs/spec/city-and-market.md) as its World, set up like the sim run's lock-step
// reference (`openA4-cli sim run`). New games start from a MAPnn folder (formats/saves.md 11), saves are complete
// SAVnn folders + OPENA4.JSON (ADR 0006).
//
// Without tables (unit tests with synthetic data) the session runs the economy alone on the null world and has no map
// picture.
//
// Mods (M8.10, game_mods.hpp): with `mods` a new game uses every installed game-affecting mod (rule patches, sim
// scripts, game.init); a save writes their records into OPENA4.JSON version 2; a load uses the recorded mods that are
// installed and lists the missing or changed ones (mod_changes()).
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/game_mods.hpp"
#include "oa4/app/insights.hpp"
#include "oa4/app/message_log.hpp"
#include "oa4/app/windows/map_panel.hpp"
#include "oa4/render/camera.hpp"
#include "oa4/save/new_game.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/world/game_tables.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::sim::transport {
struct Network;
class TransportWorld;
}  // namespace oa4::sim::transport
namespace oa4::sim::city {
struct City;
struct BasePriceSource;
class CityWorld;
}  // namespace oa4::sim::city

namespace oa4::app {

// A map or save could not be read or started; the message names the folder and the reason.
class SessionError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Patches the effective RuleSet of a new or loaded game before the simulation is built (rule patches of mods, M8.6;
// mods::apply_rule_patches fits in a lambda). Empty = vanilla.
using RulePatchHook = std::function<void(sim::RuleSet&)>;

// What a save slot holds, for the list rows (manual 7.4: "MAPn Y 001 MON DD hh:mm").
struct SlotInfo {
    bool used = false;
    unsigned scenario = 0;
    std::uint16_t year = 0;
    std::uint16_t month = 0;
    std::uint16_t day = 0;
    std::uint16_t hour = 0;
    std::uint16_t minute = 0;  // AV word 0x0E / 5, 0 above 59 (4917:0cf8, saves.md 2.5)
    std::string name;
    std::int64_t company_value = 0;  // equity of the fiscal column (Spielinfo EIGENKAPITAL), units of 10 DM (#263)
    bool modded = false;             // OPENA4.JSON lists mods
    bool vanilla = true;             // no rule options, mods or remake extras: the original could play it
    bool remake_only = false;        // a mod is marked remake_only (design 9.1) or a remake extra was used (build over)
};
// Reads only AV.DAT and OPENA4.JSON of `folder`; unused when the folder or AV.DAT is missing or the scenario word is 0.
[[nodiscard]] SlotInfo read_slot_info(const std::filesystem::path& folder);

// The map layers and vehicles of a transport model as the renderer reads them; `av` is the 7,168-byte AV.DAT image.
// Throws formats::FormatError for wrongly sized layers.
[[nodiscard]] world::MapData network_map_data(const sim::transport::Network& net, std::vector<std::uint8_t> av,
                                              const std::string& origin);

// How a game started, kept for the replay recording (#266): the map or save files exactly as they were read, and the
// arguments new_game() / load() took. Starting a session again from it with the same data reproduces the start state.
struct ReplayOrigin {
    bool from_save = false;  // load() instead of new_game()
    save::SaveSet files{save::SetKind::map};
    std::string origin;  // the folder the files came from (logs only)
    unsigned scenario = 0;
    sim::RuleOptions rules{};  // the options the caller passed
    bool first_of_run = false;
    bool day_night = false;              // BasePriceSource::day_night
    std::optional<bool> new_game_setup;  // set by mark_loaded_before_first_game()
    save::StartOverrides start{};        // a map's remake-only start cash and date (#416)
};

// State hash checkpoints of a running game: every kReplayCheckpointTicks ticks the first 16 hex digits of state_hash().
inline constexpr std::uint64_t kReplayCheckpointTicks = 312ULL * 24 * 7;  // one game week (312 ticks per hour)
struct ReplayCheckpoint {
    std::uint64_t tick = 0;
    std::string hash;  // 16 hex digits
};

class GameSession {
public:
    GameSession(const GameSession&) = delete;
    GameSession& operator=(const GameSession&) = delete;
    GameSession(GameSession&&) = delete;
    GameSession& operator=(GameSession&&) = delete;
    ~GameSession();

    // New game from map folder `folder` as scenario `scenario` (1..10). `tables` may be null (no transport model).
    // `bases` are the stock base-price inputs of the player's data with the day/night option (DS:0x0EEC); null =
    // zeros. `first_of_run`: the first new game after the program start (DS:0x255A = 1), which fires news 0x38 after
    // the map is read (economy.md 12 step 2). Throws SessionError.
    [[nodiscard]] static std::unique_ptr<GameSession> new_game(
        const std::filesystem::path& folder, unsigned scenario, const world::GameTables* tables,
        const sim::RuleOptions& rules = {}, const RulePatchHook& patch = {}, const GameMods* mods = nullptr,
        const sim::city::BasePriceSource* bases = nullptr, bool first_of_run = false,
        const save::StartOverrides& start = {});
    // Same from map files already in memory (a mod map, M8.5); `origin` names the map in logs and errors.
    [[nodiscard]] static std::unique_ptr<GameSession> new_game(
        save::SaveSet files, const std::string& origin, unsigned scenario, const world::GameTables* tables,
        const sim::RuleOptions& rules = {}, const RulePatchHook& patch = {}, const GameMods* mods = nullptr,
        const sim::city::BasePriceSource* bases = nullptr, bool first_of_run = false,
        const save::StartOverrides& start = {});
    // Loads a save folder (SAVnn) with the original's load rules (saves.md 4.4). The rule options stored in its
    // OPENA4.JSON win over `rules` (options belong to the game); without a sidecar `rules` is used. Throws
    // SessionError.
    [[nodiscard]] static std::unique_ptr<GameSession> load(const std::filesystem::path& folder,
                                                           const world::GameTables* tables,
                                                           const sim::RuleOptions& rules = {},
                                                           const RulePatchHook& patch = {},
                                                           const GameMods* mods = nullptr,
                                                           const sim::city::BasePriceSource* bases = nullptr);
    // Same from a save already in memory (the replay viewer); `origin` names it in logs and errors.
    [[nodiscard]] static std::unique_ptr<GameSession> load(save::SaveSet files, const std::string& origin,
                                                           const world::GameTables* tables,
                                                           const sim::RuleOptions& rules = {},
                                                           const RulePatchHook& patch = {},
                                                           const GameMods* mods = nullptr,
                                                           const sim::city::BasePriceSource* bases = nullptr);

    // Replay recording (#266, app/replay.hpp): how this game started, the checkpoints so far, and a hash of the whole
    // game state (the 16 save files without the view words the UI keeps in AV.DAT, plus the random generator and the
    // tick count) that two runs of the same replay must agree on. Not const: it brings the save set up to date.
    [[nodiscard]] const ReplayOrigin& replay_origin() const noexcept { return origin_; }
    [[nodiscard]] const std::vector<ReplayCheckpoint>& replay_checkpoints() const noexcept { return checkpoints_; }
    [[nodiscard]] std::string state_hash();
    // A game loaded before the first new game of the program run: DS:0x255A is still 1 (set by the app after load()).
    void mark_loaded_before_first_game(bool on);

    // Writes the running game as a complete save folder; the report lists every problem.
    [[nodiscard]] save::IoReport save(const std::filesystem::path& folder);
    // Stores the map view's top-left cell in AV.DAT (window 0) for the next save.
    void set_view(const render::Camera& camera);
    // The day/night option (Optionen TAG/NACHT, DS:0x0EEC): it chooses the palette bank the stock base prices are read
    // from (city-and-market.md 4.2). No effect without the city model.
    void set_day_night(bool on) noexcept;

    // The original copied own message text `text` (game encoding) into its buffer 6a1a:5D5A: a text of 60 bytes or more
    // runs into the tool area and the subsidiary x table (sim::city::write_message_buffer, issue #160). Call it
    // wherever the original writes the buffer, whether messages are on or not. No effect without the city model.
    void message_text(std::string_view text);

    // The message log of this game (#262, Modern only): filled by the app, saved in the sidecar's "message_log". It is
    // not part of the simulation state (no effect on the state, the random generator or the message buffer).
    [[nodiscard]] MessageLog& message_log() noexcept { return message_log_; }
    [[nodiscard]] const MessageLog& message_log() const noexcept { return message_log_; }

    sim::Outcome tick();
    // Events of the simulation and of the transport model since the last call (new game: those of the start).
    [[nodiscard]] sim::Events take_events();

    [[nodiscard]] const sim::GameState& state() const noexcept { return sim_->state(); }
    [[nodiscard]] sim::GameState& state() noexcept { return sim_->state(); }
    [[nodiscard]] sim::Simulation& simulation() noexcept { return *sim_; }
    [[nodiscard]] const sim::RuleOptions& rules() const noexcept { return sim_->rules(); }
    // The Patches / Spielregeln pages change an option of this running game (issue #148): a set_rule command, executed
    // now and journaled like every player command, so replays carry it. On success the rules hash follows; a refusal
    // (Classic, a locked rule, cmd::rule_lock) changes nothing and is logged.
    sim::cmd::Result change_rule(const sim::OptionInfo& info, std::int32_t value);
    // Effective rules hash of this game (sim/rule_set.hpp): the EXE's vanilla values and the rule options.
    [[nodiscard]] const std::string& rules_hash() const noexcept { return rules_hash_; }
    // Unique per session object for the whole process (an address can be reused after a session is destroyed).
    [[nodiscard]] std::uint64_t id() const noexcept { return id_; }
    [[nodiscard]] bool has_transport() const noexcept { return net_ != nullptr; }
    // The city model the commands act on (statistics of the Wachstum window); null without the executable's tables.
    [[nodiscard]] const sim::city::City* city() const noexcept { return city_.get(); }
    // The transport state for read-only views (vehicle panel, station window, Spielinfo); null without the transport
    // model.
    [[nodiscard]] const sim::transport::Network* network() const noexcept { return net_.get(); }
    // Vehicle ledgers and the monthly history of the lists and graphs (#264, Modern only); read-only bookkeeping that
    // never changes the simulation. Saved in the sidecar's "history" object.
    [[nodiscard]] const Insights& insights() const noexcept { return insights_; }
    [[nodiscard]] std::uint64_t ticks() const noexcept { return ticks_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] unsigned scenario() const noexcept { return scenario_; }

    // The game's mods (nullptr when the session was made without GameMods).
    [[nodiscard]] SessionMods* mods() noexcept { return mods_.get(); }
    // Load: the save's mods that are missing or changed (the data of the load dialog; empty otherwise).
    [[nodiscard]] save::ModComparison mod_changes() const;
    // Message boxes the mods asked for since the last call (UTF-8).
    [[nodiscard]] std::vector<scripting::UiMessage> take_mod_messages();
    // Dialogs the mods' ui scripts opened since the last call (SessionMods::take_dialogs).
    [[nodiscard]] std::vector<scripting::UiDialog> take_mod_dialogs();
    // Suspended mods and scripts that could not start since the last call (SessionMods::take_notices).
    [[nodiscard]] std::vector<ModNotice> take_mod_notices();
    // Tells the mods' ui scripts that a screen or window opened (ui.screen_opened / ui.window_opened).
    void notify_mod_ui(scripting::UiEvent event, std::string_view name);

    // The map as it is now (layers and vehicles of the transport model, or the files as read); for the renderer.
    [[nodiscard]] world::MapData map_data() const;
    // Remake extra P2 (ghost preview): the command's result on a copy and the map as the copy is afterwards (nullopt
    // without the transport model). Nothing of the game changes, nothing is journaled.
    struct MapAfter {
        sim::cmd::Result result;
        std::optional<world::MapData> after;
    };
    [[nodiscard]] MapAfter preview_map(const sim::cmd::Command& command, bool free);
    // The map as `change` leaves a copy of the transport network (SP.4: the super-project line replayed on the copy);
    // nullopt without the transport model or when the copy's map is not readable.
    [[nodiscard]] std::optional<world::MapData> preview_network(
        const std::function<void(sim::transport::Network&)>& change) const;
    // View state stored in AV.DAT: window 0's top-left cell and satellite stage (saves.md 4.2).
    [[nodiscard]] render::Camera start_camera() const;
    [[nodiscard]] int satellite_stage() const;
    // Both map windows as stored in AV.DAT (saves.md 4.2): cameras 0x3E..0x44, zoom 0x54/0x56, levels 0x5C/0x5E,
    // split 0x66, dual flag 0x6A, stages 0x6C/0x6E, last stages 0x70/0x72, satellite scroll 0x7C/0x7E. Values outside
    // their range read as the new-game ones (zoom 0 would stop the original with R6003). The 180-degree flag and the
    // movement index are not read (the flag is 0 whenever window 21 is closed; the index is not saved).
    struct MapWindows {
        std::array<MapWindowView, kMapWindows> views{};
        bool dual = false;
        std::int32_t split = kDefaultSplit;
    };
    [[nodiscard]] MapWindows map_windows() const;
    // Stores them for the next save (set_view() is the camera part of window 0).
    void set_map_windows(const MapWindows& windows);
    // The variant each building tool 10..19 starts on (DS:0x103C + 2k, AV 0x0106 + 2 (k - 10)) and the office group
    // (DS:0x0FDC, AV 0x00C8): game state like the cameras, so a fresh COMO opens HOTEL on MOTEL 1 (6) and BUEROHAUS on
    // row 4 (3) (ui.md 16.3, verified in the original). Values outside a tool's variants read as 0.
    struct ToolChoices {
        std::array<int, 10> variants{};  // tools 10..19
        int tower_group = 0;             // 0 MITTEL, 1 HOCH, 2 GROSS
        friend bool operator==(const ToolChoices&, const ToolChoices&) = default;
    };
    [[nodiscard]] ToolChoices tool_choices() const;
    void set_tool_choices(const ToolChoices& choices);
    // DS:0x0FA6 (AV 0x0034, meaning open): enters the CODES window's end code (economy.md 9.7).
    [[nodiscard]] std::uint16_t end_code_word() const;
    // The vehicle of the Spielinfo timetable (AV 0x131E, DS:0xA28E; ui.md 17.3): 0..29 trains, 30..49 buses; a value
    // outside that range reads as 0. Kept in the game so that the next open and the next save show the same vehicle.
    // Buses 21..30 (slots 52..61, #377) are kept in the transport model and the sidecar (#383; saves.md 14d).
    [[nodiscard]] int diagram_vehicle() const;
    void set_diagram_vehicle(int slot);

private:
    GameSession();
    // Builds the transport model from set_ (`origin` names the folder in errors). A set with the remake-only catalogue
    // extension is refused unless `unlimited_catalogue` (tweak.unlimited_catalogue, M9.16).
    void setup_transport(const world::GameTables& tables, const std::string& origin, bool unlimited_catalogue);
    // Creates the city model (tables, effective rules, base prices, the city variables of `av`) around the transport
    // world; its random draws go to `rng` until attach_models().
    void setup_city(const world::GameTables& tables, const save::AvImage& av, const sim::city::BasePriceSource* bases,
                    sim::Rng& rng);
    // The outermost world: city (with transport inside), transport alone, or the null world.
    [[nodiscard]] sim::World& world() noexcept;
    // The load rules' model rebuilds (city blocks; with the city model its statistics and the station records).
    [[nodiscard]] save::LoadHooks load_hooks();
    // Attaches the models to the simulation; the city draws from the simulation's generator from now on.
    void attach_models();
    void start_mods();
    [[nodiscard]] std::uint64_t mod_seed() const noexcept;
    void sync_set();

    save::SaveSet set_{save::SetKind::save};
    save::AvImage av_{};
    // Before the models and the simulation, which point into them (destroyed last).
    std::unique_ptr<SessionMods> mods_;
    std::optional<sim::RuleSet> rule_set_;  // the effective rules (oa4.rules.get of the mods)
    std::unique_ptr<sim::transport::Network> net_;
    std::unique_ptr<sim::transport::TransportWorld> world_;
    std::unique_ptr<sim::city::City> city_;
    std::unique_ptr<sim::city::CityWorld> city_world_;  // wraps world_
    std::unique_ptr<sim::Simulation> sim_;
    sim::Events pending_;
    MessageLog message_log_;
    Insights insights_;
    std::uint64_t ticks_ = 0;
    ReplayOrigin origin_;
    std::vector<ReplayCheckpoint> checkpoints_;
    std::string name_;
    unsigned scenario_ = 0;
    std::string rules_hash_;
    std::uint64_t id_ = 0;
    // Player commands of ui mods waiting for the next tick (bounded, security re-review R2).
    static constexpr std::size_t kMaxModCommandsPerTick = 256;
    std::uint64_t mod_command_tick_ = 0;
    std::size_t mod_commands_in_tick_ = 0;
};

}  // namespace oa4::app
