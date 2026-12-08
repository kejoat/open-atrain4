// The original texts in the menu language (#169): the own English labels, the merge with an imported edition's texts
// and the windows that draw by code in the language of their A4.FMT window. Synthetic A4.FMT files only (no game data).
#include "oa4/app/original_texts.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "../ui/ui_test_support.hpp"
#include "assets.hpp"
#include "data_set.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/message.hpp"

namespace {

using namespace oa4;
using namespace oa4::ui::test;

// A German-like A4.FMT that has every record the own labels name, with the labels' type and wide fields; the records
// in between are lines. Window ids that the table does not name stay empty.
formats::A4Fmt fmt_for_own_labels() {
    std::map<std::uint16_t, std::vector<formats::FmtRecord>> by_window;
    for (const app::OwnLabel& l : app::own_english_label_table()) {
        auto& recs = by_window[l.window];
        while (recs.size() <= l.record) {
            recs.push_back(rec('L', {0, 0, 10, 10, 0, 0}));
        }
        const formats::FmtKind kind = formats::fmt_kind_of(l.type);
        recs[l.record] =
            kind == formats::FmtKind::text ? rec(l.type, {8, 8}, "GERMAN") : rec(l.type, {8, 8, 400, 20}, "GERMAN");
    }
    std::vector<formats::FmtWindow> custom;
    for (auto& [id, recs] : by_window) {
        custom.push_back(win(id, 560, 352, std::move(recs)));
    }
    return make_fmt(96, std::move(custom));
}

std::string env_value(const char* name) {
    std::string value;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&raw, &len, name) == 0 && raw != nullptr) {
        value = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
#else
    if (const char* v = std::getenv(name)) {  // NOLINT(concurrency-mt-unsafe)
        value = v;
    }
#endif
    return value;
}

const formats::FmtRecord& record(const formats::A4Fmt& fmt, std::uint16_t w, std::uint16_t r) {
    return fmt.window(w).records.at(r);
}

}  // namespace

TEST_CASE("own English labels: short project texts for the mixed windows only (#169)", "[app][texts]") {
    const auto table = app::own_english_label_table();
    CHECK(table.size() < 100);  // a small table, not a dump
    std::set<std::uint16_t> windows;
    for (const app::OwnLabel& l : table) {
        INFO("label " << l.window << "/" << l.record << " '" << l.text << "'");
        windows.insert(l.window);
        CHECK(l.text.size() <= 20);  // labels, no sentences
        CHECK(std::ranges::all_of(l.text, [](char c) { return c >= 0x20 && c < 0x7F && std::islower(c) == 0; }));
        CHECK(app::to_game_text(l.text) == l.text);  // nothing the font cannot draw
    }
    // Spielinfo, Filialen, Wachstum, Bank: the windows of the issue.
    CHECK(windows == std::set<std::uint16_t>{5, 6, 7, 8, 9, 78, 79, 80, 83, 84});
}

TEST_CASE("own English labels replace the texts of their records and mark the windows", "[app][texts]") {
    const formats::A4Fmt german = fmt_for_own_labels();
    const app::OriginalTexts en = app::own_english_labels(german);
    CHECK(en.language == app::Language::en);
    CHECK(en.source == app::TextSource::own_labels);
    CHECK_FALSE(en.dial.has_value());  // messages stay in the data's language
    CHECK_FALSE(en.pname.has_value());
    REQUIRE(en.clock.has_value());
    CHECK(en.clock->month[4] == "MAY");
    CHECK(en.clock->weekday[0] == "MON");
    for (const app::OwnLabel& l : app::own_english_label_table()) {
        CHECK(record(en.fmt, l.window, l.record).text == l.text);
        CHECK(en.window_translated(l.window));
    }
    CHECK(en.translated_count() == 10);
    CHECK_FALSE(en.window_translated(70));  // Umsatz: not in the table, stays German
    CHECK_FALSE(en.window_translated(-1));
    CHECK_FALSE(en.window_translated(500));
    CHECK(record(german, 84, 3).text == "GERMAN");  // the data's file is not changed
}

TEST_CASE("a window whose own label does not fit stays German as a whole", "[app][texts]") {
    std::vector<formats::FmtWindow> windows = fmt_for_own_labels().windows();
    windows[84].records[26].type = 'L';  // TAKE THIS LOAN? meets a record of another type
    windows[84].records[26].kind = formats::FmtKind::corner_box;
    windows[83].records[3].numbers[2] = 16;  // RATE in a box of two characters
    const formats::A4Fmt german(windows);
    const app::OriginalTexts en = app::own_english_labels(german);
    CHECK_FALSE(en.window_translated(84));
    CHECK_FALSE(en.window_translated(83));
    CHECK(record(en.fmt, 84, 3).text == "GERMAN");  // 1 YEAR not applied either: one language per window
    CHECK(record(en.fmt, 83, 2).text == "GERMAN");
    CHECK(en.window_translated(80));
}

