#include "oa4/app/replay.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>

#include "oa4/core/log.hpp"
#include "oa4/core/version.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/save/command_json.hpp"
#include "oa4/save/json.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/save/sidecar.hpp"

namespace oa4::app {

namespace fs = std::filesystem;
using save::Json;

namespace {

std::int64_t int_of(const Json& root, std::string_view key, std::int64_t fallback = 0) {
    const Json* v = root.find(key);
    return v != nullptr ? v->as_int(fallback) : fallback;
}

std::string string_of(const Json& root, std::string_view key) {
    const Json* v = root.find(key);
    return v != nullptr && v->kind() == Json::Kind::string ? v->as_string() : std::string{};
}

// Replays written before #353 hold the session's game-encoded name (umlauts as f/g/h, lower case); readable text is
// upper case ASCII or UTF-8, so a name with ASCII lower case is converted.
std::string map_name_utf8(std::string name) {
    const bool game_encoded = std::ranges::any_of(name, [](char c) { return c >= 'a' && c <= 'z'; }) &&
                              std::ranges::none_of(name, [](char c) { return static_cast<unsigned char>(c) >= 0x80; });
    return game_encoded ? formats::game_text_to_utf8(name) : name;
}

}  // namespace

ReplayFile capture_replay(GameSession& s) {
    ReplayFile f;
    f.release = std::string{version_string()};
    f.map_name = formats::game_text_to_utf8(s.name());  // the file holds UTF-8
    f.start = s.replay_origin();
    f.modern = s.rules().modern_construction;
    const auto& journal = s.simulation().journal();
    f.commands.assign(journal.begin(), journal.end());
    f.ticks = s.ticks();
    f.end_year = s.state().year;
    f.end_month = s.state().month;
    f.end_day = s.state().day;
    f.checkpoints = s.replay_checkpoints();
    f.final_hash = s.state_hash();
    return f;
}

void write_replay(const ReplayFile& file, const fs::path& folder) {
    OA4_LOG_SCOPE("write_replay", "folder={} ticks={} commands={}", folder.string(), file.ticks, file.commands.size());
    Json root = Json::object();
    root.set("format", Json::string(std::string{kReplayFormat}));
    root.set("version", Json::number(kReplayVersion));
    root.set("release", Json::string(file.release));
    root.set("map", Json::string(file.map_name));
    root.set("modern", Json::boolean(file.modern));
    root.set("from_save", Json::boolean(file.start.from_save));
    root.set("scenario", Json::number(file.start.scenario));
    root.set("first_of_run", Json::boolean(file.start.first_of_run));
    root.set("day_night", Json::boolean(file.start.day_night));
    if (file.start.new_game_setup) {
        root.set("new_game_setup", Json::boolean(*file.start.new_game_setup));
    }
    root.set("rules", save::options_to_json(file.start.rules));
    if (file.start.start.cash) {
        root.set("start_cash", Json::number(*file.start.start.cash));
    }
    if (file.start.start.date) {
        Json d = Json::array();
        for (const unsigned part : *file.start.start.date) {
            d.push_back(Json::number(part));
        }
        root.set("start_date", std::move(d));
    }
    root.set("ticks", Json::number(static_cast<std::int64_t>(file.ticks)));
    Json end = Json::object();
    end.set("year", Json::number(file.end_year));
    end.set("month", Json::number(file.end_month));
    end.set("day", Json::number(file.end_day));
    root.set("end", std::move(end));
    root.set("final_hash", Json::string(file.final_hash));
    Json checkpoints = Json::array();
    for (const ReplayCheckpoint& c : file.checkpoints) {
        Json entry = Json::array();
        entry.push_back(Json::number(static_cast<std::int64_t>(c.tick)));
        entry.push_back(Json::string(c.hash));
        checkpoints.push_back(std::move(entry));
    }
    root.set("checkpoints", std::move(checkpoints));
    root.set("journal", save::commands_to_json(file.commands));

    // Written beside the target and moved over it, so an interrupted write leaves the previous replay of this game.
    const fs::path partial = fs::path{folder}.concat(".tmp");
    std::error_code ec;
    fs::remove_all(partial, ec);
    save::IoReport report;
    file.start.files.write(partial / std::string{kReplayStartFolder},
                           file.start.from_save ? save::WriteKind::save_folder : save::WriteKind::map_folder, report);
    if (!report.ok()) {
        throw ReplayError(std::format("{}: the start files cannot be written: {}", folder.string(), report.summary()));
    }
    {
        std::ofstream out(partial / std::string{kReplayFileName}, std::ios::binary | std::ios::trunc);
        out << root.dump(false);
        if (!out) {
            throw ReplayError(std::format("{}: {} cannot be written", folder.string(), kReplayFileName));
        }
    }
    fs::remove_all(folder, ec);
    ec.clear();
    fs::rename(partial, folder, ec);
    if (ec) {
        throw ReplayError(std::format("{} cannot be put in place: {}", folder.string(), ec.message()));
    }
    OA4_LOG_INFO("app", "replay written to {}: {} ticks, {} commands", folder.string(), file.ticks,
                 file.commands.size());
}

ReplayFile read_replay(const fs::path& folder) {
    OA4_LOG_SCOPE("read_replay", "folder={}", folder.string());
    const fs::path json_path = folder / std::string{kReplayFileName};
    std::ifstream in(json_path, std::ios::binary);
    if (!in) {
        throw ReplayError(std::format("{} is not a replay: {} is missing", folder.string(), kReplayFileName));
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    ReplayFile f;
    try {
        const Json root = Json::parse(text);
        if (!root.is_object() || string_of(root, "format") != kReplayFormat) {
            throw ReplayError(std::format("{}: the format is not {}", json_path.string(), kReplayFormat));
        }
        if (const std::int64_t version = int_of(root, "version"); version > kReplayVersion || version < 1) {
            throw ReplayError(std::format("{}: version {} (this release reads version {})", json_path.string(), version,
                                          kReplayVersion));
        }
        f.release = string_of(root, "release");
        f.map_name = map_name_utf8(string_of(root, "map"));
        const auto flag = [&root](std::string_view key, bool fallback) {
            const Json* v = root.find(key);
            return v != nullptr ? v->as_bool(fallback) : fallback;
        };
        f.modern = flag("modern", true);
        f.start.from_save = flag("from_save", false);
        f.start.scenario = static_cast<unsigned>(int_of(root, "scenario"));
        f.start.first_of_run = flag("first_of_run", false);
        f.start.day_night = flag("day_night", false);
        if (const Json* v = root.find("new_game_setup")) {
            f.start.new_game_setup = v->as_bool(false);
        }
        if (const Json* v = root.find("start_cash"); v != nullptr && v->kind() == Json::Kind::number) {
            f.start.start.cash = static_cast<std::int32_t>(v->as_int(0));
        }
        if (const Json* v = root.find("start_date"); v != nullptr && v->is_array() && v->items().size() == 3) {
            std::array<unsigned, 3> d{};
            for (std::size_t i = 0; i < 3; ++i) {
                d[i] = static_cast<unsigned>(v->items()[i].as_int(0));
            }
            f.start.start.date = d;
        }
        if (const Json* rules = root.find("rules")) {
            f.start.rules = save::options_from_json(*rules);
        }
        f.ticks = static_cast<std::uint64_t>(std::max<std::int64_t>(int_of(root, "ticks"), 0));
        if (const Json* end = root.find("end"); end != nullptr && end->is_object()) {
            f.end_year = static_cast<std::uint16_t>(int_of(*end, "year"));
            f.end_month = static_cast<std::uint16_t>(int_of(*end, "month"));
            f.end_day = static_cast<std::uint16_t>(int_of(*end, "day"));
        }
        f.final_hash = string_of(root, "final_hash");
        if (const Json* list = root.find("checkpoints"); list != nullptr && list->is_array()) {
            for (const Json& e : list->items()) {
                if (e.is_array() && e.items().size() == 2) {
                    f.checkpoints.push_back(
                        {.tick = static_cast<std::uint64_t>(e.items()[0].as_int(0)), .hash = e.items()[1].as_string()});
                }
            }
        }
        const Json* journal = root.find("journal");
        if (journal == nullptr) {
            throw ReplayError(std::format("{}: no journal", json_path.string()));
        }
        f.commands = save::commands_from_json(*journal);
    } catch (const ReplayError&) {
        throw;
    } catch (const std::exception& e) {
        throw ReplayError(std::format("{} cannot be read: {}", json_path.string(), e.what()));
    }
    save::IoReport report;
    try {
        f.start.files = save::SaveSet::read(folder / std::string{kReplayStartFolder},
                                            f.start.from_save ? save::SetKind::save : save::SetKind::map, report);
    } catch (const std::exception& e) {
        throw ReplayError(std::format("{}: the start files cannot be read: {}", folder.string(), e.what()));
    }
    if (report.original_failed) {
        throw ReplayError(std::format("{}: the start files cannot be read: {}", folder.string(), report.summary()));
    }
    f.start.origin = folder.string();
    return f;
}

bool has_replays(const fs::path& dir) {
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_directory(ec) && fs::exists(it->path() / std::string{kReplayFileName}, ec)) {
            return true;
        }
    }
    return false;
}

