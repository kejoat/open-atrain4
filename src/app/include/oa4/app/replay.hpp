#pragma once
// Replays (issue #266, Modern only): a recorded game is its start (the map or save files as the game was started
// from, plus the arguments of new_game() / load()) and the command journal of the simulation (every player command
// with its tick, set_rule included). The simulation is deterministic, so the same start and the same commands give
// the same game, tick for tick. A replay is a folder:
//
//   REPLAY.JSON   header, start arguments, rule options, the journal (save/command_json.hpp), the state hash
//                 checkpoints (every game week) and the hash of the final state
//   START/        the start files (a MAPnn or SAVnn folder, written by save::SaveSet::write)
//
// ReplayPlayer runs one: it starts the game from START with the player input locked (Simulation::set_input_locked),
// schedules the journal and checks the hashes while it plays. A mismatch stops the playback and is reported as a
// ReplayDesync instead of playing on silently. Jumping back re-simulates from the start (a save cannot stand in for
// a checkpoint: loading moves the clock to the next full hour, so it is not bit-exact).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "oa4/app/session.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/commands/command.hpp"

namespace oa4::app {

inline constexpr std::string_view kReplayFormat = "openA4-replay";
inline constexpr std::int64_t kReplayVersion = 1;
inline constexpr std::string_view kReplayFileName = "REPLAY.JSON";
inline constexpr std::string_view kReplayStartFolder = "START";

// A replay could not be written, read or started; the message names the folder and the reason.
class ReplayError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct ReplayFile {
    std::string release;
    std::string map_name;
    ReplayOrigin start;
    bool modern = true;  // the Modern run's construction rules (Simulation::set_modern_construction)
    std::vector<sim::cmd::Issued> commands;  // the journal
    std::uint64_t ticks = 0;                 // length of the recording
    std::uint16_t end_year = 0;              // the date at its end (lists)
    std::uint16_t end_month = 0;
    std::uint16_t end_day = 0;
    std::vector<ReplayCheckpoint> checkpoints;
    std::string final_hash;  // GameSession::state_hash() after `ticks` ticks and the commands due then
};

// The recording of the running game `s` so far. Brings the save set up to date (state_hash()).
[[nodiscard]] ReplayFile capture_replay(GameSession& s);
// Writes `file` as the folder `folder` (replaced if it exists). Throws ReplayError.
void write_replay(const ReplayFile& file, const std::filesystem::path& folder);
// Reads a replay folder. Throws ReplayError (also for a folder written by a newer release).
[[nodiscard]] ReplayFile read_replay(const std::filesystem::path& folder);

// What the list of replays shows.
struct ReplayInfo {
    std::filesystem::path folder;
    std::string map_name;
    std::uint16_t end_year = 0;
    std::uint16_t end_month = 0;
    std::uint16_t end_day = 0;
    std::uint64_t ticks = 0;
};
// Whether `dir` holds any replay folder (cheap: no file is read).
[[nodiscard]] bool has_replays(const std::filesystem::path& dir);
// The replay folders below `dir`, newest first (folder name order, reversed); unreadable ones are logged and left out.
[[nodiscard]] std::vector<ReplayInfo> list_replays(const std::filesystem::path& dir);

// One row of the replay list in the game's font encoding: map name (UTF-8 in ReplayInfo, umlauts as game glyphs),
// end date.
[[nodiscard]] std::string replay_row_label(const ReplayInfo& r, std::string_view month_name);

// The game of `file` at its start: new_game() or load() with the recorded arguments on the recorded files, the Modern
// rules and the stored load flag. `bases` are the stock base prices of the player's data (day/night as recorded).
// Throws SessionError.
[[nodiscard]] std::unique_ptr<GameSession> start_replay_session(const ReplayFile& file, const world::GameTables* tables,
                                                                const GameMods* mods, sim::city::BasePriceSource bases);

// A hash that did not match: the playback stopped at `tick`.
struct ReplayDesync {
    std::uint64_t tick = 0;
    std::string expected;
    std::string actual;
    bool at_end = false;  // the hash of the final state, not a weekly checkpoint
};

class ReplayPlayer {
public:
    using SessionFactory = std::function<std::unique_ptr<GameSession>(const ReplayFile&)>;
    // Called with the events of a tick that raised any (the app runs them through its message path, so the message
    // buffer quirk of the original behaves as in the recorded game).
    using EventSink = std::function<void(const sim::Events&)>;

    // Starts the game into `slot` (the owner of the session: the app's current game). Throws ReplayError /
    // SessionError.
    ReplayPlayer(ReplayFile file, SessionFactory factory, std::unique_ptr<GameSession>& slot);

    void set_event_sink(EventSink sink) { sink_ = std::move(sink); }
    [[nodiscard]] GameSession& session() noexcept { return *slot_; }
    [[nodiscard]] const ReplayFile& file() const noexcept { return file_; }
    [[nodiscard]] std::uint64_t tick() const noexcept { return slot_->ticks(); }
    [[nodiscard]] std::uint64_t total_ticks() const noexcept { return file_.ticks; }
    // The recording is played to its end (the final hash is checked), the game ended earlier, or a hash did not match.
    [[nodiscard]] bool finished() const noexcept { return tick() >= file_.ticks || game_over_ || desync_.has_value(); }
    [[nodiscard]] const std::optional<ReplayDesync>& desync() const noexcept { return desync_; }
    // The last command executed so far (tick it ran at, text as sim::cmd::to_string writes it); nullopt before the
    // first one.
    struct LastCommand {
        std::uint64_t tick = 0;
        std::string text;
        std::size_t index = 0;  // 1-based number among the journal's commands
    };
    [[nodiscard]] std::optional<LastCommand> last_command() const;
    [[nodiscard]] std::size_t command_count() const noexcept { return file_.commands.size(); }

    // Runs up to `count` ticks; returns how many ran (fewer at the end, at a game end or at a desync).
    std::uint64_t advance(std::uint64_t count);
    // Runs to the first tick of the next game day.
    void advance_one_day();
    // Runs to tick `target`; from the start again (re-simulating) when it lies behind.
    void seek_tick(std::uint64_t target);
    // Runs to the first tick of the date (year, month, day); from the start again when it lies behind. Stops at the
    // end of the recording when the date is beyond it. Returns whether the date was reached.
    bool seek_date(std::uint16_t year, std::uint16_t month, std::uint16_t day);
    // From the start again (a new game session in the slot).
    void restart();

private:
    void start();
    void check_end();

    ReplayFile file_;
    SessionFactory factory_;
    std::unique_ptr<GameSession>& slot_;
    EventSink sink_;
    std::optional<ReplayDesync> desync_;
    std::size_t next_checkpoint_ = 0;
    bool end_checked_ = false;
    bool game_over_ = false;
};

}  // namespace oa4::app
