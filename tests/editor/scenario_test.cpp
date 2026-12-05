// Scenario settings (roadmap M9.9) and the E7 catalogue-counter repair on save. Synthetic data only.
#include "oa4/editor/scenario.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../sim/build_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/save/save_set.hpp"

using namespace oa4::editor;
namespace fs = std::filesystem;
using oa4::save::SaveFile;

namespace {

Tables test_tables() {
    Tables t;
    t.transport = oa4::sim::test::make_build_tables();
    return t;
}

fs::path temp_dir(const std::string& name) {
    const fs::path dir = oa4::test::unique_root("oa4-scenario-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::vector<std::uint8_t> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    const std::string t = s.str();
    return {t.begin(), t.end()};
}

void write_file(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::unique_ptr<Document> reopen(const fs::path& dir) {
    oa4::save::IoReport report;
    auto doc = Document::open(dir, test_tables(), report);
    REQUIRE(doc != nullptr);
    return doc;
}

std::size_t count(const std::vector<Finding>& v, std::string_view id) {
    return static_cast<std::size_t>(std::ranges::count(v, id, &Finding::rule));
}

}  // namespace

TEST_CASE("scenario: every setting round-trips through AV", "[editor][scenario]") {
    const fs::path dir = temp_dir("roundtrip");
    auto doc = Document::create_blank(test_tables(), 1, "ROUNDTRIP");
    const std::uint16_t window0_x = doc->av().word(0x003E);
    REQUIRE(doc->execute(SetMapName{.name = "SEE STADT 1234567"}).refusal == Refusal::invalid_argument);  // 17 chars
    REQUIRE(doc->execute(SetMapName{.name = "SEESTADT"}).ok());
    REQUIRE(doc->execute(SetScenarioProfile{.slot = 5}).ok());
    REQUIRE(doc->execute(SetStartCamera{.window = 1, .x = 40, .y = 90, .zoom = 2, .level = 7}).ok());
    REQUIRE(doc->execute(SetLoan{.slot = 2, .amount = 3'000'000, .rate = 85, .year = 4, .month = 2, .day = 28}).ok());
    REQUIRE(doc->execute(SetLoan{.slot = 0, .amount = 1'000'000, .rate = 90, .year = 3, .month = 12, .day = 1}).ok());
    REQUIRE(doc->execute(SetStammkapital{.amount = 25'000'000}).ok());
    REQUIRE(doc->execute(SetEconomyIndex{.value = 140}).ok());
    REQUIRE(doc->save(dir / "MAP05").ok());

    const auto again = reopen(dir / "MAP05");
    const auto& av = again->av();
    CHECK(av.name() == "SEESTADT");
    CHECK(av.scenario() == 5);
    CHECK(av.word(0x0040) == 40);                        // x of window 1
    CHECK(av.word(0x0044) == 90);                        // y of window 1
    CHECK(av.word(0x0056) == 2);                         // zoom of window 1
    CHECK(av.word(0x005E) == 7);                         // deepest level of window 1
    CHECK(av.word(0x003E) == window0_x);                 // window 0 untouched
    CHECK(av.state.loan_slots[2].amount == 12'000'000);  // stored x 4
    CHECK(av.state.loan_slots[2].due == oa4::sim::pack_date(4, 2, 28));
    CHECK(av.state.loan_slots[2].rate == 85);
    CHECK(av.state.loan_slots[0].amount == 4'000'000);
    CHECK(av.state.loans == 16'000'000);  // sum of the slots
    CHECK(av.state.stammkapital == 100'000'000);
    CHECK(av.state.economy_index == 140);
    CHECK(again->state_hash() == doc->state_hash());

    // Emptying a slot clears amount, rate and date and the sum follows.
    REQUIRE(again->execute(SetLoan{.slot = 2, .amount = 0, .rate = 50, .year = 9, .month = 9, .day = 9}).ok());
    CHECK(again->av().state.loan_slots[2].due == 0);
    CHECK(again->av().state.loans == 4'000'000);
    // One undo step per command, byte-exact.
    REQUIRE(again->undo());
    CHECK(again->av().state.loans == 16'000'000);
}

TEST_CASE("scenario: out-of-range values are refused with the values in the message", "[editor][scenario]") {
    auto doc = Document::create_blank(test_tables(), 1);
    const std::string before = doc->state_hash();
    CHECK(doc->execute(SetScenarioProfile{.slot = 0}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetScenarioProfile{.slot = 11}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetStartCamera{.window = 2}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetStartCamera{.window = 0, .x = 128}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetStartCamera{.window = 0, .x = 1, .y = 1, .zoom = 3}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetLoan{.slot = 5, .amount = 1}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetLoan{.slot = 0, .amount = 100'000'001}).refusal == Refusal::invalid_argument);
    const Result bad_date = doc->execute(SetLoan{.slot = 0, .amount = 5, .rate = 1, .year = 3, .month = 2, .day = 30});
    CHECK(bad_date.refusal == Refusal::invalid_argument);
    CHECK(bad_date.message.find("3-2-30") != std::string::npos);
    CHECK(doc->execute(SetStammkapital{.amount = -1}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetEconomyIndex{.value = 4}).refusal == Refusal::invalid_argument);
    CHECK(doc->execute(SetEconomyIndex{.value = 221}).refusal == Refusal::invalid_argument);
    CHECK(doc->state_hash() == before);
}

TEST_CASE("scenario: commands replay from JSON", "[editor][scenario]") {
    const std::vector<Command> commands{SetScenarioProfile{.slot = 4}, SetStartCamera{.window = 1, .x = 5, .y = 6},
                                        SetLoan{.slot = 1, .amount = 7, .rate = 8, .year = 9, .month = 10, .day = 11},
                                        SetStammkapital{.amount = 12}, SetEconomyIndex{.value = 13}};
    for (const Command& c : commands) {
        std::string error;
        const auto back = from_json(to_json(c), error);
        REQUIRE(back.has_value());
        CHECK(to_string(*back) == to_string(c));
    }
}

TEST_CASE("scenario: the profile lists its effects", "[editor][scenario]") {
    using oa4::save::scenario_profile;
    const auto p1 = scenario_profile(1);
    CHECK(p1.outside_holder == 0);
    CHECK(p1.a4_shares == 6000);
    CHECK(p1.volume_divisor == 5);
    CHECK_FALSE(p1.news_10_34_off);
    const auto p5 = scenario_profile(5);
    CHECK(p5.outside_holder == 4000);
    CHECK(p5.volume_divisor == 7);
    CHECK(p5.news_10_34_off);
    CHECK(scenario_profile(4).volume_divisor == 3);
    CHECK(scenario_profile(3).volume_divisor == 2);
    CHECK(oa4::save::describe_profile(p5).size() == 4);
    CHECK_THROWS(scenario_profile(0));
    CHECK_THROWS(scenario_profile(11));
}

TEST_CASE("scenario: remake-only options carry the DOSBox marker and round-trip", "[editor][scenario]") {
    const fs::path dir = temp_dir("options");
    auto doc = Document::create_blank(test_tables(), 2);
    ScenarioOptions o;
    o.start_cash = 5'000'000;
    o.start_date = std::array<unsigned, 3>{3, 1, 1};
    o.description_de = "Eine Stadt";
    o.description_en = "A city";
    doc->set_map_info(scenario_options_to_json(doc->map_info(), o));
    const auto* r = doc->map_info().find("remake_only");
    REQUIRE(r != nullptr);
    REQUIRE(r->find("dosbox_ignores") != nullptr);
    CHECK(r->find("dosbox_ignores")->kind() == oa4::save::Json::Kind::boolean);
    REQUIRE(doc->map_info().find("description")->find("dosbox_ignores") != nullptr);
    CHECK(count_severity(validate(*doc), Severity::info) >= 1);
    REQUIRE(doc->save(dir / "MAP02").ok());

    const auto again = reopen(dir / "MAP02");
    CHECK(scenario_options_from_json(again->map_info()) == o);
    // Clearing the options removes both keys and leaves the others.
    const auto cleared = scenario_options_to_json(again->map_info(), {});
    CHECK(cleared.find("remake_only") == nullptr);
    CHECK(cleared.find("description") == nullptr);

    std::vector<std::string> problems;
    oa4::save::Json bad = oa4::save::Json::parse(R"({"remake_only":{"start_cash":-5,"start_date":{"year":1}}})");
    CHECK(scenario_options_from_json(bad, &problems).empty());
    CHECK(problems.size() == 2);
    ScenarioOptions invalid;
    invalid.start_date = std::array<unsigned, 3>{1, 2, 30};
    CHECK(check_scenario_options(invalid).has_value());
    CHECK_FALSE(check_scenario_options(o).has_value());
}

TEST_CASE("scenario: new game equals saves.md 11 and honours the remake-only options", "[editor][scenario]") {
    auto doc = Document::create_blank(test_tables(), 3);
    REQUIRE(doc->execute(SetStammkapital{.amount = 10'000'000}).ok());
    REQUIRE(doc->execute(SetLoan{.slot = 0, .amount = 2'000'000, .rate = 80, .year = 5, .month = 6, .day = 7}).ok());
    ScenarioOptions o;
    o.start_cash = 7'000'000;
    o.start_date = std::array<unsigned, 3>{12, 9, 15};
    doc->set_map_info(scenario_options_to_json(doc->map_info(), o));

    // Vanilla (and DOSBox): 12.5 million units, 1 April year 1; money values divided by 4 again, the profile applied.
    const auto vanilla = new_game(*doc, false);
    CHECK(vanilla.av.state.cash == 12'500'000);
    CHECK((vanilla.av.state.year == 1 && vanilla.av.state.month == 4 && vanilla.av.state.day == 1));
    CHECK(vanilla.av.state.stammkapital == 10'000'000);
    CHECK(vanilla.av.state.loan_slots[0].amount == 2'000'000);
    CHECK(vanilla.av.state.loans == 2'000'000);
    CHECK(vanilla.av.scenario() == 3);
    CHECK(vanilla.av.word(oa4::save::av::outside_holder) == 3000);
    CHECK(vanilla.av.state.shares_held[0] == 5000);
    // The same call is deterministic and leaves the document alone.
    const std::string hash = doc->state_hash();
    CHECK(new_game(*doc, false).av.raw == vanilla.av.raw);
    CHECK(doc->state_hash() == hash);

    // Remake-only: cash and date as set, everything else as in vanilla.
    const auto remake = new_game(*doc, true);
    CHECK(remake.av.state.cash == 7'000'000);
    CHECK((remake.av.state.year == 12 && remake.av.state.month == 9 && remake.av.state.day == 15));
    CHECK(remake.av.state.stammkapital == 10'000'000);
    CHECK(remake.av.word(oa4::save::av::outside_holder) == 3000);

    // An invalid date is an error, not a silent fallback.
    ScenarioOptions bad;
    bad.start_date = std::array<unsigned, 3>{1, 13, 1};
    doc->set_map_info(scenario_options_to_json(doc->map_info(), bad));
    CHECK_THROWS_AS(new_game(*doc, true), EditorError);
    CHECK_NOTHROW(new_game(*doc, false));
}

TEST_CASE("E7: DC counters stay while correct, are repaired on save when edited, and are reported", "[editor][e7]") {
    const fs::path dir = temp_dir("e7");
    {
        auto blank = Document::create_blank(test_tables(), 4, "E7");
        REQUIRE(blank->save(dir).ok());
    }
    // A count for a row nobody uses, as in Goteborg, Como and Vancouver.
    auto dc = read_file(dir / "DC.DAT");
    dc[2 * 9] = 4;
    write_file(dir / "DC.DAT", dc);
    fs::remove(dir / "OPENA4.JSON");  // opens like an original map

    // Unchanged: saved elsewhere it is byte-identical, the mismatch is only info.
    {
        const auto doc = reopen(dir);
        CHECK(doc->dc_repairs().empty());
        const auto findings = validate(*doc);
        REQUIRE(count_severity(findings, Severity::error) == 0);
        CHECK(count(findings, "F-DC-MISMATCH") == 1);
        const fs::path same = dir.parent_path() / "e7-same";
        fs::remove_all(same);
        REQUIRE(doc->save(same).ok());
        CHECK(read_file(same / "DC.DAT") == dc);
        CHECK(doc->dc_repairs().empty());
    }
    // Edited: the validator warns, save repairs and reports, the next save has nothing left to repair.
    {
        auto doc = reopen(dir);
        REQUIRE(doc->execute(SetEconomyIndex{.value = 120}).ok());
        const auto findings = validate(*doc);
        REQUIRE(count(findings, "F-DC-MISMATCH") == 1);
        CHECK(findings[0].severity == Severity::warning);
        const fs::path out = dir.parent_path() / "e7-edited";
        fs::remove_all(out);
        REQUIRE(doc->save(out).ok());
        REQUIRE(doc->dc_repairs().size() == 1);
        CHECK(doc->dc_repairs()[0].index == 9);
        CHECK(doc->dc_repairs()[0].stored == 4);
        CHECK(doc->dc_repairs()[0].recount == 0);
        CHECK(read_file(out / "DC.DAT")[2 * 9] == 0);
        CHECK(count(validate(*doc), "F-DC-MISMATCH") == 0);
        REQUIRE(doc->save(out / "again").ok());
        CHECK(doc->dc_repairs().empty());
        // A counter that is correct is never touched.
        const auto saved = reopen(out);
        CHECK(saved->map().dc == doc->map().dc);
    }
}
