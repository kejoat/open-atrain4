// Office towers and the MA byte (src/editor/tower, roadmap M9.6): placing, the state bits, the subsidiary link, the
// refusals, undo per edit and the validator rules 4.4 after random edits. Synthetic data only.
#include "oa4/editor/tower.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/sim/city/buildings.hpp"

using namespace oa4::editor;
namespace tr = oa4::sim::transport;

namespace {

Tables test_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

std::uint8_t ma_at(const Document& d, int x, int y) {
    return d.map().ma[tr::MapLayers::index(x, y)];
}

std::string problems(const Document& d) {
    std::string out;
    for (const std::string& p : tower_problems(d.map(), d.city().state.subs)) {
        out += p + "; ";
    }
    for (const std::string& p : catalogue_problems(d.map())) {
        out += p + "; ";
    }
    for (const Finding& f : validate(d)) {
        if (f.severity == Severity::error || f.rule.find("TOWER") != std::string::npos ||
            f.rule.find("B-MA") != std::string::npos) {
            out += std::string(f.rule) + ": " + f.message + "; ";
        }
    }
    return out;
}

std::uint32_t subs_total(const Document& d) {
    return d.city().state.subs.total();
}

}  // namespace

TEST_CASE("towers: the MA byte layout", "[editor][tower]") {
    CHECK(tower_ma({.built = 1, .target = 3, .growing = true, .protect = true}) == 0xB9);
    const TowerState s = tower_state(0xA2);
    CHECK(s == TowerState{.built = 2, .target = 2, .growing = true, .protect = false});
    for (unsigned ma = 0; ma < 256; ++ma) {
        CHECK(tower_ma(tower_state(static_cast<std::uint8_t>(ma))) == ma);
    }
    CHECK(tower_category(0x96) == 12);
    CHECK(tower_category(0x98) == 18);
    CHECK(tower_category(0x9D) == 19);
    CHECK(tower_category(0xA2) == 20);
    CHECK(tower_category(0xA7) == -1);
    CHECK(tower_category(0x01) == -1);
}

TEST_CASE("towers: place, change state and remove", "[editor][tower]") {
    auto doc = Document::create_blank(test_tables(), 1, "TOWER");
    REQUIRE(doc->execute(SetTower{.x = 5, .y = 7, .sprite = 0x98, .built = 1, .target = 4, .growing = 1}).ok());
    CHECK(ma_at(*doc, 5, 7) == 0xC1);
    CHECK(doc->map().cell_sprite(5, 7, 3) == 0x98);
    CHECK(subs_total(*doc) == 0);
    CHECK(problems(*doc).empty());

    // Protected: the subsidiary entry of category 18 appears and MA bit 3 is set.
    REQUIRE(doc->execute(SetTower{.x = 5, .y = 7, .sprite = 0x98, .built = 1, .target = 4, .growing = 0, .protect = 1})
                .ok());
    CHECK(ma_at(*doc, 5, 7) == 0x49);
    CHECK(subs_total(*doc) == 1);
    CHECK(doc->city().state.subs.count[18] == 1);
    CHECK(problems(*doc).empty());

    // Another sprite of another category moves the entry.
    REQUIRE(doc->execute(SetTower{.x = 5, .y = 7, .sprite = 0x9D, .built = 2, .target = 2, .growing = 0, .protect = 1})
                .ok());
    CHECK(doc->city().state.subs.count[18] == 0);
    CHECK(doc->city().state.subs.count[19] == 1);
    CHECK(subs_total(*doc) == 1);
    CHECK(problems(*doc).empty());

    // Unprotected again: the entry goes.
    REQUIRE(doc->execute(SetTower{.x = 5, .y = 7, .sprite = 0x9D, .built = 2, .target = 2}).ok());
    CHECK(subs_total(*doc) == 0);
    CHECK((ma_at(*doc, 5, 7) & 0x08) == 0);

    REQUIRE(doc->execute(SetTower{.x = 5, .y = 7, .sprite = 0x96, .protect = 1}).ok());
    CHECK(doc->city().state.subs.count[12] == 1);
    REQUIRE(doc->execute(RemoveTower{.x = 5, .y = 7}).ok());
    CHECK(ma_at(*doc, 5, 7) == 0);
    CHECK(subs_total(*doc) == 0);
    CHECK(doc->map().cell_sprite(5, 7, 3) == 0x01);  // protected: own land
    CHECK(problems(*doc).empty());

    REQUIRE(doc->execute(SetTower{.x = 6, .y = 7, .sprite = 0xA7}).ok());
    REQUIRE(doc->execute(RemoveTower{.x = 6, .y = 7}).ok());
    CHECK(doc->map().cell_sprite(6, 7, 3) == 0x00);
    CHECK(problems(*doc).empty());
}