std::vector<ReplayInfo> list_replays(const fs::path& dir) {
    std::vector<fs::path> folders;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_directory(ec) && fs::exists(it->path() / std::string{kReplayFileName}, ec)) {
            folders.push_back(it->path());
        }
    }
    std::ranges::sort(folders, std::greater<>{});
    std::vector<ReplayInfo> out;
    for (const fs::path& folder : folders) {
        try {
            const ReplayFile f = read_replay(folder);
            out.push_back({.folder = folder,
                           .map_name = f.map_name,
                           .end_year = f.end_year,
                           .end_month = f.end_month,
                           .end_day = f.end_day,
                           .ticks = f.ticks});
        } catch (const std::exception& e) {
            OA4_LOG_WARN("app", "replay {} left out of the list: {}", folder.string(), e.what());
        }
    }
    return out;
}

std::unique_ptr<GameSession> start_replay_session(const ReplayFile& file, const world::GameTables* tables,
                                                  const GameMods* mods, sim::city::BasePriceSource bases) {
    bases.day_night = file.start.day_night;
    std::unique_ptr<GameSession> s;
    if (file.start.from_save) {
        s = GameSession::load(file.start.files, file.start.origin, tables, file.start.rules, {}, mods, &bases);
    } else {
        s = GameSession::new_game(file.start.files, file.start.origin, file.start.scenario, tables, file.start.rules,
                                  {}, mods, &bases, file.start.first_of_run, file.start.start);
    }
    s->simulation().set_modern_construction(file.modern);
    if (file.start.new_game_setup) {
        s->mark_loaded_before_first_game(*file.start.new_game_setup);
    }
    return s;
}

