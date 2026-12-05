// The game with the unlimited catalogue (roadmap M9.16): a map beyond 511 stacks starts only with
// tweak.unlimited_catalogue (vanilla mode refuses it with a clear message), its save is remake-only (AV scenario word 0
// on disk, shown as used in the remake's slot list) and loads back with every stack. Synthetic data only.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/app/session.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/save/catalogue_ext.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4/world/game_tables.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using Catch::Matchers::ContainsSubstring;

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

// An editor map with `stacks` distinct cell stacks (the option on when more than 511).
fs::path write_big_map(const fs::path& dir, unsigned stacks) {
    editor::Tables tables;
    tables.transport = sim::test::make_build_tables();
    auto doc = editor::Document::create_blank(tables, 1, "BIGCITY");
    REQUIRE(doc->set_unlimited_catalogue(true).ok());
    for (int i = 0; editor::catalogue_usage(doc->map()).db_used < stacks; ++i) {
        editor::Stack s{};
        s.fill(sim::transport::kNoSprite);
        s[3] = static_cast<std::uint8_t>(i & 0x7F);  // no tower sprites
        s[4] = static_cast<std::uint8_t>(0x10 + (i >> 7));
        REQUIRE(
            doc->execute(editor::SetCellStack{.x = i % 128, .y = 2 + i / 128, .stack = editor::stack_to_hex(s)}).ok());
    }
    const fs::path folder = dir / "MAP01";
    REQUIRE(doc->save(folder).ok());
    return folder;
}

}  // namespace

TEST_CASE("session: a remake-only catalogue needs the option and round-trips", "[app][session][m916]") {
    const fs::path root = oa4::test::unique_root("oa4-unlimited-session");
    fs::remove_all(root);
    const fs::path map = write_big_map(root, 560);
    const world::GameTables tables = zero_tables();

    // Vanilla mode: refused with the option's name.
    try {
        (void)app::GameSession::new_game(map, 1, &tables);
        FAIL("the vanilla session started a remake-only map");
    } catch (const app::SessionError& e) {
        CHECK_THAT(std::string{e.what()}, ContainsSubstring("tweak.unlimited_catalogue"));
    }

    sim::RuleOptions rules;
    rules.tweak.unlimited_catalogue = true;
    auto s = app::GameSession::new_game(map, 1, &tables, rules);
    REQUIRE(s != nullptr);
    const world::MapData shown = s->map_data();
    CHECK(shown.cell_types() > 512);
    CHECK(shown.cell_type(50, 5) >= 1);
    for (int i = 0; i < 312; ++i) {
        REQUIRE(s->tick() == sim::Outcome::running);
    }
    REQUIRE(s->save(root / "SAV01").ok());
    const world::MapData saved = s->map_data();

    std::ifstream av(root / "SAV01" / "AV.DAT", std::ios::binary);
    std::array<char, 2> head{};
    av.read(head.data(), 2);
    CHECK(head[0] == 0);  // the original lists the slot as empty
    CHECK(head[1] == 0);
    const app::SlotInfo info = app::read_slot_info(root / "SAV01");
    CHECK(info.used);
    CHECK(info.scenario == 1);
    CHECK(info.remake_only);
    REQUIRE(save::catalogue_extension(root / "SAV01").has_value());

    // The save carries its options, so it loads without the caller switching the option on.
    auto loaded = app::GameSession::load(root / "SAV01", &tables);
    CHECK(loaded->scenario() == 1);
    const world::MapData again = loaded->map_data();
    CHECK(again.cell_types() == saved.cell_types());
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 128; ++x) {
            REQUIRE(again.sprites_at(x, y, false) == saved.sprites_at(x, y, false));
        }
    }
}