TEST_CASE("towers: refusals change nothing", "[editor][tower]") {
    auto doc = Document::create_blank(test_tables(), 1, "REFUSE");
    REQUIRE(doc->execute(SetTower{.x = 2, .y = 2, .sprite = 0x98, .protect = 1}).ok());
    const std::string before = doc->state_hash();
    const auto refused = [&](const Command& c, Refusal why) {
        const Result r = doc->execute(c);
        INFO(r.message);
        CHECK(r.refusal == why);
        CHECK(doc->state_hash() == before);
    };
    refused(SetTower{.x = 200, .y = 2}, Refusal::invalid_argument);
    refused(SetTower{.x = 3, .y = 3, .sprite = 0x95}, Refusal::invalid_argument);
    refused(SetTower{.x = 3, .y = 3, .sprite = 0xA8}, Refusal::invalid_argument);
    refused(SetTower{.x = 3, .y = 3, .sprite = 0xA2}, Refusal::invalid_argument);  // building tool
    refused(SetTower{.x = 3, .y = 3, .built = 8, .target = 8}, Refusal::invalid_argument);
    refused(SetTower{.x = 3, .y = 3, .built = 3, .target = 2}, Refusal::invalid_argument);
    refused(SetTower{.x = 3, .y = 3, .growing = 2}, Refusal::invalid_argument);
    refused(SetTower{.x = 3, .y = 3, .sprite = 0xA7, .protect = 1}, Refusal::invalid_argument);  // no category
    refused(RemoveTower{.x = 3, .y = 3}, Refusal::invalid_argument);                             // no tower
    refused(RemoveTower{.x = 300, .y = 3}, Refusal::invalid_argument);

    // A sprite above the tower's level, the roof above level 15, a track on the cell.
    REQUIRE(doc->execute(SetCellSprite{.x = 4, .y = 4, .level = 4, .sprite = 0x01}).ok());
    const std::string before_block = doc->state_hash();
    CHECK(doc->execute(SetTower{.x = 4, .y = 4}).refusal == Refusal::occupied);
    CHECK(doc->state_hash() == before_block);
    REQUIRE(doc->execute(SetCellSprite{.x = 4, .y = 4, .level = 4, .sprite = 0xFF}).ok());
    REQUIRE(doc->execute(SetCellSprite{.x = 4, .y = 4, .level = 10, .sprite = 0x01}).ok());
    CHECK(doc->execute(SetTower{.x = 4, .y = 4, .built = 7, .target = 7}).refusal == Refusal::occupied);
}

TEST_CASE("towers: every edit is one undo step", "[editor][tower]") {
    auto doc = Document::create_blank(test_tables(), 1, "UNDO");
    std::vector<std::string> hashes{doc->state_hash()};
    const std::vector<Command> edits{
        SetTower{.x = 10, .y = 10, .sprite = 0x98, .built = 0, .target = 5, .protect = 1},
        SetTower{.x = 11, .y = 10, .sprite = 0x9D, .built = 2, .target = 2, .growing = 0},
        SetTower{.x = 10, .y = 10, .sprite = 0x98, .built = 3, .target = 5, .protect = 1},
        RemoveTower{.x = 11, .y = 10},
        SetTower{.x = 10, .y = 10, .sprite = 0x99, .built = 3, .target = 5},
        RemoveTower{.x = 10, .y = 10},
    };
    for (const Command& c : edits) {
        REQUIRE(doc->execute(c).ok());
        hashes.push_back(doc->state_hash());
        CHECK(problems(*doc).empty());
    }
    for (std::size_t i = edits.size(); i > 0; --i) {
        REQUIRE(doc->undo());
        CHECK(doc->state_hash() == hashes[i - 1]);
        CHECK(problems(*doc).empty());
    }
    CHECK_FALSE(doc->undo());
    for (std::size_t i = 0; i < edits.size(); ++i) {
        REQUIRE(doc->redo());
        CHECK(doc->state_hash() == hashes[i + 1]);
    }
}

