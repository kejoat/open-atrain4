// Every known `_.EXE` build read through its layout (issue #174), from the user's own files; each edition is skipped
// when its file is not given. Environment: A4_TEST_EXE_<EDITION ID> with the id upper-case and '-' as '_', e.g.
// A4_TEST_EXE_DE_CD, A4_TEST_EXE_US_CD_CEO, A4_TEST_EXE_US_CEO_NETPLAY, A4_TEST_EXE_EN_FLOPPY_A,
// A4_TEST_EXE_EN_FLOPPY_V1122, A4_TEST_EXE_DE_FLOPPY_V106 (A4_TEST_EXE also counts as the German CD). No game data in
// here: only properties the specs state (values that are the same in every build) and comparisons between the user's
// own files.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "oa4/app/news_notices.hpp"
#include "oa4/app/windows/vehicle_texts.hpp"
#include "oa4/content/edition.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/exe_layout.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4/ui/clock.hpp"
#include "oa4/ui/cursor.hpp"
#include "oa4/world/exe_tables.hpp"
#include "oa4/world/game_tables.hpp"

namespace {

std::string env(const std::string& name) {
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t len = 0;
    std::string out;
    if (_dupenv_s(&raw, &len, name.c_str()) == 0 && raw != nullptr) {
        out = raw;
        std::free(raw);  // NOLINT(cppcoreguidelines-no-malloc)
    }
    return out;
#else
    const char* v = std::getenv(name.c_str());  // NOLINT(concurrency-mt-unsafe)
    return v != nullptr ? v : "";
#endif
}

std::string env_name(std::string_view edition) {
    std::string out = "A4_TEST_EXE_";
    for (const char c : edition) {
        out.push_back(c == '-' ? '_' : static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c));
    }
    return out;
}

std::vector<std::uint8_t> read_file(const std::string& path) {
    const oa4::formats::FileSource src(path);
    return src.read_vector(0, static_cast<std::size_t>(src.size()));
}

}  // namespace

TEST_CASE("known builds match the edition manifests", "[app][exe-layout]") {
    const oa4::content::EditionDb db = oa4::content::EditionDb::builtin();
    for (const oa4::formats::KnownExe& k : oa4::formats::known_exes()) {
        const oa4::content::Edition* e = db.find(k.edition);
        REQUIRE(e != nullptr);
        CHECK(e->exe_size == k.size);
        CHECK(e->exe_sha256 == k.sha256);
    }
}