TEST_CASE("an imported edition's windows replace the data's where the buttons match (#169)", "[app][texts]") {
    const formats::A4Fmt data =
        make_fmt(96, {win(78, 560, 200, {rec('0', {36, 33}, " GESAMT-"), rec('C', {424, 9, 64, 20}, "LAGE")}),
                      win(79, 560, 168, {rec('d', {8, 9, 97, 20}, " FILIALEN"), rec('C', {104, 9, 65, 20}, "VERK")}),
                      win(84, 272, 176, {rec('C', {85, 33, 60, 20}, "1 JAHR")}),
                      win(49, 112, 180, {rec('D', {8, 9, 96, 13}, "BAULAND")})});
    const formats::A4Fmt edition = make_fmt(
        96,
        {win(78, 560, 200, {rec('0', {36, 33}, " TOTAL"), rec('C', {424, 9, 64, 20}, "SITE")}),
         // An extra text line, the same buttons: taken.
         win(79, 560, 168,
             {rec('d', {8, 9, 97, 20}, " SUBSIDIARY"), rec('C', {104, 9, 65, 20}, "SELL"), rec('5', {436, 122}, "X")}),
         // Another button: kept.
         win(84, 272, 176, {rec('C', {59, 33, 64, 20}, "1 YEAR"), rec('C', {122, 33, 72, 20}, "2 YEARS")}),
         // Another size: kept.
         win(49, 112, 216, {rec('D', {8, 9, 96, 13}, "LAND")})});
    CHECK(app::same_window_layout(data.window(78), edition.window(78)));
    CHECK(app::same_window_layout(data.window(79), edition.window(79)));
    CHECK_FALSE(app::same_window_layout(data.window(84), edition.window(84)));
    CHECK_FALSE(app::same_window_layout(data.window(49), edition.window(49)));

    const formats::MessageTable dial(82, std::vector<formats::MessageRecord>(10, {0, 0, "DEUTSCH"}));
    const formats::MessageTable pname(36, std::vector<formats::MessageRecord>(4, {2, 1, "SPRECHER:"}));
    const formats::MessageTable dial_en(82, std::vector<formats::MessageRecord>(10, {0, 0, "ENGLISH"}));
    const formats::MessageTable pname_short(36, std::vector<formats::MessageRecord>(3, {2, 1, "SPEAKER:"}));
    const app::OriginalTexts en =
        app::texts_from_edition(app::Language::en, "en-floppy-a", data, edition, dial, dial_en, pname, pname_short);
    CHECK(en.source == app::TextSource::edition);
    CHECK(en.edition == "en-floppy-a");
    CHECK(en.window_translated(78));
    CHECK(en.window_translated(79));
    CHECK_FALSE(en.window_translated(84));
    CHECK_FALSE(en.window_translated(49));
    CHECK(record(en.fmt, 78, 0).text == " TOTAL");
    CHECK(en.fmt.window(79).records.size() == 3);
    CHECK(record(en.fmt, 84, 0).text == "1 JAHR");
    CHECK(record(en.fmt, 49, 0).text == "BAULAND");
    REQUIRE(en.dial.has_value());
    CHECK(en.dial->at(3).text == "ENGLISH");
    CHECK_FALSE(en.pname.has_value());  // another record count: the data's
    REQUIRE(en.clock.has_value());
    CHECK(en.clock->month[11] == "DEC");
}

TEST_CASE("the note about missing game data fits the message box in both languages (#169)", "[app][texts][ui]") {
    for (const app::Language lang : {app::Language::de, app::Language::en}) {
        const std::string t = app::text(app::Text::texts_missing, lang);
        INFO(t);
        CHECK(ui::message_text_fits(t));
    }
}

// Optional: A4_TEST_DATA = an imported data folder of the German CD plus an English edition (e.g. en-floppy-a).
TEST_CASE("real data: every own label fits the German A4.FMT, an English edition is found (A4_TEST_DATA)",
          "[app][texts][real]") {
    const std::string root = env_value("A4_TEST_DATA");
    if (root.empty() || !std::filesystem::is_directory(std::filesystem::path(root) / "editions" / "de-cd")) {
        SKIP("A4_TEST_DATA not set or without the German CD");
    }
    const viewer::DataSet set = viewer::DataSet::scan(root);
    const formats::A4Fmt german = viewer::load_fmt(*set.find("A4.FMT", "de-cd"));
    const app::OriginalTexts own = app::own_english_labels(german);
    for (const int w : {5, 6, 7, 8, 9, 78, 79, 80, 83, 84}) {
        INFO("window " << w);
        CHECK(own.window_translated(w));
    }
    const bool english = std::ranges::any_of(set.editions(), [&](const std::string& id) {
        return set.edition_language(id) == "en" && set.find("A4.FMT", id) != nullptr;
    });
    if (!english) {
        SKIP("no English edition imported");
    }
    const formats::MessageTable dial = viewer::load_messages(*set.find("DIALH.TXT", "de-cd"));
    const formats::MessageTable pname = viewer::load_messages(*set.find("PNAME.TXT", "de-cd"));
    const std::optional<app::OriginalTexts> ed = app::load_other_texts(set, app::Language::de, german, dial, pname);
    REQUIRE(ed.has_value());
    CHECK(ed->source == app::TextSource::edition);
    CHECK(ed->dial.has_value());
    CHECK(ed->pname.has_value());
    for (const int w : {5, 6, 7, 8, 9, 78, 79, 80, 83, 84}) {
        INFO("window " << w);
        CHECK(ed->window_translated(w));
    }
    CHECK_FALSE(ed->window_translated(49));  // another height in the English file: stays German
}

TEST_CASE("data set: a listed edition without an audio folder is no warning (#251)", "[app][texts][log]") {
    namespace fs = std::filesystem;
    const fs::path root = oa4::test::unique_root("oa4-dataset-audio") / "data";
    const fs::path edition = root / "editions" / "en-floppy-a";
    fs::create_directories(edition / "files");  // the floppy has no CD audio by design
    {
        std::ofstream manifest(edition / "manifest.tsv");
        manifest << "priority\t2\nlanguage\ten\n";
    }
    const viewer::DataSet set = viewer::DataSet::scan(root);
    CHECK(set.editions().size() == 1);
    for (const std::string& line : log::recent_lines()) {
        CHECK((line.find(" WARN ") == std::string::npos || line.find("en-floppy-a") == std::string::npos));
    }
}
