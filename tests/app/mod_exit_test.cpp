// Exit tests of milestone M8 (roadmap M8.16, docs/roadmap/m8.md): the game path of the app (GameSession + GameMods)
// with no mods, with mods that do nothing and with the two sample mods of examples/mods installed as zip files.
//
//   vanilla      no mod layer, an empty mods folder, installed but disabled mods and no-op mods (a rule patch that
//                sets vanilla values, a Lua mod on every hook that changes nothing) give the same game, byte for byte,
//                with the vanilla rules hash; the vanilla saves are the same files
//   determinism  the sample mods: two runs and a run that saves in the middle are identical; a save loaded twice
//                plays on identically
//   saves        a vanilla save stays vanilla when mods are installed; a save with mods loads without them and
//                lists them (the message box text is checked in app_test.cpp)
//   performance  the hook overhead of the sample mods and of a mod on every hook against the vanilla run
//
// Own synthetic data and the CC0 sample mods only (no game data).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "oa4/app/game_mods.hpp"
#include "oa4/app/session.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/mods/zip_writer.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/scripting/lua_hooks.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/mod_hooks.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4_test_paths.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>  // GetThreadTimes
#else
#include <ctime>  // clock_gettime
#endif

namespace {

namespace fs = std::filesystem;
using namespace oa4;

fs::path temp_dir(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-mod-exit-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void write_text(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
}

std::string read_bytes(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A map folder with zeroed layers and a valid start date; with `stations` three active stations (one large, one
// with an upkeep extra), so the economy core books station upkeep every day.
fs::path write_map(const fs::path& root, const char* name, bool stations) {
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    av.state.stammkapital = 4000;
    set.set_av(av, save::AvWriteMode::preserve);
    if (stations) {
        sim::GameState s;
        s.stations[0] = {.active = true, .byte3 = 0x10, .word3a = 0};
        s.stations[1] = {.active = true, .byte3 = 0x50, .word3a = 0};
        s.stations[2] = {.active = true, .byte3 = 0x10, .word3a = 0x30};
        set.write_network(s);
    }
    const fs::path folder = root / name;
    save::IoReport report;
    set.write(folder, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    return folder;
}

// Zero-filled DGROUP windows: the transport and city models run (on an empty map) next to the economy.
world::GameTables model_tables() {
    world::GameTables t;
    for (const auto& r : sim::transport::kDsRanges) {
        t.transport.windows.push_back(
            {.ds = static_cast<std::uint16_t>(r.begin), .bytes = std::vector<std::uint8_t>(r.end - r.begin, 0)});
    }
    for (const auto& r : sim::city::kCityDsRanges) {
        t.city_windows.push_back(
            {.ds = static_cast<std::uint16_t>(r.begin), .bytes = std::vector<std::uint8_t>(r.end - r.begin, 0)});
    }
    return t;
}

// Installs examples/mods/<name> into `mods_dir` as <name>.zip, the way players get it.
void install_sample_zip(const fs::path& mods_dir, std::string_view name) {
    const mods::Package folder = mods::read_package(fs::path(OA4_EXAMPLE_MODS_DIR) / name, {});
    REQUIRE(folder.ok());
    std::vector<mods::ZipFile> entries;
    for (const mods::PackageFile& f : folder.files) {
        mods::ZipFile z{.path = f.path, .data = {}};
        REQUIRE_FALSE(mods::read_package_file(folder, f.path, z.data));
        entries.push_back(std::move(z));
    }
    fs::create_directories(mods_dir);
    const auto error = mods::write_zip(mods_dir / (std::string(name) + ".zip"), entries);
    INFO(error.value_or(""));
    REQUIRE_FALSE(error.has_value());
}

fs::path sample_mods(const fs::path& root) {
    const fs::path dir = root / "sample-mods";
    install_sample_zip(dir, "cheap_stations");
    install_sample_zip(dir, "loyalty_bonus");
    return dir;
}

// A data mod that sets two rules to their vanilla values and brings texts, and a Lua mod with a handler on every event
// and a filter on every filter hook of the catalogue that change nothing.
fs::path noop_mods(const fs::path& root) {
    const fs::path dir = root / "noop-mods";
    write_text(dir / "noop_data" / "mod.json",
               R"({"manifest": 1, "id": "noop_data", "name": "No-op data", "version": "1.0.0", "authors": ["Test"],)"
               R"( "license": "CC0-1.0", "game": "*", "contents": {"rules": ["rules/same.json"], "texts": "texts"}})");
    write_text(dir / "noop_data" / "rules" / "same.json",
               R"({"set": {"economy.upkeep.station.small": 3, "economy.upkeep.station.large": 5}})");
    write_text(dir / "noop_data" / "texts" / "en.json", R"({"mod": {"about": "NOTHING CHANGES"}})");
    std::string lua;
    for (const sim::HookInfo& h : sim::hook_catalogue()) {
        if (h.id == sim::HookId::mod_event) {
            continue;  // stands for the mods' own events (oa4.events.emit), not a name to subscribe to
        }
        if (h.kind == sim::HookKind::filter) {
            lua += std::format("oa4.filter(\"{}\", function(value, ctx) return value end)\n", h.name);
        } else {
            lua += std::format("oa4.on(\"{}\", function(ev) local seen = ev end)\n", h.name);
        }
    }
    write_text(dir / "noop_lua" / "mod.json",
               R"({"manifest": 1, "id": "noop_lua", "name": "No-op Lua", "version": "1.0.0", "authors": ["Test"],)"
               R"( "license": "CC0-1.0", "game": "*", "api": "1.0",)"
               R"( "contents": {"scripts": {"sim": "scripts/main.lua"}}})");
    write_text(dir / "noop_lua" / "scripts" / "main.lua", lua);
    return dir;
}

struct Date {
    std::uint16_t month;
    std::uint16_t day;
    std::uint16_t hour;
};

std::string state_digest(const sim::GameState& state) {
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state = state;
    return oa4::sha256_hex(save::encode_av(av, save::AvWriteMode::canonical));
}

// What a run leaves behind: the game state at the start of every game day, the mod message boxes and the save folder
// written at the end (file name -> SHA-256).
struct Trace {
    std::vector<std::string> days;
    std::vector<std::string> messages;
    std::map<std::string, std::string> files;
    std::string sidecar;
    std::string rules_hash;
    std::int64_t cash = 0;
};

std::map<std::string, std::string> folder_files(const fs::path& folder) {
    std::map<std::string, std::string> out;
    for (const fs::directory_entry& e : fs::directory_iterator(folder)) {
        out[e.path().filename().string()] = oa4::sha256_hex(read_bytes(e.path()));
    }
    return out;
}

// Plays `s` up to `until` (year 1), recording each day; with `save_at` it writes a save there and plays on.
void play_until(app::GameSession& s, Date until, Trace& t, const fs::path* save_at = nullptr, Date save_date = {}) {
    std::uint16_t day = s.state().day;
    while (!(s.state().month == until.month && s.state().day == until.day && s.state().hour == until.hour)) {
        if (s.tick() != sim::Outcome::running) {  // not REQUIRE per tick: millions of assertions slow ASan down
            FAIL("the game ended at " << s.state().month << "/" << s.state().day);
        }
        for (scripting::UiMessage& m : s.take_mod_messages()) {
            t.messages.push_back(m.mod + ": " + m.text);
        }
        if (s.state().day != day) {
            day = s.state().day;
            t.days.push_back(state_digest(s.state()));
        }
        if (save_at != nullptr && s.state().month == save_date.month && s.state().day == save_date.day &&
            s.state().hour == save_date.hour && s.state().sub_tick == 0) {
            REQUIRE(s.save(*save_at).ok());
        }
    }
}

void finish(app::GameSession& s, const fs::path& out, Trace& t) {
    REQUIRE(s.save(out).ok());
    t.files = folder_files(out);
    t.sidecar = read_bytes(out / "OPENA4.JSON");
    t.files.erase("OPENA4.JSON");  // compared on its own: it names the mods
    t.rules_hash = s.rules_hash();
    t.cash = s.state().cash;
}

Trace new_game_run(const fs::path& map, const world::GameTables* tables, const app::GameMods* mods, Date until,
                   const fs::path& out, const fs::path* save_at = nullptr, Date save_date = {}) {
    auto s = app::GameSession::new_game(map, 1, tables, {}, {}, mods);
    Trace t;
    t.days.push_back(state_digest(s->state()));
    play_until(*s, until, t, save_at, save_date);
    finish(*s, out, t);
    return t;
}

void check_same_game(const Trace& a, const Trace& b) {
    REQUIRE(a.days.size() == b.days.size());
    for (std::size_t i = 0; i < a.days.size(); ++i) {
        INFO("day " << i);
        REQUIRE(a.days[i] == b.days[i]);
    }
    CHECK(a.messages == b.messages);
    CHECK(a.files == b.files);
    CHECK(a.rules_hash == b.rules_hash);
    CHECK(a.cash == b.cash);
}

constexpr Date kEnd{.month = 8, .day = 2, .hour = 5};  // four month events (May..August)

}  // namespace

TEST_CASE("M8 exit: no mods, an empty mods folder, disabled mods and no-op mods give the vanilla game",
          "[app][mods][exit][vanilla]") {
    const fs::path root = temp_dir("vanilla");
    const app::GameMods empty(root / "no-mods");
    const app::GameMods disabled(sample_mods(root), "en",
                                 app::ModChoices{.enabled = std::vector<std::string>{}, .defaults = {}});
    const app::GameMods noop(noop_mods(root));
    REQUIRE(noop.load_problems().empty());
    REQUIRE(disabled.loaded() != nullptr);
    CHECK(disabled.game_affecting().empty());

    const world::GameTables tables = model_tables();
    struct Config {
        const char* name;
        fs::path map;
        const world::GameTables* tables;
        Date until;
    };
    const std::vector<Config> configs{
        {.name = "economy", .map = write_map(root, "MAP01", true), .tables = nullptr, .until = kEnd},
        {.name = "models", .map = write_map(root, "MAP02", false), .tables = &tables, .until = {6, 2, 5}},
    };
    for (const Config& c : configs) {
        INFO(c.name);
        const fs::path out = root / c.name;
        const Trace vanilla = new_game_run(c.map, c.tables, nullptr, c.until, out / "SAV-NONE");
        const Trace with_empty = new_game_run(c.map, c.tables, &empty, c.until, out / "SAV-EMPTY");
        const Trace with_disabled = new_game_run(c.map, c.tables, &disabled, c.until, out / "SAV-DISABLED");
        check_same_game(vanilla, with_empty);
        check_same_game(vanilla, with_disabled);
        // The vanilla saves are the same files, sidecar included: nothing records an empty or disabled mod set.
        CHECK(with_empty.sidecar == vanilla.sidecar);
        CHECK(with_disabled.sidecar == vanilla.sidecar);
        CHECK(save::Sidecar::from_json_text(vanilla.sidecar).mods.empty());

        auto s = app::GameSession::new_game(c.map, 1, c.tables, {}, {}, &noop);
        REQUIRE(s->mods() != nullptr);
        CHECK(s->mods()->active_ids() == std::vector<std::string>{"noop_data", "noop_lua"});
        for (const app::ModNotice& n : s->take_mod_notices()) {
            FAIL_CHECK(n.id << " cannot start: " << n.reason);
        }
        REQUIRE(s->mods()->scripts() != nullptr);
        Trace with_noop;
        with_noop.days.push_back(state_digest(s->state()));
        play_until(*s, c.until, with_noop);
        CHECK(s->mods()->scripts()->sandbox("noop_lua")->error_count() == 0);
        CHECK(s->take_mod_notices().empty());
        finish(*s, out / "SAV-NOOP", with_noop);
        check_same_game(vanilla, with_noop);  // rules hash too: a patch to the vanilla value is no change
        CHECK(save::Sidecar::from_json_text(with_noop.sidecar).mods.size() == 2);
    }
    // Without tables the rules are the spec keys alone: the hash is the vanilla hash of no EXE.
    const Trace economy = new_game_run(configs[0].map, nullptr, &noop, {4, 2, 0}, root / "SAV-HASH");
    CHECK(economy.rules_hash == sim::vanilla_rules_hash(nullptr, nullptr));
}

TEST_CASE("M8 exit: the sample mods from zips change the game and are deterministic, also across a save",
          "[app][mods][exit][determinism]") {
    const fs::path root = temp_dir("samples");
    const fs::path map = write_map(root, "MAP01", true);
    const app::GameMods mods(sample_mods(root));
    REQUIRE(mods.load_problems().empty());
    REQUIRE(mods.loaded()->resolution().load_order.size() == 2);
    const app::GameMods only_data(
        root / "sample-mods", "en",
        app::ModChoices{.enabled = std::vector<std::string>{"cheap_stations"}, .defaults = {}});

    const Trace vanilla = new_game_run(map, nullptr, nullptr, kEnd, root / "SAV-VANILLA");
    const Trace first = new_game_run(map, nullptr, &mods, kEnd, root / "SAV-A");
    const Trace second = new_game_run(map, nullptr, &mods, kEnd, root / "SAV-B");
    const fs::path middle = root / "SAV-MIDDLE";
    constexpr Date kMiddle{.month = 6, .day = 15, .hour = 12};
    const Trace saved_on = new_game_run(map, nullptr, &mods, kEnd, root / "SAV-C", &middle, kMiddle);
    check_same_game(first, second);
    CHECK(first.sidecar == second.sidecar);
    check_same_game(first, saved_on);  // saving in the middle changes nothing
    CHECK(first.sidecar == saved_on.sidecar);

    // The mods did what their docs say: one loyalty bonus (interval 3) and less station upkeep.
    REQUIRE(first.messages.size() == 1);
    CHECK(first.messages[0].starts_with("loyalty_bonus: "));
    CHECK(first.rules_hash != vanilla.rules_hash);
    const Trace data_only = new_game_run(map, nullptr, &only_data, kEnd, root / "SAV-DATA");
    CHECK(data_only.cash > vanilla.cash);         // cheaper stations
    CHECK(first.cash > data_only.cash + 90'000);  // plus the bonus of 100,000 (x 10 DM)
    const save::Sidecar sidecar = save::Sidecar::from_json_text(first.sidecar);
    REQUIRE(sidecar.mods.size() == 2);
    CHECK(sidecar.mods[0].id == "cheap_stations");
    CHECK(sidecar.mods[1].id == "loyalty_bonus");
    CHECK(sidecar.mods[1].storage == R"({"s:months":4,"s:paid":100000})");

    // The save of the middle, loaded twice: the same game both times, with the same mods and their state.
    std::vector<Trace> loaded(2);
    for (std::size_t i = 0; i < loaded.size(); ++i) {
        auto s = app::GameSession::load(middle, nullptr, {}, {}, &mods);
        CHECK(s->mod_changes().empty());
        CHECK(s->mods()->active_ids() == std::vector<std::string>{"cheap_stations", "loyalty_bonus"});
        CHECK(s->rules_hash() == first.rules_hash);
        play_until(*s, kEnd, loaded[i]);
        finish(*s, root / ("SAV-LOADED" + std::to_string(i)), loaded[i]);
    }
    check_same_game(loaded[0], loaded[1]);
    CHECK(loaded[0].sidecar == loaded[1].sidecar);
    CHECK(loaded[0].messages == first.messages);
    CHECK(save::Sidecar::from_json_text(loaded[0].sidecar).mods == sidecar.mods);
}

TEST_CASE("M8 exit: a vanilla save stays vanilla with mods installed; a save with mods loads without them",
          "[app][mods][exit][saves]") {
    const fs::path root = temp_dir("saves");
    const fs::path map = write_map(root, "MAP01", true);
    const app::GameMods mods(sample_mods(root));
    const app::GameMods none(root / "no-mods");

    // Vanilla save, loaded with the samples installed and without any mod layer: the same files are written.
    (void)new_game_run(map, nullptr, nullptr, {4, 20, 9}, root / "SAV01");
    {
        auto with_mods = app::GameSession::load(root / "SAV01", nullptr, {}, {}, &mods);
        CHECK(with_mods->mods()->active_ids().empty());  // no mod joins a game (D3 (c))
        CHECK(with_mods->mod_changes().differences.empty());
        CHECK(with_mods->mod_changes().not_in_save.size() == 2);
        REQUIRE(with_mods->save(root / "SAV02").ok());
        auto bare = app::GameSession::load(root / "SAV01", nullptr);
        REQUIRE(bare->save(root / "SAV03").ok());
    }
    CHECK(folder_files(root / "SAV02") == folder_files(root / "SAV03"));
    CHECK(save::Sidecar::from_json_text(read_bytes(root / "SAV02" / "OPENA4.JSON")).mods.empty());
    CHECK_FALSE(app::read_slot_info(root / "SAV02").modded);

    // A save with both samples, loaded with no mods installed: it runs on, the mods are listed as missing and their
    // records are written back unchanged (the message box text: app_test.cpp).
    (void)new_game_run(map, nullptr, &mods, {5, 2, 5}, root / "SAV04");
    const save::Sidecar modded = save::Sidecar::from_json_text(read_bytes(root / "SAV04" / "OPENA4.JSON"));
    REQUIRE(modded.mods.size() == 2);
    CHECK(app::read_slot_info(root / "SAV04").modded);
    auto loaded = app::GameSession::load(root / "SAV04", nullptr, {}, {}, &none);
    const save::ModComparison changes = loaded->mod_changes();
    REQUIRE(changes.differences.size() == 2);
    CHECK(changes.differences[0].change == save::ModChange::missing);
    CHECK(changes.differences[0].to_string() == "cheap_stations: missing (saved with 1.0.0)");
    CHECK(changes.differences[1].to_string() == "loyalty_bonus: missing (saved with 1.1.0)");
    Trace on;
    play_until(*loaded, {5, 10, 0}, on);
    REQUIRE(loaded->save(root / "SAV05").ok());
    CHECK(save::Sidecar::from_json_text(read_bytes(root / "SAV05" / "OPENA4.JSON")).mods == modded.mods);
}

namespace {

// CPU seconds of the calling thread (the simulation and the mod hooks run on it). Unlike wall-clock time it does not
// grow when other processes load the machine (parallel ctest, other builds), which made the budget check below flaky.
double thread_cpu_seconds() {
#ifdef _WIN32
    FILETIME created{};
    FILETIME exited{};
    FILETIME kernel{};
    FILETIME user{};
    if (GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user) == 0) {
        FAIL("GetThreadTimes failed, error " << GetLastError());
    }
    const auto ticks = [](const FILETIME& f) {
        return (static_cast<std::uint64_t>(f.dwHighDateTime) << 32U) | f.dwLowDateTime;
    };
    return static_cast<double>(ticks(kernel) + ticks(user)) * 1e-7;  // 100 ns units
#else
    timespec now{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now) != 0) {
        FAIL("clock_gettime(CLOCK_THREAD_CPUTIME_ID) failed");
    }
    return static_cast<double>(now.tv_sec) + static_cast<double>(now.tv_nsec) * 1e-9;
#endif
}

// CPU seconds of the best of `rounds` runs of a new game to kEnd; the variants run interleaved so that a slow phase of
// the machine (cache pressure, clock changes) hits all of them.
std::vector<double> best_times(const fs::path& map, const std::vector<const app::GameMods*>& variants, int rounds) {
    std::vector<double> best(variants.size(), 1e9);
    for (int r = 0; r < rounds; ++r) {
        for (std::size_t v = 0; v < variants.size(); ++v) {
            auto s = app::GameSession::new_game(map, 1, nullptr, {}, {}, variants[v]);
            const double start = thread_cpu_seconds();
            while (!(s->state().month == kEnd.month && s->state().day == kEnd.day && s->state().hour == kEnd.hour)) {
                (void)s->tick();
            }
            best[v] = std::min(best[v], thread_cpu_seconds() - start);
        }
    }
    return best;
}

}  // namespace

// Budget (decided by Claude 2026-12-06, pending owner review): the sample mods may cost at most 50 % over the vanilla
// run, a mod with a handler or filter on all 40 hooks at most 4x (measured: docs/roadmap/m8.md M8.16). Thread CPU time
// (not wall time), best of three interleaved runs and 50 ms of absolute room keep this stable on loaded and shared
// machines and in release builds, where a run takes only some 20 ms (Windows counts CPU time in ~16 ms steps).
TEST_CASE("M8 exit: hook overhead of the sample mods and of a mod on every hook", "[app][mods][exit][perf]") {
    const fs::path root = temp_dir("perf");
    const fs::path map = write_map(root, "MAP01", true);
    const app::GameMods samples(sample_mods(root));
    const app::GameMods noop(noop_mods(root));
    const std::vector<double> t = best_times(map, {nullptr, &samples, &noop}, 3);
    std::printf(
        "M8 exit perf (4 months, economy, %u ticks): vanilla %.3f s, sample mods %.3f s (%.2fx), no-op mod on "
        "every hook %.3f s (%.2fx)\n",
        static_cast<unsigned>(123 * sim::kTicksPerDay + 5 * sim::kTicksPerHour), t[0], t[1], t[1] / t[0], t[2],
        t[2] / t[0]);
    CHECK(t[1] <= t[0] * 1.5 + 0.05);
    CHECK(t[2] <= t[0] * 4.0 + 0.05);
}