TEST_CASE("real exe of every known edition (A4_TEST_EXE_<EDITION>)", "[app][real][exe-layout]") {
    std::map<std::string, std::vector<std::uint8_t>> files;
    for (const oa4::formats::KnownExe& k : oa4::formats::known_exes()) {
        std::string path = env(env_name(k.edition));
        if (path.empty() && k.edition == "de-cd") {
            path = env("A4_TEST_EXE");
        }
        if (!path.empty()) {
            files[std::string{k.edition}] = read_file(path);
        }
    }
    if (files.empty()) {
        SKIP("no A4_TEST_EXE_<EDITION> set");
    }
    std::map<std::string, oa4::world::GameTables> tables;
    for (const auto& [edition, exe] : files) {
        INFO("edition " << edition);
        const oa4::formats::ExeLayout* layout = oa4::formats::find_exe_layout(exe);
        REQUIRE(layout != nullptr);
        CHECK(oa4::world::is_supported_exe(exe));
        const oa4::world::GameTables t = oa4::world::read_exe_tables(exe, edition);
        CHECK(t.layout_id == layout->id);
        // Values maps.md states, the same in every build.
        CHECK(t.view.wall_left == std::array<std::int16_t, 5>{24, 20, 16, 12, 8});
        CHECK(t.view.season_shift == 4);
        CHECK(t.view.terrain_ids[0] == 0x0D);
        CHECK(t.satellite.panel_width == std::array<std::uint8_t, 3>{48, 96, 160});
        CHECK(t.satellite.thumb_step == std::array<std::uint8_t, 3>{12, 4, 2});
        CHECK(!t.transport.train_name_template.empty());
        CHECK(!t.transport.station_name_template.empty());
        // Every own text the game shows (the floppy build has no five-loan text).
        for (const std::uint32_t ds :
             {oa4::app::kChristmasText, oa4::app::kNewYearText, oa4::app::kIntroText, oa4::app::kTakeoverWarningText,
              oa4::app::kStockOfferText, oa4::app::kStockVolumeText, oa4::app::kMilestoneCashText,
              oa4::app::kMilestoneTrackText, oa4::app::kBankClosedText, oa4::app::kLoanSlotsText}) {
            const auto text = oa4::world::dgroup_text(t.text_windows, ds);
            if ((layout->id == "en-floppy" || layout->id == "de-floppy") && ds == oa4::app::kLoanSlotsText) {
                CHECK_FALSE(text.has_value());
                continue;
            }
            REQUIRE(text.has_value());
            CHECK(text->size() >= 20);
            CHECK(std::ranges::all_of(*text, [](char c) { return static_cast<unsigned char>(c) >= 0x20; }));
        }
        CHECK(oa4::world::dgroup_text(t.text_windows, oa4::app::kMilestoneCashText)->find("%ld") != std::string::npos);
        // Cursor, clock names and vehicle texts (they throw on a wrong offset).
        const oa4::ui::CursorImage cursor = oa4::ui::read_cursor_from_exe(exe);
        CHECK(std::ranges::count(cursor.mask, 0) > 20);
        const oa4::ui::ClockNames clock = oa4::ui::read_clock_names_from_exe(exe);
        if (layout->english_date) {
            CHECK(clock.weekday[0] == "MON");
            CHECK(clock.month[11] == "DEC");
        }
        CHECK(clock.english_order == layout->english_date);  // the English builds' top bar order (#280)
        const oa4::app::VehicleTexts vt = oa4::app::read_vehicle_texts_from_exe(exe);
        CHECK(vt.loaded());
        CHECK(std::ranges::all_of(vt.model_name, [](const std::string& s) { return s.size() == 7; }));
        CHECK(std::ranges::all_of(vt.kind_title, [](const std::string& s) { return s.size() == 10; }));
        tables.emplace(edition, t);
    }
    // With the German CD given too: the tables of the other builds hold the same values (the editions scale their
    // money in the code, not in these tables), except the per-category values and margins (city-and-market.md 3.4).
    const auto ref = tables.find("de-cd");
    if (ref == tables.end()) {
        return;
    }
    for (const auto& [edition, t] : tables) {
        INFO("edition " << edition);
        CHECK(t.modes == ref->second.modes);
        CHECK(t.pieces == ref->second.pieces);
        CHECK(t.view.slope_colours == ref->second.view.slope_colours);
        CHECK(t.view.rotate_remap == ref->second.view.rotate_remap);
        CHECK(t.satellite.colour == ref->second.satellite.colour);
        REQUIRE(t.transport.windows.size() == ref->second.transport.windows.size());
        for (std::size_t w = 0; w < t.transport.windows.size(); ++w) {
            const auto& a = t.transport.windows[w].bytes;
            const auto& b = ref->second.transport.windows[w].bytes;
            REQUIRE(a.size() == b.size());
            std::size_t differ = 0;
            for (std::size_t i = 0; i < a.size(); ++i) {
                const std::uint32_t ds = t.transport.windows[w].ds + static_cast<std::uint32_t>(i);
                const bool names = ds >= 0x02D6 && ds < 0x0310;   // name templates and their far pointers
                const bool unread = ds >= 0x4AB8 && ds < 0x4B04;  // strings between the station tables
                differ += (a[i] != b[i] && !names && !unread) ? 1U : 0U;
            }
            CHECK(differ == 0);
        }
        for (std::size_t w = 0; w < t.city_windows.size(); ++w) {
            const auto& a = t.city_windows[w].bytes;
            const auto& b = ref->second.city_windows[w].bytes;
            if (t.city_windows[w].ds != 0x3E02) {  // category value and margin: per edition
                CHECK(a == b);
            }
        }
    }
}

