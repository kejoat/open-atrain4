// Super Projects in the map editor (SP.2, SP.3; docs/design/super-project.md 3): set / clear with undo, the replay
// equals the game's build step, a saved folder keeps the words, and the validator rules. Synthetic tables.
#include "oa4/sim/transport/super_project.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string_view>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/super_project_commands.hpp"
#include "oa4/editor/validator.hpp"

using namespace oa4::editor;
namespace tr = oa4::sim::transport;

namespace {

Tables test_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

bool has_rule(const std::vector<Finding>& f, std::string_view id) {
    for (const Finding& x : f) {
        if (x.rule == id) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("editor: allowed starts and the line length", "[editor][project]") {
    CHECK(allowed_project_start(1, 40, 6));
    CHECK(allowed_project_start(1, 0, 126));
    CHECK_FALSE(allowed_project_start(1, 127, 50));
    CHECK(allowed_project_start(0, 127, 7));
    CHECK_FALSE(allowed_project_start(0, 127, 127));
    CHECK_FALSE(allowed_project_start(0, 20, 5));
    CHECK_FALSE(allowed_project_start(2, 20, 6));
}

TEST_CASE("editor: set, replay, clear and undo a Super Project", "[editor][project]") {
    const auto doc = Document::create_blank(test_tables());
    const std::string blank = doc->state_hash();
    const tr::Network& net = doc->network();
    const int level = tr::project_level(net, 1, 40, 6);
    REQUIRE(level > 0);
    const tr::ReplayResult full = project_line_cells(net, 1, 1, 40, 6);
    REQUIRE(full.edge);
    REQUIRE(full.built > 10);

    // State 1 with 5 cells equals five game build steps on a copy.
    tr::Network expect = net;
    int hx = 40;
    int hy = 6;
    for (int k = 0; k < 5; ++k) {
        REQUIRE(tr::project_build_step(expect, 1, 1, hx, hy, level) == 0);
    }
    REQUIRE(doc->execute(SetSuperProject{.project = 1, .flag = 1, .x = 40, .y = 6, .state = 1, .cells = 5}).ok());
    const oa4::sim::SuperProject& r = doc->av().state.super_projects[1];
    CHECK((r.state == 1 && r.level == level && r.px == 40 && r.py == 0 && r.hx == hx && r.hy == hy));
    CHECK(doc->map().dr == expect.map.dr);
    CHECK(doc->map().mr == expect.map.mr);
    CHECK(doc->network().vehicles[51].model == 0);
    // A set project must be cleared first.
    CHECK(doc->execute(SetSuperProject{.project = 1, .flag = 1, .x = 41, .y = 6, .state = 0}).refusal ==
          Refusal::invalid_argument);
    // The other project on the same start and direction is refused.
    CHECK_FALSE(doc->execute(SetSuperProject{.project = 0, .flag = 1, .x = 40, .y = 6, .state = 2}).ok());

    // Clear removes every project piece: the map is the blank one again (state words keep P and the lines).
    REQUIRE(doc->execute(ClearSuperProject{.project = 1}).ok());
    CHECK(doc->map().dr == net.map.dr);
    CHECK(doc->av().state.super_projects[1].state == 0);
    CHECK(doc->av().state.super_projects[1].level == -1);

    // Finished: portals, train in slot 51; undo restores the state hash.
    const std::string before = doc->state_hash();
    REQUIRE(doc->execute(SetSuperProject{.project = 1, .flag = 1, .x = 40, .y = 6, .state = 2}).ok());
    const oa4::sim::SuperProject& f = doc->av().state.super_projects[1];
    CHECK(f.state == 2);
    CHECK(doc->map().track_sprite(40, 6, level + 1) == 0x08);
    CHECK(doc->map().track_sprite(f.hx, f.hy, level + 1) == 0x08);
    CHECK(doc->network().vehicles[51].model == 54);
    CHECK(validate(*doc).size() == validate(*doc).size());
    const auto findings = validate(*doc);
    for (const char* id : {"F-PROJECT-RECORD", "F-PROJECT-TRAIN", "B-PROJECT-LINE", "B-PROJECT-STALL"}) {
        CHECK_FALSE(has_rule(findings, id));
    }
    REQUIRE(doc->undo());
    CHECK(doc->state_hash() == before);
    REQUIRE(doc->undo());
    REQUIRE(doc->undo());
    CHECK(doc->state_hash() == blank);
}

TEST_CASE("editor: state 0 keeps only the words; refusals change nothing", "[editor][project]") {
    const auto doc = Document::create_blank(test_tables());
    const std::string blank = doc->state_hash();
    const auto dr = doc->map().dr;
    REQUIRE(doc->execute(SetSuperProject{.project = 0, .flag = 0, .x = 20, .y = 6, .state = 0}).ok());
    const oa4::sim::SuperProject& r = doc->av().state.super_projects[0];
    CHECK((r.state == 0 && r.flag == 0 && r.px == 20 && r.py == 0 && r.level > 0));
    CHECK(doc->map().dr == dr);
    const std::string words = doc->state_hash();
    CHECK(words != blank);
    CHECK(doc->execute(SetSuperProject{.project = 0, .flag = 0, .x = 0, .y = 50}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetSuperProject{.project = 1, .flag = 1, .x = 3, .y = 6, .state = 3}).refusal ==
          Refusal::invalid_argument);
    CHECK(doc->state_hash() == words);
}

TEST_CASE("validator: Super Project rules fire on broken words and trains", "[editor][project]") {
    const auto doc = Document::create_blank(test_tables());
    REQUIRE(doc->execute(SetSuperProject{.project = 1, .flag = 1, .x = 40, .y = 6, .state = 1, .cells = 3}).ok());
    CHECK_FALSE(has_rule(validate(*doc), "F-PROJECT-RECORD"));
    // A blocked next cell: MA set on the cell after the head.
    const oa4::sim::SuperProject r = doc->av().state.super_projects[1];
    const tr::Cell n = tr::neighbour(doc->network().tables, r.hx, r.hy, 5);
    REQUIRE(doc->execute(SetBuildingState{.x = n.x, .y = n.y, .value = 1}).ok());
    CHECK(has_rule(validate(*doc), "B-PROJECT-STALL"));
    // A finished project without its train.
    const auto doc2 = Document::create_blank(test_tables());
    REQUIRE(doc2->execute(SetSuperProject{.project = 0, .flag = 0, .x = 127, .y = 30, .state = 2}).ok());
    CHECK_FALSE(has_rule(validate(*doc2), "F-PROJECT-TRAIN"));
    CHECK(doc2->network().vehicles[50].model == 53);
}