TEST_CASE("towers: the validator rules 4.4 stay green after random edits", "[editor][tower][validator]") {
    auto doc = Document::create_blank(test_tables(), 1, "RANDOM");
    std::uint32_t seed = 12345;
    const auto next = [&seed](std::uint32_t n) {
        seed = seed * 1664525U + 1013904223U;
        return (seed >> 8U) % n;
    };
    static constexpr std::uint8_t kSprites[]{0x96, 0x97, 0x98, 0x9A, 0x9C, 0x9D, 0xA1, 0xA7};
    std::size_t placed = 0;
    for (int i = 0; i < 300; ++i) {
        const int x = 20 + static_cast<int>(next(5));
        const int y = 20 + static_cast<int>(next(5));
        if (next(4) == 0) {
            doc->execute(RemoveTower{.x = x, .y = y});
        } else {
            const int built = static_cast<int>(next(8));
            const Result r =
                doc->execute(SetTower{.x = x,
                                      .y = y,
                                      .sprite = kSprites[next(8)],
                                      .built = built,
                                      .target = built + static_cast<int>(next(8 - static_cast<unsigned>(built))),
                                      .growing = static_cast<int>(next(2)),
                                      .protect = static_cast<int>(next(2))});
            placed += r.ok() ? 1U : 0U;
        }
        const std::string p = problems(*doc);
        INFO("edit " << i << ": " << p);
        REQUIRE(p.empty());
    }
    CHECK(placed > 100);
}

TEST_CASE("towers: a full subsidiary table refuses a protected tower", "[editor][tower]") {
    auto doc = Document::create_blank(test_tables(), 1, "FULLSUBS");
    for (int i = 0; i < 512; ++i) {
        REQUIRE(doc->execute(AddSubsidiary{.category = 5, .x = 40 + i % 60, .y = 60 + i / 60}).ok());
    }
    const std::string before = doc->state_hash();
    const Result r = doc->execute(SetTower{.x = 1, .y = 1, .protect = 1});
    CHECK(r.refusal == Refusal::table_full);
    CHECK(doc->state_hash() == before);
    CHECK(doc->execute(SetTower{.x = 1, .y = 1}).ok());  // unprotected needs no entry
}

TEST_CASE("towers: commands survive the journal", "[editor][tower]") {
    const Command c = SetTower{.x = 1, .y = 2, .sprite = 0x99, .built = 1, .target = 2, .growing = 0, .protect = 1};
    std::string error;
    const auto back = from_json(to_json(c), error);
    REQUIRE(back.has_value());
    CHECK(to_string(*back) == to_string(c));
    CHECK(to_string(c) == "set_tower x=1 y=2 sprite=153 built=1 target=2 growing=0 protect=1");
    const auto removed = from_json(to_json(RemoveTower{.x = 3, .y = 4}), error);
    REQUIRE(removed.has_value());
    CHECK(name(*removed) == "remove_tower");
}

TEST_CASE("towers: landmarks keep the game's fixed height, other towers the tier's range (#69)", "[editor][tower]") {
    auto doc = Document::create_blank(test_tables(), 1, "LANDMARK");
    const oa4::sim::city::City& city = doc->city();
    for (const Strictness s : {Strictness::game_rules, Strictness::format_only}) {
        // Synthetic tables have no storeys words: the heights of every shipped map (5 and 3 storeys).
        const TowerStoreys tower = tower_storeys(city, 0x96, s);
        CHECK(tower.fixed);
        CHECK(tower.min == 5);
        CHECK(tower.max == 5);
        const TowerStoreys monument = tower_storeys(city, 0x97, s);
        CHECK(monument.max == 3);
        const SetTower t = clamp_tower(city, SetTower{.x = 5, .y = 7, .sprite = 0x97, .built = 0, .target = 7}, s);
        CHECK(t.built == 2);
        CHECK(t.target == 2);
    }
    const TowerStoreys office = tower_storeys(city, 0x98, Strictness::format_only);
    CHECK_FALSE(office.fixed);
    CHECK(office.max == 8);
    const SetTower o = clamp_tower(city, SetTower{.sprite = 0x98, .built = 6, .target = 3}, Strictness::game_rules);
    CHECK(o.built <= o.target);
    REQUIRE(
        doc->execute(clamp_tower(city, SetTower{.x = 5, .y = 7, .sprite = 0x96, .target = 7}, Strictness::game_rules))
            .ok());
    CHECK((ma_at(*doc, 5, 7) & 0x77) == 0x44);  // built = target = 4
}