// --- player -----------------------------------------------------------------------------------------------------

ReplayPlayer::ReplayPlayer(ReplayFile file, SessionFactory factory, std::unique_ptr<GameSession>& slot)
    : file_(std::move(file)), factory_(std::move(factory)), slot_(slot) {
    start();
}

void ReplayPlayer::start() {
    desync_.reset();
    next_checkpoint_ = 0;
    end_checked_ = false;
    game_over_ = false;
    slot_ = factory_(file_);
    if (!slot_) {
        throw ReplayError(std::format("{}: the game cannot be started", file_.start.origin));
    }
    sim::Simulation& sim = slot_->simulation();
    for (const sim::cmd::Issued& c : file_.commands) {
        if (!sim.schedule(c)) {
            throw ReplayError(std::format("{}: command at tick {} cannot be scheduled", file_.start.origin, c.tick));
        }
    }
    sim.set_input_locked(true);
    OA4_LOG_INFO("app", "replay of '{}' started: {} ticks, {} commands, {} checkpoints", file_.map_name, file_.ticks,
                 file_.commands.size(), file_.checkpoints.size());
}

void ReplayPlayer::restart() {
    start();
}

std::optional<ReplayPlayer::LastCommand> ReplayPlayer::last_command() const {
    const auto& journal = slot_->simulation().journal();
    if (journal.empty()) {
        return std::nullopt;
    }
    return LastCommand{
        .tick = journal.back().tick, .text = sim::cmd::to_string(journal.back().command), .index = journal.size()};
}

