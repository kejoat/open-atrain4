// Security review M8.13: a sidecar (OPENA4.JSON) from a foreign save is untrusted input; its lists are bounded and
// its parser stays linear. Synthetic data only.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>

#include "../test_tmp.hpp"
#include "oa4/save/json.hpp"
#include "oa4/save/save_set.hpp"
#include "oa4/save/sidecar.hpp"

using namespace oa4;
using Catch::Matchers::ContainsSubstring;
using save::Json;
using save::Sidecar;

namespace {

bool any_problem(const Sidecar& s, std::string_view text) {
    return std::ranges::any_of(s.problems, [text](const std::string& p) { return p.find(text) != std::string::npos; });
}

}  // namespace

TEST_CASE("sidecar: mod records, pending events and unknown keys are bounded", "[save][sidecar][security]") {
    std::string text = R"({"version": 2, "mods": [)";
    for (int i = 0; i < 300; ++i) {
        text += std::format(R"({{"id": "m{}", "version": "1.0.0", "x-{}": 1}},)", i, i);
    }
    text += R"({"id": "last"}], "pending_events": [)";
    for (int i = 0; i < 1100; ++i) {
        text += R"({"hook": "time.month", "args": [1]},)";
    }
    text += R"({"hook": "mod.event", "name": ")" + std::string(500, 'n') + R"("}])";
    for (int i = 0; i < 300; ++i) {
        text += std::format(R"(, "unknown{}": {})", i, i);
    }
    text += "}";
    const Sidecar s = Sidecar::from_json_text(text);
    CHECK(s.mods.size() == 256);
    CHECK(s.pending_events.size() == 1024);
    CHECK(s.unknown.keys().size() == 256);
    CHECK(any_problem(s, "more than 256 mod records"));
    CHECK(any_problem(s, "more than 1024 pending events"));
    CHECK(any_problem(s, "more than 256 unknown keys"));

    const Sidecar named = Sidecar::from_json_text(
        R"({"version": 2, "pending_events": [{"hook": "mod.event", "name": ")" + std::string(500, 'n') + R"("}]})");
    CHECK(named.pending_events.empty());
    CHECK(any_problem(named, "longer than 128"));
}

TEST_CASE("sidecar: a dropped record is quoted short, on one line", "[save][sidecar][security]") {
    const Sidecar s = Sidecar::from_json_text(R"({"version": 2, "mods": [{"no_id": ")" + std::string(100'000, 'x') +
                                              R"(\n\u001b[2J"}]})");
    REQUIRE(s.problems.size() == 1);
    CHECK(s.problems[0].size() < 400);
    CHECK(s.problems[0].find('\n') == std::string::npos);
}

TEST_CASE("save JSON: objects with many keys parse in linear time, later duplicates win", "[save][json][security]") {
    std::string text = "{";
    for (int i = 0; i < 200'000; ++i) {
        text += std::format(R"("k{}":{},)", i, i);
    }
    text += R"("k7":"last"})";
    const Json j = Json::parse(text);
    CHECK(j.keys().size() == 200'000);
    REQUIRE(j.find("k7") != nullptr);
    CHECK(j.find("k7")->as_string() == "last");
    CHECK(j.keys()[7] == "k7");  // replaced in place, as Json::set does
}

TEST_CASE("save: a huge sidecar is not read", "[save][sidecar][security]") {
    const auto dir = test::unique_root("oa4-sidecar-huge");
    std::filesystem::create_directories(dir);
    {
        std::ofstream out(dir / std::string(save::kSidecarFileName), std::ios::binary);
        out << "{\"version\": 2, \"x\": \"";
        const std::string block(1024 * 1024, 'x');
        for (std::uintmax_t i = 0; i <= save::kMaxSidecarBytes / block.size(); ++i) {
            out << block;
        }
        out << "\"}";
    }
    save::IoReport report;
    (void)save::SaveSet::read(dir, save::SetKind::save, report);
    bool flagged = false;
    for (const auto& issue : report.issues) {
        flagged = flagged || (issue.file == save::kSidecarFileName && issue.kind == save::IssueKind::bad_sidecar &&
                              issue.message.find("limit") != std::string::npos);
    }
    CHECK(flagged);
    std::filesystem::remove_all(dir);
}
