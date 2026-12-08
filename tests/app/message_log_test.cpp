// The message log of issue #262: capacity, filters, the sidecar form and the place of a construction command.
#include "oa4/app/message_log.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <iterator>
#include <string>

#include "oa4/app/log_window.hpp"
#include "oa4/app/news_notices.hpp"
#include "oa4/save/json.hpp"
#include "oa4/sim/commands/command.hpp"

using namespace oa4;

namespace {

app::LogEntry entry(int n, app::LogKind kind = app::LogKind::advisor) {
    return {.year = 1,
            .month = 4,
            .day = static_cast<std::uint8_t>(1 + n % 28),
            .hour = static_cast<std::uint8_t>(n % 24),
            .kind = kind,
            .speaker = "BERATER:",
            .text = "TEXT " + std::to_string(n),
            .site = std::nullopt};
}

}  // namespace

TEST_CASE("message log: the last 500 entries are kept", "[app][log][i262]") {
    app::MessageLog log;
    for (int i = 0; i < 600; ++i) {
        log.add(entry(i));
    }
    REQUIRE(log.size() == app::kMessageLogCapacity);
    CHECK(log.entries().front().text == "TEXT 100");
    CHECK(log.entries().back().text == "TEXT 599");
    app::LogEntry long_text = entry(0);
    long_text.text = std::string(1000, 'A');
    log.add(long_text);
    CHECK(log.entries().back().text.size() == app::kMessageLogTextMax);
}

TEST_CASE("message log: filters pick kinds, newest first", "[app][log][i262]") {
    app::MessageLog log;
    log.add(entry(0, app::LogKind::news));
    log.add(entry(1, app::LogKind::bank));
    log.add(entry(2, app::LogKind::news));
    log.add(entry(3, app::LogKind::construction));
    CHECK(log.filtered(app::kLogAll) == std::vector<std::size_t>{3, 2, 1, 0});
    CHECK(log.filtered(app::log_bit(app::LogKind::news)) == std::vector<std::size_t>{2, 0});
    CHECK(log.filtered(app::log_bit(app::LogKind::bank) | app::log_bit(app::LogKind::construction)) ==
          std::vector<std::size_t>{3, 1});
    CHECK(log.filtered(0).empty());
    CHECK(log.filtered(app::log_bit(app::LogKind::stock)).empty());
}

TEST_CASE("message log: the sidecar form round-trips, bad entries are skipped", "[app][log][i262]") {
    app::MessageLog log;
    CHECK(log.to_json().kind() == save::Json::Kind::null);  // an empty log writes no key
    log.add(entry(1, app::LogKind::stock));
    app::LogEntry built = entry(2, app::LogKind::construction);
    built.site = app::LogSite{.x = 12, .y = 90, .level = 4};
    log.add(built);
    const save::Json json = save::Json::parse(log.to_json().dump());
    app::MessageLog back;
    CHECK(back.from_json(json) == 2);
    CHECK(back.entries() == log.entries());

    save::Json bad = save::Json::array();
    bad.push_back(save::Json::string("no object"));
    save::Json wrong_kind = save::Json::object();
    wrong_kind.set("date", save::Json::string("001-04-01 08"));
    wrong_kind.set("kind", save::Json::string("weather"));
    wrong_kind.set("speaker", save::Json::string("X"));
    wrong_kind.set("text", save::Json::string("Y"));
    bad.push_back(wrong_kind);
    save::Json wrong_date = wrong_kind;
    wrong_date.set("kind", save::Json::string("news"));
    wrong_date.set("date", save::Json::string("001-13-01 08"));
    bad.push_back(wrong_date);
    save::Json good = wrong_date;
    good.set("date", save::Json::string("001-12-31 23"));
    good.set("at", save::Json::array());  // a place that is not three numbers is ignored, the entry stays
    bad.push_back(good);
    CHECK(back.from_json(bad) == 1);
    CHECK(back.entries().front().month == 12);
    CHECK_FALSE(back.entries().front().site.has_value());
    CHECK(back.from_json(save::Json::string("x")) == 0);  // not a list: an empty log
    CHECK(back.empty());
}

