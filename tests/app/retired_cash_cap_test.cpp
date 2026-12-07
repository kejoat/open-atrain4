// The retired switch tweak.higher_cash_cap (issue #213): an old save that has it on loads with 64-bit cash when its
// cash exceeds the original cap, otherwise without it; an old journal's set_rule of it is skipped. Synthetic data only.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/app/session.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/save/command_json.hpp"
#include "oa4/save/sidecar.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4/world/game_tables.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;

world::GameTables zero_tables() {
    world::GameTables t;
    for (const auto& r : sim::transport::kDsRanges) {
        t.transport.windows.push_back({r.begin, std::vector<std::uint8_t>(r.end - r.begin, 0)});
    }
    for (const auto& r : sim::city::kCityDsRanges) {
        t.city_windows.push_back({r.begin, std::vector<std::uint8_t>(r.end - r.begin, 0)});
    }
    return t;
}

// Saves a game with `cash` and an "options" object holding the retired key, as an older release wrote it.
fs::path old_save(const fs::path& root, const world::GameTables& tables, std::int64_t cash) {
    editor::Tables et;
    et.transport = sim::test::make_build_tables();
    auto doc = editor::Document::create_blank(et, 1, "OLDCITY");
    const fs::path map = root / "MAP01";
    REQUIRE(doc->save(map).ok());
    auto s = app::GameSession::new_game(map, 1, &tables);
    REQUIRE(s != nullptr);
    s->state().cash = cash;
    const fs::path folder = root / "SAV01";
    REQUIRE(s->save(folder).ok());
    const fs::path file = folder / std::string(save::kSidecarFileName);
    std::string text;
    {
        std::ifstream in(file, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    save::Sidecar sc = save::Sidecar::from_json_text(text);
    sc.options = save::Json::parse(R"({"tweak.higher_cash_cap": true})");
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << sc.to_json_text();
    return folder;
}

}  // namespace

TEST_CASE("old save with the retired cash cap and cash above the original cap loads with 64-bit cash",
          "[app][session][rules]") {
    const fs::path root = oa4::test::unique_root("oa4-retired-cap-over");
    fs::remove_all(root);
    const world::GameTables tables = zero_tables();
    const fs::path folder = old_save(root, tables, 2'100'000'000);
    auto loaded = app::GameSession::load(folder, &tables);
    CHECK(loaded->rules().tweak.cash_64bit);
    CHECK(loaded->state().limits.cash_max == sim::kCashMax64);
    CHECK(loaded->state().cash == 2'100'000'000);
}

TEST_CASE("old save with the retired cash cap and small cash loads normally", "[app][session][rules]") {
    const fs::path root = oa4::test::unique_root("oa4-retired-cap-small");
    fs::remove_all(root);
    const world::GameTables tables = zero_tables();
    const fs::path folder = old_save(root, tables, 1'000'000);
    auto loaded = app::GameSession::load(folder, &tables);
    CHECK_FALSE(loaded->rules().tweak.cash_64bit);
    CHECK(loaded->rules().vanilla());
}

TEST_CASE("old journal with set_rule of the retired cash cap replays without it", "[save][rules]") {
    const auto commands =
        save::parse_commands(R"([{"tick": 1, "cmd": "set_rule", "option": "tweak.higher_cash_cap", "value": 1},)"
                             R"( {"tick": 2, "cmd": "set_rule", "option": "tweak.no_tax", "value": 1}])");
    REQUIRE(commands.size() == 1);
    CHECK(commands[0].tick == 2);
    CHECK(sim::cmd::to_string(commands[0].command) == "set_rule option=tweak.no_tax value=1");
}

TEST_CASE("the retired cash cap is gone from the catalogue", "[sim][rules]") {
    CHECK(sim::find_option("tweak.higher_cash_cap") == nullptr);
}
