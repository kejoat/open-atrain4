// Saves with mods (roadmap M8.10, design docs/design/mod-api.md 9.1, D3 (c)): a new game records its game-affecting
// mods in OPENA4.JSON version 2, a load restores them (settings, storage, generator, pending events), missing and
// changed mods are reported and the records of missing mods are written back unchanged; a version-1 sidecar loads.
// Own synthetic data and the sample mods of the tests only (no game data).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "../sim/sim_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/app/game_mods.hpp"
#include "oa4/app/session.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/scripting/lua_hooks.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4_test_paths.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;

fs::path temp_dir(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-mod-saves-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void write_text(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
}

std::string read_text(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void replace_in(const fs::path& file, const std::string& from, const std::string& to) {
    std::string text = read_text(file);
    const auto at = text.find(from);
    REQUIRE(at != std::string::npos);
    text.replace(at, from.size(), to);
    write_text(file, text);
}

// A map folder MAP01 with zeroed layers and a valid start date.
fs::path write_map(const fs::path& root) {
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    av.state.stammkapital = 4000;
    const std::string name = "MODSTADT";
    std::copy(name.begin(), name.end(), av.raw.begin() + save::av::name);
    set.set_av(av, save::AvWriteMode::preserve);
    const fs::path folder = root / "MAP01";
    save::IoReport report;
    set.write(folder, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    return folder;
}

constexpr std::int32_t kModCash = 20'000'000;

// The mods folder: the sample Lua mod "monthly subsidy" (threshold raised so it pays), a data mod that sets the
// start cash, a Lua mod that counts loans and draws random numbers, and a cosmetic mod (texts only).
fs::path write_mods(const fs::path& root) {
    const fs::path mods = root / "mods";
    fs::create_directories(mods);
    fs::copy(fs::path(OA4_SCRIPTING_MODS_DIR) / "monthly_subsidy", mods / "monthly_subsidy",
             fs::copy_options::recursive);
    replace_in(mods / "monthly_subsidy" / "mod.json", R"("default": 1000000,)", R"("default": 50000000,)");
    write_text(mods / "start_cash" / "mod.json",
               R"({"manifest": 1, "id": "start_cash", "name": "Start cash", "version": "1.0.0",)"
               R"( "authors": ["Test"], "license": "CC0-1.0", "game": "*",)"
               R"( "contents": {"rules": ["rules/cash.json"]}})");
    write_text(mods / "start_cash" / "rules" / "cash.json",
               R"({"set": {"economy.newgame.cash": )" + std::to_string(kModCash) + "}}");
    write_text(mods / "loan_counter" / "mod.json",
               R"({"manifest": 1, "id": "loan_counter", "name": "Loan counter", "version": "1.0.0",)"
               R"( "authors": ["Test"], "license": "CC0-1.0", "game": "*", "api": "1.0",)"
               R"( "contents": {"scripts": {"sim": "scripts/main.lua"}}})");
    write_text(mods / "loan_counter" / "scripts" / "main.lua", R"(
oa4.on("game.init", function(ctx)
  oa4.storage.loans = 0
  oa4.storage.draws = 0
  oa4.storage.last = oa4.random(1, 1000000)
end)
oa4.on("economy.loan_taken", function(ev)
  oa4.storage.loans = oa4.storage.loans + 1
  oa4.storage.last_loan = ev.amount
  oa4.storage.last = oa4.random(1, 1000000)
end)
oa4.on("time.day", function(ev)
  oa4.storage.draws = oa4.storage.draws + 1
  oa4.storage.last = oa4.random(1, 1000000)
  if oa4.storage.last % 7 == 0 then
    oa4.economy.book("subsidiaries", "income", 1)
  end
end)
)");
    write_text(mods / "cosmetic" / "mod.json",
               R"({"manifest": 1, "id": "cosmetic", "name": "Cosmetic", "version": "1.0.0",)"
               R"( "authors": ["Test"], "license": "CC0-1.0", "game": "*", "contents": {"texts": "texts"}})");
    write_text(mods / "cosmetic" / "texts" / "en.json", R"({"mod": {"hello": "HELLO"}})");
    return mods;
}

save::Sidecar read_sidecar(const fs::path& folder) {
    return save::Sidecar::from_json_text(read_text(folder / "OPENA4.JSON"));
}

void tick_until(app::GameSession& s, std::uint16_t month, std::uint16_t day, std::uint16_t hour) {
    while (!(s.state().month == month && s.state().day == day && s.state().hour == hour)) {
        REQUIRE(s.tick() == sim::Outcome::running);
    }
}

}  // namespace

TEST_CASE("mod saves: a new game records its mods, a load restores them", "[app][mods][saves]") {
    const fs::path root = temp_dir("roundtrip");
    const fs::path map = write_map(root);
    const app::GameMods mods(write_mods(root));
    REQUIRE(mods.loaded() != nullptr);
    REQUIRE(mods.loaded()->resolution().load_order.size() == 4);
    const std::vector<mods::Package> affecting = mods.game_affecting();
    REQUIRE(affecting.size() == 3);  // the cosmetic mod is global, not part of the game (D3 (c))

    auto s = app::GameSession::new_game(map, 1, nullptr, {}, {}, &mods);
    REQUIRE(s->mods() != nullptr);
    CHECK(s->mods()->active_ids() == std::vector<std::string>{"loan_counter", "monthly_subsidy", "start_cash"});
    CHECK(s->state().cash == kModCash);  // the data mod's rule patch
    CHECK(s->mod_changes().empty());
    tick_until(*s, 5, 1, 5);
    const std::vector<scripting::UiMessage> paid = s->take_mod_messages();
    REQUIRE(paid.size() == 1);
    CHECK(paid[0].mod == "monthly_subsidy");
    REQUIRE(s->save(root / "SAV01").ok());

    const save::Sidecar first = read_sidecar(root / "SAV01");
    CHECK(first.version == 2);
    CHECK_FALSE(first.vanilla);
    CHECK_FALSE(first.remake_only);
    CHECK(first.rules_hash == s->rules_hash());
    REQUIRE(first.mods.size() == 3);
    CHECK(first.mods[0].id == "loan_counter");
    CHECK(first.mods[1].id == "monthly_subsidy");
    CHECK(first.mods[1].version == "1.1.0");
    CHECK(first.mods[1].api == "1.0");
    CHECK(first.mods[1].package == "sha256:" + affecting[1].hash);
    CHECK_FALSE(first.mods[1].package.empty());
    CHECK(first.mods[1].storage == R"({"s:paid":100000,"s:payments":1})");
    REQUIRE(first.mods[1].settings.find("threshold") != nullptr);
    CHECK(first.mods[1].settings.find("threshold")->as_int() == 50'000'000);
    CHECK(first.mods[0].rng != 0);
    CHECK(first.mods[2].id == "start_cash");
    CHECK(first.mods[2].storage == "{}");
    CHECK(first.mods[2].api.empty());
    const app::SlotInfo slot = app::read_slot_info(root / "SAV01");
    CHECK(slot.modded);
    CHECK_FALSE(slot.remake_only);

    auto loaded = app::GameSession::load(root / "SAV01", nullptr, {}, {}, &mods);
    CHECK(loaded->mod_changes().empty());
    CHECK(loaded->rules_hash() == s->rules_hash());
    CHECK(loaded->state().cash == s->state().cash);
    REQUIRE(loaded->save(root / "SAV02").ok());
    const save::Sidecar second = read_sidecar(root / "SAV02");
    CHECK(second.mods == first.mods);  // storage and generators unchanged by the load (next hour, no events)

    // A load without the GameMods keeps the records as they are.
    auto bare = app::GameSession::load(root / "SAV01", nullptr);
    REQUIRE(bare->save(root / "SAV03").ok());
    CHECK(read_sidecar(root / "SAV03").mods == first.mods);
    CHECK_FALSE(read_sidecar(root / "SAV03").vanilla);
}

TEST_CASE("mod saves: missing and changed mods are reported, a missing mod's record is kept", "[app][mods][saves]") {
    const fs::path root = temp_dir("missing");
    const fs::path map = write_map(root);
    const fs::path mods_dir = write_mods(root);
    // remake_only on the data mod marks the save (design 9.1).
    replace_in(mods_dir / "start_cash" / "mod.json", R"("game": "*",)", R"("game": "*", "remake_only": true,)");
    save::Sidecar first;
    {
        const app::GameMods mods(mods_dir);
        auto s = app::GameSession::new_game(map, 1, nullptr, {}, {}, &mods);
        CHECK(s->mods()->remake_only());
        REQUIRE(s->save(root / "SAV01").ok());
        first = read_sidecar(root / "SAV01");
        CHECK(first.remake_only);
        CHECK(app::read_slot_info(root / "SAV01").remake_only);
    }

    fs::remove_all(mods_dir / "start_cash");
    replace_in(mods_dir / "monthly_subsidy" / "mod.json", R"("version": "1.1.0")", R"("version": "1.2.0")");
    replace_in(mods_dir / "loan_counter" / "scripts" / "main.lua", "oa4.storage.draws + 1", "oa4.storage.draws + 2");
    const app::GameMods changed(mods_dir);
    auto loaded = app::GameSession::load(root / "SAV01", nullptr, {}, {}, &changed);
    const save::ModComparison c = loaded->mod_changes();
    REQUIRE(c.differences.size() == 3);
    CHECK(c.differences[0].id == "loan_counter");
    CHECK(c.differences[0].change == save::ModChange::package);
    CHECK(c.differences[1].id == "monthly_subsidy");
    CHECK(c.differences[1].change == save::ModChange::version);
    CHECK(c.differences[2].id == "start_cash");
    CHECK(c.differences[2].change == save::ModChange::missing);
    CHECK(loaded->mods()->active_ids() == std::vector<std::string>{"loan_counter", "monthly_subsidy"});
    REQUIRE(loaded->mods()->kept().size() == 1);
    CHECK(loaded->state().cash == kModCash);  // the game keeps its start cash; the rules no longer have the patch
    CHECK(loaded->rules_hash() != first.rules_hash);

    REQUIRE(loaded->save(root / "SAV02").ok());
    const save::Sidecar second = read_sidecar(root / "SAV02");
    REQUIRE(second.mods.size() == 3);
    CHECK(second.mods[1].version == "1.2.0");
    CHECK(second.mods[2] == first.mods[2]);  // written back unchanged
    CHECK(second.remake_only);

    // Installed again: the record is used as before.
    const app::GameMods none(root / "no-mods-here");
    auto again = app::GameSession::load(root / "SAV02", nullptr, {}, {}, &none);
    CHECK(again->mod_changes().differences.size() == 3);
    CHECK(again->mods()->active_ids().empty());
    REQUIRE(again->save(root / "SAV03").ok());
    CHECK(read_sidecar(root / "SAV03").mods == second.mods);
}

TEST_CASE("mod saves: a version-1 sidecar loads and is written as version 2", "[app][mods][saves][compat]") {
    const fs::path root = temp_dir("v1");
    const fs::path map = write_map(root);
    auto s = app::GameSession::new_game(map, 1, nullptr);
    REQUIRE(s->save(root / "SAV01").ok());
    write_text(root / "SAV01" / "OPENA4.JSON", R"({
  "format": "openA4-save",
  "version": 1,
  "release": "0.6.0",
  "vanilla": false,
  "options": { "no_tax": true },
  "mods": [],
  "rng": { "state": 4711, "actions": 2 }
})");
    const app::GameMods mods(write_mods(root));
    auto loaded = app::GameSession::load(root / "SAV01", nullptr, {}, {}, &mods);
    CHECK(loaded->rules().tweak.no_tax);
    CHECK(loaded->mod_changes().empty());
    CHECK(loaded->mod_changes().not_in_save.size() == 3);
    CHECK(loaded->mods()->active_ids().empty());  // game content is fixed per game: no mods join an old game
    CHECK(loaded->state().cash == s->state().cash);
    REQUIRE(loaded->save(root / "SAV02").ok());
    const save::Sidecar v2 = read_sidecar(root / "SAV02");
    CHECK(v2.read_version == 2);
    CHECK(v2.mods.empty());
    CHECK(save::options_from_json(v2.options).tweak.no_tax);
}

namespace {

struct RunResult {
    std::vector<std::uint8_t> av;
    std::vector<save::SidecarMod> records;
    std::size_t pending_at_save = 0;
};

// New game on the economy core with the mods, played from 1 April to 2 July 5:00. On 3 May 10:00 a loan is taken
// between two ticks (its hook event waits for the next flush) and the game is saved; with `reload` the game then
// continues from the saved text (sidecar + state) in a fresh simulation with fresh Lua states.
RunResult play(const app::GameMods& mods, bool reload) {
    sim::test::CountingWorld world;
    world.row_value = 7812;
    sim::GameState start;
    start.land_sum = 128 * 7812;
    sim::Events events;
    sim::RuleOptions rules;
    rules.tweak.bank_always_open = true;
    sim::economy::start_new_game(start, world, events, {});
    constexpr std::uint64_t kSeed = 0x1234'5678'0000'0001ULL;

    std::unique_ptr<app::SessionMods> sm = app::SessionMods::for_new_game(mods);
    auto sim = std::make_unique<sim::Simulation>(start, world, sim::Rng{}, rules);
    sim->set_hooks(sm->start_scripts({.net = nullptr, .city = nullptr, .options = &sim->rules(), .rules = nullptr}));
    REQUIRE(sim->hooks() != nullptr);
    sm->game_init(sim->state(), kSeed);
    const auto until = [&sim](std::uint16_t month, std::uint16_t day, std::uint16_t hour) {
        while (!(sim->state().month == month && sim->state().day == day && sim->state().hour == hour)) {
            REQUIRE(sim->tick() == sim::Outcome::running);
        }
    };
    until(5, 3, 10);
    REQUIRE(sim->execute_now(sim::cmd::LoanTake{.amount = 10'000, .term = 1}).ok());
    save::Sidecar sc;
    sm->write(sc, sim->state());
    RunResult out;
    out.pending_at_save = sc.pending_events.size();
    if (reload) {
        const save::Sidecar parsed = save::Sidecar::from_json_text(sc.to_json_text());
        const sim::GameState state = sim->state();
        const sim::Rng rng = sim->rng();
        sim.reset();
        sm.reset();
        sm = app::SessionMods::for_load(mods, &parsed);
        CHECK(sm->comparison().empty());
        sim = std::make_unique<sim::Simulation>(state, world, rng, rules);
        sim->set_hooks(
            sm->start_scripts({.net = nullptr, .city = nullptr, .options = &sim->rules(), .rules = nullptr}));
        sm->game_load(sim->state(), &parsed, kSeed);
    }
    until(7, 2, 5);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state = sim->state();
    out.av = save::encode_av(av, save::AvWriteMode::canonical);
    save::Sidecar end;
    sm->write(end, sim->state());
    out.records = end.mods;
    return out;
}

}  // namespace

TEST_CASE("mod saves: save and load in the middle of a run give the same result as an uninterrupted run",
          "[app][mods][saves][determinism]") {
    const fs::path root = temp_dir("determinism");
    const app::GameMods mods(write_mods(root));
    const RunResult straight = play(mods, false);
    const RunResult reloaded = play(mods, true);
    CHECK(straight.pending_at_save == 1);  // economy.loan_taken of the loan between two ticks
    REQUIRE(straight.records.size() == 3);
    CHECK(straight.records[0].storage.find(R"("s:loans":1)") != std::string::npos);
    CHECK(straight.records[1].storage == R"({"s:paid":300000,"s:payments":3})");
    CHECK(reloaded.records == straight.records);
    CHECK(reloaded.av == straight.av);
}

TEST_CASE("remake extras: a game marked with \"remake_extras\" stays remake-only through load and save",
          "[app][saves][build_over]") {
    const fs::path root = temp_dir("remake-extras");
    const fs::path map = write_map(root);
    auto s = app::GameSession::new_game(map, 1, nullptr);
    REQUIRE(s->save(root / "SAV01").ok());
    const save::Sidecar plain = read_sidecar(root / "SAV01");
    CHECK(plain.vanilla);
    CHECK_FALSE(plain.remake_only);
    CHECK(plain.unknown.find("remake_extras") == nullptr);

    // As a game in which building_replace replaced a building writes it (transport.md 3.8.5g).
    const fs::path file = root / "SAV01" / std::string(save::kSidecarFileName);
    replace_in(file, "{", R"({"remake_extras": ["build_over"], )");
    auto loaded = app::GameSession::load(root / "SAV01", nullptr);
    REQUIRE(loaded->save(root / "SAV02").ok());
    const save::Sidecar marked = read_sidecar(root / "SAV02");
    CHECK(marked.remake_only);
    CHECK_FALSE(marked.vanilla);
    const save::Json* extras = marked.unknown.find("remake_extras");
    REQUIRE(extras != nullptr);
    REQUIRE(extras->items().size() == 1);
    CHECK(extras->items()[0].as_string() == "build_over");
    CHECK(app::read_slot_info(root / "SAV02").remake_only);
}