TEST_CASE("message log: picture-only entries get a name, old 'picture N' entries migrate (#313)", "[app][log][i313]") {
    CHECK(app::news_title(0x20, false) == "BANK CLOSED");
    CHECK(app::news_title(0x90, true) == "BRANCHENBOOM");
    CHECK(app::news_title(0x4B, false) == "NEWS REPORT");  // never fires
    CHECK(app::news_title(0x4B, true) == "ZEITUNGSMELDUNG");
    for (unsigned n = 1; n <= 149; ++n) {  // every enabled picture-only id has its own name
        static const unsigned off[] = {0x0C, 0x1E, 0x23, 0x24, 0x25, 0x2F, 0x34, 0x35, 0x3B, 0x4A, 0x4B, 0x4E, 0x56,
                                       0x65, 0x68, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F, 0x70, 0x76, 0x7B, 0x7E, 0x81, 0x82};
        const bool disabled = std::find(std::begin(off), std::end(off), n) != std::end(off);
        const bool picture_only = app::news_dialog(n) == 0 || app::news_dialog(n) == 0xA0;
        if (picture_only && !disabled) {
            CHECK(app::news_title(n, false) != "NEWS REPORT");
            CHECK(app::news_title(n, true) != "ZEITUNGSMELDUNG");
        }
    }
    save::Json list = save::Json::array();
    for (const char* text : {"ZEITUNGSBILD 32", "NEWSPAPER PICTURE 56", "NEWSPAPER PICTURE x"}) {
        save::Json o = save::Json::object();
        o.set("date", save::Json::string("001-04-01 08"));
        o.set("kind", save::Json::string("news"));
        o.set("speaker", save::Json::string("NEWS"));
        o.set("text", save::Json::string(text));
        list.push_back(o);
    }
    app::MessageLog log;
    REQUIRE(log.from_json(list) == 3);
    CHECK(log.entries()[0].text == "BANK GESCHLOSSEN");
    CHECK(log.entries()[0].news == 32);
    CHECK(log.entries()[1].text == "A IV SHARE PRICE SURGES");
    CHECK(log.entries()[1].news == 56);
    CHECK(log.entries()[2].news == 0);
    CHECK(log.entries()[2].text == "NEWSPAPER PICTURE x");
    app::MessageLog back;  // the detail survives a round trip
    REQUIRE(back.from_json(save::Json::parse(log.to_json().dump())) == 3);
    CHECK(back.entries() == log.entries());
}

TEST_CASE("message log: a construction command's place is a map cell", "[app][log][i262]") {
    namespace cmd = sim::cmd;
    // A screen cell (x, ys) at the view level L is the map cell (x, ys + 2 L).
    const auto drag = app::command_site(cmd::TrackDrag{.x = 40, .ys = 30, .view_level = 3});
    REQUIRE(drag.has_value());
    CHECK(*drag == app::LogSite{.x = 40, .y = 36, .level = 3});
    const auto place = app::command_site(cmd::VehiclePlace{.slot = 0, .x = 7, .y = 9, .level = 2});
    REQUIRE(place.has_value());
    CHECK(*place == app::LogSite{.x = 7, .y = 9, .level = 2});
    CHECK_FALSE(app::command_site(cmd::BankOpen{}).has_value());
}

TEST_CASE("message log window: the lines wrap, the date reads YYY-MM-DD", "[app][log][i262]") {
    app::MessageLog log;
    app::LogEntry e = entry(0);
    e.text = std::string(60, 'A') + " " + std::string(60, 'B');
    log.add(e);
    log.add(entry(1));
    const auto lines = app::log_lines(log, log.filtered(app::kLogAll));
    REQUIRE(lines.size() >= 3);
    CHECK(lines[0].entry == 1);
    CHECK(lines[0].first);
    CHECK(lines[1].entry == 0);
    CHECK(lines[1].first);
    CHECK_FALSE(lines[2].first);
    CHECK(app::log_date_text(log.entries()[0]) == "001-04-01");
}

TEST_CASE("message log window: the speaker column uses short labels in the UI language", "[app][log][i344]") {
    using app::Language;
    using app::log_speaker_label;
    CHECK(log_speaker_label(app::to_game_text("PRIVATSEKRETÄR:"), Language::en) == app::to_game_text("SECRETARY"));
    CHECK(log_speaker_label(app::to_game_text("PRIVATSEKRETÄR:"), Language::de) == app::to_game_text("SEKRETÄR"));
    CHECK(log_speaker_label("PERSONAL ASSISTANT:", Language::de) == app::to_game_text("SEKRETÄR"));
    CHECK(log_speaker_label("URBAN DEVELOPMENT SPECIALIST:", Language::en) == "PLANNER");
    CHECK(log_speaker_label("SOME LONG UNKNOWN TITLE:", Language::en) == "SOME LONG U.");
    for (const auto l : {Language::de, Language::en}) {
        CHECK(log_speaker_label("BANKDIREKTOR:", l).size() <= app::kLogSpeakerColumns);
    }
}
