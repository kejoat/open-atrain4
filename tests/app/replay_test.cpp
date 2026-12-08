// Replays (issue #266): recording, writing and reading, playback equal to the recorded run, jump to a date, the input
// lock and desync detection. Synthetic data only (an economy-only game from a zeroed map).
#include "oa4/app/replay.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "../test_tmp.hpp"
#include "oa4/app/session.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/sim/commands/command.hpp"
#include "oa4/sim/rules.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;

fs::path temp_dir(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-replay-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

fs::path write_map(const fs::path& root) {
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    av.state.stammkapital = 4000;
    const std::string name = "TESTSTADT";
    std::copy(name.begin(), name.end(), av.raw.begin() + save::av::name);
    set.set_av(av, save::AvWriteMode::preserve);
    const fs::path folder = root / "MAP01";
    save::IoReport report;
    set.write(folder, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    return folder;
}

constexpr std::uint64_t kHour = 312;
constexpr std::uint64_t kRunTicks = app::kReplayCheckpointTicks + 40 * kHour;  // one checkpoint, then a little more

// A Modern game with a few commands (executed between ticks and queued) and view changes; returns it after kRunTicks.
std::unique_ptr<app::GameSession> record(const fs::path& map) {
    auto s = app::GameSession::new_game(map, 1, nullptr);
    s->simulation().set_modern_construction(true);
    const auto run = [&s](std::uint64_t n) {
        for (std::uint64_t i = 0; i < n; ++i) {
            REQUIRE(s->tick() == sim::Outcome::running);
        }
    };
    run(10 * kHour);
    CHECK(s->simulation().execute_now(sim::cmd::LoanTake{.amount = 100, .term = 2}).ok());
    run(3 * kHour);
    CHECK(s->simulation().execute_now(sim::cmd::make_set_rule("tweak.no_tax", 1)).ok());
    s->simulation().submit(sim::cmd::SetSpeed{.speed = 60});
    // The player's view is no part of the game: scrolling and window changes must not alter the state hash.
    s->set_view({.cell_x = 7, .cell_y = 9});
    s->set_diagram_vehicle(3);
    run(kRunTicks - 13 * kHour);
    s->simulation().submit(sim::cmd::LoanTake{.amount = 50, .term = 1});
    run(2 * kHour);
    CHECK(s->simulation().execute_now(sim::cmd::make_set_rule("tweak.no_tax", 0)).ok());
    return s;
}

app::ReplayPlayer::SessionFactory factory() {
    return [](const app::ReplayFile& f) { return app::start_replay_session(f, nullptr, nullptr, {}); };
}

}  // namespace

TEST_CASE("replay: a written and read replay plays back to the recorded final state", "[app][replay]") {
    const fs::path root = temp_dir("roundtrip");
    auto recorded = record(write_map(root));
    const std::string final_hash = recorded->state_hash();
    const std::int64_t cash = recorded->state().cash;
    app::write_replay(app::capture_replay(*recorded), root / "replays" / "R1");

    const app::ReplayFile file = app::read_replay(root / "replays" / "R1");
    CHECK(file.ticks == recorded->ticks());
    CHECK(file.final_hash == final_hash);
    CHECK(file.commands.size() == recorded->simulation().journal().size());
    CHECK(file.checkpoints.size() == 1);
    CHECK(file.map_name == "TESTSTADT");

    std::unique_ptr<app::GameSession> slot;
    app::ReplayPlayer player(file, factory(), slot);
    CHECK(player.tick() == 0);
    CHECK_FALSE(player.last_command().has_value());
    static_cast<void>(player.advance(file.ticks + 1000));  // runs no further than the recording
    CHECK(player.tick() == file.ticks);
    CHECK(player.finished());
    CHECK_FALSE(player.desync().has_value());
    CHECK(slot->state_hash() == final_hash);
    CHECK(slot->state().cash == cash);
    CHECK(player.last_command()->text.starts_with("set_rule"));
}

TEST_CASE("replay: jump to a date equals straight playback, also backwards", "[app][replay]") {
    const fs::path root = temp_dir("jump");
    auto recorded = record(write_map(root));
    app::write_replay(app::capture_replay(*recorded), root / "R1");
    const app::ReplayFile file = app::read_replay(root / "R1");

    std::unique_ptr<app::GameSession> a_slot;
    app::ReplayPlayer jumper(file, factory(), a_slot);
    REQUIRE(jumper.seek_date(1, 4, 5));  // the start is 1 April of year 1
    const std::uint64_t target = jumper.tick();
    CHECK(target > 0);
    CHECK(a_slot->state().day == 5);
    const std::string at_jump = a_slot->state_hash();

    std::unique_ptr<app::GameSession> b_slot;
    app::ReplayPlayer straight(file, factory(), b_slot);
    static_cast<void>(straight.advance(target));
    CHECK(b_slot->state_hash() == at_jump);

    // Forward, then back before the first command and forward again: the same state at the same tick.
    jumper.seek_tick(file.ticks);
    CHECK_FALSE(jumper.desync().has_value());
    CHECK(a_slot->state_hash() == file.final_hash);
    REQUIRE(jumper.seek_date(1, 4, 5));
    CHECK(jumper.tick() == target);
    CHECK(a_slot->state_hash() == at_jump);
    REQUIRE(jumper.last_command().has_value());  // the first three commands lie on the first day
    CHECK(jumper.last_command()->text.starts_with(
        "set_speed"));  // the third command: loan, set_rule, then the queued speed

    // One day further.
    const std::uint64_t before = jumper.tick();
    jumper.advance_one_day();
    CHECK(jumper.tick() > before);
    CHECK(a_slot->state().day == 6);
    CHECK_FALSE(jumper.desync().has_value());
}

TEST_CASE("replay: no player input changes the replayed game", "[app][replay]") {
    const fs::path root = temp_dir("locked");
    auto recorded = record(write_map(root));
    app::write_replay(app::capture_replay(*recorded), root / "R1");
    const app::ReplayFile file = app::read_replay(root / "R1");

    std::unique_ptr<app::GameSession> slot;
    app::ReplayPlayer player(file, factory(), slot);
    static_cast<void>(player.advance(11 * kHour));
    sim::Simulation& sim = slot->simulation();
    const std::string before = slot->state_hash();
    const std::size_t journal = sim.journal().size();
    const std::size_t pending = sim.pending_commands();

    const sim::cmd::Result refused = sim.execute_now(sim::cmd::LoanTake{.amount = 999, .term = 1});
    CHECK(refused.reason == sim::cmd::Reason::replay_locked);
    CHECK(sim.execute_now(sim::cmd::make_set_rule("tweak.no_tax", 1)).reason == sim::cmd::Reason::replay_locked);
    sim.submit(sim::cmd::LoanTake{.amount = 999, .term = 1});
    CHECK(sim.pending_commands() == pending);  // only the journal's commands wait
    CHECK(slot->state_hash() == before);
    CHECK(sim.journal().size() == journal);

    // Playing on still reaches the recorded end state: the refused input left no trace.
    static_cast<void>(player.advance(file.ticks));
    CHECK_FALSE(player.desync().has_value());
    CHECK(slot->state_hash() == file.final_hash);
}

TEST_CASE("replay: a wrong command or hash is reported as a desync and stops the playback", "[app][replay]") {
    const fs::path root = temp_dir("desync");
    auto recorded = record(write_map(root));
    app::write_replay(app::capture_replay(*recorded), root / "R1");
    const app::ReplayFile good = app::read_replay(root / "R1");

    // A command that was not part of the game: the first weekly checkpoint no longer matches.
    app::ReplayFile altered = good;
    altered.commands.front().command = sim::cmd::LoanTake{.amount = 1, .term = 3};
    std::unique_ptr<app::GameSession> slot;
    app::ReplayPlayer player(altered, factory(), slot);
    static_cast<void>(player.advance(good.ticks));
    REQUIRE(player.desync().has_value());
    CHECK(player.desync()->tick == app::kReplayCheckpointTicks);
    CHECK_FALSE(player.desync()->at_end);
    CHECK(player.desync()->expected != player.desync()->actual);
    CHECK(player.finished());
    CHECK(player.tick() == app::kReplayCheckpointTicks);  // stopped there, did not play on
    CHECK(player.advance(100) == 0);

    // Only the end differs (no checkpoint): the final hash reports it.
    app::ReplayFile bad_end = good;
    bad_end.checkpoints.clear();
    bad_end.final_hash = std::string(64, '0');
    std::unique_ptr<app::GameSession> slot2;
    app::ReplayPlayer p2(bad_end, factory(), slot2);
    static_cast<void>(p2.advance(good.ticks));
    REQUIRE(p2.desync().has_value());
    CHECK(p2.desync()->at_end);
    CHECK(p2.desync()->tick == good.ticks);

    // A restart clears it.
    p2.restart();
    CHECK_FALSE(p2.desync().has_value());
    CHECK(p2.tick() == 0);
}

TEST_CASE("replay: a damaged or foreign replay folder is refused with a clear message", "[app][replay]") {
    const fs::path root = temp_dir("damaged");
    CHECK_THROWS_AS(app::read_replay(root / "missing"), app::ReplayError);
    fs::create_directories(root / "R");
    std::ofstream(root / "R" / std::string{app::kReplayFileName}) << R"({"format": "other", "version": 1})";
    CHECK_THROWS_AS(app::read_replay(root / "R"), app::ReplayError);
    std::ofstream(root / "R" / std::string{app::kReplayFileName}) << R"({"format": "openA4-replay", "version": 99})";
    CHECK_THROWS_AS(app::read_replay(root / "R"), app::ReplayError);

    auto recorded = record(write_map(root));
    app::write_replay(app::capture_replay(*recorded), root / "replays" / "A");
    app::write_replay(app::capture_replay(*recorded), root / "replays" / "B");
    const auto list = app::list_replays(root / "replays");
    REQUIRE(list.size() == 2);
    CHECK(list.front().folder.filename() == "B");  // newest (last by name) first
    CHECK(list.front().map_name == "TESTSTADT");
    CHECK(list.front().ticks == recorded->ticks());
}