void ReplayPlayer::check_end() {
    if (end_checked_ || desync_ || tick() < file_.ticks) {
        return;
    }
    end_checked_ = true;
    // The recorded game's last commands (execute_now after its last tick) ran at this tick without a tick.
    slot_->simulation().run_due_commands();
    if (file_.final_hash.empty()) {
        return;
    }
    const std::string actual = slot_->state_hash();
    if (actual != file_.final_hash) {
        desync_ = ReplayDesync{.tick = tick(), .expected = file_.final_hash, .actual = actual, .at_end = true};
        OA4_LOG_ERROR("app", "replay desync at the end (tick {}): state hash {} but the recording has {}", tick(),
                      actual, file_.final_hash);
    }
}

std::uint64_t ReplayPlayer::advance(std::uint64_t count) {
    std::uint64_t done = 0;
    while (done < count && !finished()) {
        const sim::Outcome outcome = slot_->tick();
        ++done;
        if (sim::Events events = slot_->take_events(); !events.empty() && sink_) {
            sink_(events);
        }
        const std::uint64_t now = tick();
        if (now % kReplayCheckpointTicks == 0 && !slot_->replay_checkpoints().empty()) {
            while (next_checkpoint_ < file_.checkpoints.size() && file_.checkpoints[next_checkpoint_].tick < now) {
                ++next_checkpoint_;
            }
            if (next_checkpoint_ < file_.checkpoints.size() && file_.checkpoints[next_checkpoint_].tick == now) {
                const std::string& actual = slot_->replay_checkpoints().back().hash;
                const std::string& expected = file_.checkpoints[next_checkpoint_].hash;
                if (actual != expected) {
                    desync_ = ReplayDesync{.tick = now, .expected = expected, .actual = actual, .at_end = false};
                    OA4_LOG_ERROR(
                        "app",
                        "replay desync at tick {} ({:03}-{:02}-{:02}): checkpoint hash {} but the recording has {}",
                        now, slot_->state().year, slot_->state().month, slot_->state().day, actual, expected);
                    return done;
                }
            }
        }
        if (outcome != sim::Outcome::running) {
            game_over_ = true;
            if (now < file_.ticks) {
                desync_ = ReplayDesync{.tick = now, .expected = "running", .actual = "game ended", .at_end = false};
                OA4_LOG_ERROR("app", "replay desync at tick {}: the game ended, the recording goes on to tick {}", now,
                              file_.ticks);
            }
        }
        if (now >= file_.ticks) {
            break;
        }
    }
    check_end();
    return done;
}

void ReplayPlayer::advance_one_day() {
    const auto day_of = [this] {
        const sim::GameState& s = slot_->state();
        return std::tuple{s.year, s.month, s.day};
    };
    const auto start = day_of();
    while (!finished() && day_of() == start) {
        static_cast<void>(advance(1));
    }
}

void ReplayPlayer::seek_tick(std::uint64_t target) {
    target = std::min(target, file_.ticks);
    if (target < tick()) {
        restart();
    }
    static_cast<void>(advance(target - tick()));
}

bool ReplayPlayer::seek_date(std::uint16_t year, std::uint16_t month, std::uint16_t day) {
    const auto target = std::tuple{year, month, day};
    const auto now = [this] {
        const sim::GameState& s = slot_->state();
        return std::tuple{s.year, s.month, s.day};
    };
    if (now() > target) {
        restart();
    }
    while (now() < target && !finished()) {
        static_cast<void>(advance(1));
    }
    return now() >= target;
}

}  // namespace oa4::app
