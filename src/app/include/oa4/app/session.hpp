#pragma once
// One running game: the original-format file set (SaveSet), the simulation (economy core, docs/spec/economy.md) and,
// when the executable's tables are available, the transport model of M6 (docs/spec/transport.md) as its World. New
// games start from a MAPnn folder (formats/saves.md 11), saves are complete SAVnn folders + OPENA4.JSON (ADR 0006).
//
// Without tables (unit tests with synthetic data) the session runs the economy alone on the null world and has no map
// picture.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

#include "oa4/render/camera.hpp"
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
    std::string name;
};
// Reads only AV.DAT of `folder`; unused when the folder or AV.DAT is missing or the scenario word is 0.
[[nodiscard]] SlotInfo read_slot_info(const std::filesystem::path& folder);

class GameSession {
public:
    GameSession(const GameSession&) = delete;
    GameSession& operator=(const GameSession&) = delete;
    GameSession(GameSession&&) = delete;
    GameSession& operator=(GameSession&&) = delete;
    ~GameSession();

    // New game from map folder `folder` as scenario `scenario` (1..10). `tables` may be null (no transport model).
    // Throws SessionError.
    [[nodiscard]] static std::unique_ptr<GameSession> new_game(const std::filesystem::path& folder, unsigned scenario,
                                                               const world::GameTables* tables,
                                                               const sim::RuleOptions& rules = {},
                                                               const RulePatchHook& patch = {});
    // Same from map files already in memory (a mod map, M8.5); `origin` names the map in logs and errors.
    [[nodiscard]] static std::unique_ptr<GameSession> new_game(save::SaveSet files, const std::string& origin,
                                                               unsigned scenario, const world::GameTables* tables,
                                                               const sim::RuleOptions& rules = {},
                                                               const RulePatchHook& patch = {});
    // Loads a save folder (SAVnn) with the original's load rules (saves.md 4.4). The rule options stored in its
    // OPENA4.JSON win over `rules` (options belong to the game); without a sidecar `rules` is used. Throws
    // SessionError.
    [[nodiscard]] static std::unique_ptr<GameSession> load(const std::filesystem::path& folder,
                                                           const world::GameTables* tables,
                                                           const sim::RuleOptions& rules = {},
                                                           const RulePatchHook& patch = {});

    // Writes the running game as a complete save folder; the report lists every problem.
    [[nodiscard]] save::IoReport save(const std::filesystem::path& folder);
    // Stores the map view's top-left cell in AV.DAT (window 0) for the next save.
    void set_view(const render::Camera& camera);

    sim::Outcome tick();
    // Events of the simulation and of the transport model since the last call (new game: those of the start).
    [[nodiscard]] sim::Events take_events();

    [[nodiscard]] const sim::GameState& state() const noexcept { return sim_->state(); }
    [[nodiscard]] sim::GameState& state() noexcept { return sim_->state(); }
    [[nodiscard]] sim::Simulation& simulation() noexcept { return *sim_; }
    [[nodiscard]] const sim::RuleOptions& rules() const noexcept { return sim_->rules(); }
    // Effective rules hash of this game (sim/rule_set.hpp): the EXE's vanilla values and the rule options.
    [[nodiscard]] const std::string& rules_hash() const noexcept { return rules_hash_; }
    [[nodiscard]] bool has_transport() const noexcept { return net_ != nullptr; }
    [[nodiscard]] std::uint64_t ticks() const noexcept { return ticks_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] unsigned scenario() const noexcept { return scenario_; }

    // The map as it is now (layers and vehicles of the transport model, or the files as read); for the renderer.
    [[nodiscard]] world::MapData map_data() const;
    // View state stored in AV.DAT: window 0's top-left cell and satellite stage (saves.md 4.2).
    [[nodiscard]] render::Camera start_camera() const;
    [[nodiscard]] int satellite_stage() const;

private:
    GameSession();
    void setup_transport(const world::GameTables& tables);
    void sync_set();

    save::SaveSet set_{save::SetKind::save};
    save::AvImage av_{};
    std::unique_ptr<sim::transport::Network> net_;
    std::unique_ptr<sim::transport::TransportWorld> world_;
    std::unique_ptr<sim::Simulation> sim_;
    sim::Events pending_;
    std::uint64_t ticks_ = 0;
    std::string name_;
    unsigned scenario_ = 0;
    std::string rules_hash_;
};

}  // namespace oa4::app