// Issue #274: the edition's money scale with its own tables. The tool prices are the same in every build; the station
// price divides them by 4 / 6 / 10, and the new game starts with 12,500,000 / 8,333,333 / 5,000,000 units (both
// verified in the running original of each edition).
TEST_CASE("real exe: the money scale of every known edition (A4_TEST_EXE_<EDITION>)", "[app][real][currency]") {
    std::size_t tested = 0;
    for (const oa4::formats::KnownExe& k : oa4::formats::known_exes()) {
        std::string path = env(env_name(k.edition));
        if (path.empty() && k.edition == "de-cd") {
            path = env("A4_TEST_EXE");
        }
        if (path.empty()) {
            continue;
        }
        INFO("edition " << k.edition);
        const oa4::world::GameTables t = oa4::world::read_exe_tables(read_file(path), std::string{k.edition});
        oa4::sim::transport::Tables tt;
        for (const oa4::world::DgroupWindow& w : t.transport.windows) {
            tt.load(w.ds, w.bytes);
        }
        oa4::sim::city::CityTables ct;
        for (const oa4::world::DgroupWindow& w : t.city_windows) {
            ct.load(w.ds, w.bytes);
        }
        const oa4::sim::Currency currency = oa4::sim::currency_of_layout(t.layout_id);
        const oa4::sim::RuleParams p = oa4::sim::RuleSet::vanilla(&tt, &ct, currency).params();
        const std::int32_t d = oa4::sim::currency_rules(currency).divisor;
        CHECK(d == (t.layout_id == "de-cd" || t.layout_id == "de-floppy" ? 4 : (t.layout_id == "us-cd" ? 6 : 10)));
        CHECK(p.newgame_cash == (d == 4 ? 12'500'000 : (d == 6 ? 8'333'333 : 5'000'000)));
        const std::int32_t tool = tt.tool_price(3, 0);  // the station tool, type 0
        CHECK(oa4::sim::transport::station_build_price(tool, 0, false, p) == tool * 1000 / d);
        ++tested;
    }
    if (tested == 0) {
        SKIP("no A4_TEST_EXE_<EDITION> set");
    }
}

namespace {

// How often `push imm32` of (speaker, line) (the original's show_message(speaker, line) call) is in the file.
std::size_t count_show_message(const std::vector<std::uint8_t>& exe, std::uint16_t speaker, std::uint16_t line) {
    const std::array<std::uint8_t, 6> pattern{0x66,
                                              0x68,
                                              static_cast<std::uint8_t>(speaker & 0xFFU),
                                              static_cast<std::uint8_t>(speaker >> 8U),
                                              static_cast<std::uint8_t>(line & 0xFFU),
                                              static_cast<std::uint8_t>(line >> 8U)};
    std::size_t n = 0;
    for (auto it = exe.begin(); (it = std::search(it, exe.end(), pattern.begin(), pattern.end())) != exe.end(); ++it) {
        ++n;
    }
    return n;
}

}  // namespace

// Issues #282 and #281: the German and US builds contain the low-cash warning (messages 0x35 / 0x36 of speaker 0x21),
// the floppy's routine is an empty stub; only the floppies have the learning-mode refusals (speaker 0x23, lines 0x78 x
// 3, 0x79 x 2 and 0x7A x 1; the German floppy shows 0x79 for the tool group too). The currency profile must say the
// same.
TEST_CASE("real exe: low-cash warning and learning mode follow the profile (A4_TEST_EXE_<EDITION>)",
          "[app][real][currency][learning]") {
    std::size_t tested = 0;
    for (const oa4::formats::KnownExe& k : oa4::formats::known_exes()) {
        std::string path = env(env_name(k.edition));
        if (path.empty() && k.edition == "de-cd") {
            path = env("A4_TEST_EXE");
        }
        if (path.empty()) {
            continue;
        }
        INFO("edition " << k.edition);
        const std::vector<std::uint8_t> exe = read_file(path);
        const oa4::formats::ExeLayout* layout = oa4::formats::find_exe_layout(exe);
        REQUIRE(layout != nullptr);
        const oa4::sim::CurrencyRules& profile = oa4::sim::currency_rules(oa4::sim::currency_of_layout(layout->id));
        CHECK(count_show_message(exe, 0x21, 0x35) == (profile.low_cash_warning ? 1U : 0U));
        CHECK(count_show_message(exe, 0x21, 0x36) == (profile.low_cash_warning ? 1U : 0U));
        CHECK(count_show_message(exe, 0x23, 0x78) == (profile.learning_mode ? 3U : 0U));
        const std::size_t tool = profile.learning_mode ? 1U : 0U;
        CHECK(count_show_message(exe, 0x23, 0x79) ==
              (profile.learning_mode ? 2U : 0U) + (profile.learning_tool_line == 0x79 ? tool : 0U));
        CHECK(count_show_message(exe, 0x23, 0x7A) == (profile.learning_tool_line == 0x7A ? tool : 0U));
        ++tested;
    }
    if (tested == 0) {
        SKIP("no A4_TEST_EXE_<EDITION> set");
    }
}
