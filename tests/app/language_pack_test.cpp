// Community translations (#269): the template, the parser and its checks, the fallback to the built-in text, the pack
// folder; and the accessibility switches of #267 that need no game (settings, overlay colours).
#include "oa4/app/language_pack.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <string>

#include "../test_tmp.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/render/overlay.hpp"

namespace {

using namespace oa4;
namespace fs = std::filesystem;

// Puts the pack away again so no other test sees it (the table is process-wide).
struct PackGuard {
    PackGuard() = default;
    PackGuard(const PackGuard&) = delete;
    PackGuard& operator=(const PackGuard&) = delete;
    ~PackGuard() { app::set_language_pack_texts({}); }
};

void write(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

bool has_issue(const app::LanguagePack& p, const std::string& key, bool error) {
    return std::ranges::any_of(p.issues, [&](const app::PackIssue& i) { return i.key == key && i.error == error; });
}

}  // namespace

TEST_CASE("language pack: the template lists every text once and parses without a problem", "[app][i18n][i269]") {
    const std::string tmpl = app::language_pack_template();
    const app::LanguagePack p = app::parse_language_pack(tmpl, "xx");
    CHECK(p.issues.empty());
    CHECK(p.entries == static_cast<std::size_t>(app::Text::count_));
    std::size_t filled = 0;
    for (std::size_t i = 0; i < static_cast<std::size_t>(app::Text::count_); ++i) {
        const auto id = static_cast<app::Text>(i);
        if (app::builtin_text(id, app::Language::en).empty()) {
            CHECK_FALSE(p.texts.contains(id));  // an empty text is no translation
            continue;
        }
        ++filled;
        CHECK(p.texts.at(id) == app::to_pack_text(app::builtin_text(id, app::Language::en)));
    }
    CHECK(p.texts.size() == filled);
    // Only the remake's own English table: not one line of it comes from a game file (it is the compiled-in table).
    CHECK(tmpl.find("pack.language = xx") != std::string::npos);
}

TEST_CASE("language pack: parser checks", "[app][i18n][i269]") {
    const std::string src =
        "# fr\n"
        "pack.language = fr\n"
        "pack.name = Fran\xC3\xA7"
        "ais\n"
        "options = Options\n"
        "ok = \xC3\x89 OK\n"                // E acute folds to E
        "close = F\xC3\xA4rben \xC3\x9F\n"  // umlaut stays, sharp s -> SS
        "mod_suspended = %1 %2 %3\n"        // %3 is not filled in: error
        "bank_closed = THIS TEXT IS FAR TOO LONG FOR THE MESSAGE BOX OF THE GAME, IT RUNS ON AND ON AND ON AND ON AND "
        "ON AND ON\n"
        "no_such = x\n"
        "on = \xE6\x97\xA5\n"  // no glyph: warning, shown as '?'
        "off =\n"              // empty: stays built in
        "autosave = A\\nB\n"
        "autosave = C\n"
        "garbage line\n";
    const app::LanguagePack p = app::parse_language_pack(src, "zz");
    CHECK(p.code == "fr");
    CHECK(p.name == "FRANCAIS");
    CHECK(p.texts.at(app::Text::options) == "OPTIONS");
    CHECK(p.texts.at(app::Text::ok) == "E OK");
    CHECK(p.texts.at(app::Text::close) == "FfRBEN SS");
    CHECK_FALSE(p.texts.contains(app::Text::mod_suspended));
    CHECK(has_issue(p, "mod_suspended", true));
    CHECK_FALSE(p.texts.contains(app::Text::bank_closed));
    CHECK(has_issue(p, "bank_closed", true));
    CHECK(has_issue(p, "no_such", false));
    CHECK(p.texts.at(app::Text::on) == "?");
    CHECK(has_issue(p, "on", false));
    CHECK_FALSE(p.texts.contains(app::Text::off));
    CHECK(p.texts.at(app::Text::autosave) == "C");  // the later line counts
    CHECK(has_issue(p, "autosave", false));
    CHECK(has_issue(p, "", true));  // the line without an equals sign
    CHECK(p.errors() == 3);
    // The file name stands in for a missing language line; a bad code is an error.
    CHECK(app::parse_language_pack("ok = O\n", "pl").code == "pl");
    CHECK(app::parse_language_pack("pack.language = a b\n", "x").errors() == 1);
}

TEST_CASE("language pack: a missing key keeps the built-in text, every language", "[app][i18n][i269]") {
    const PackGuard guard;
    app::set_language_pack_texts({{app::Text::ok, "D'ACCORD"}});
    CHECK(app::text(app::Text::ok, app::Language::en) == "D'ACCORD");
    CHECK(app::text(app::Text::ok, app::Language::de) == "D'ACCORD");
    CHECK(app::text(app::Text::close, app::Language::en) == "CLOSE");
    CHECK(app::text(app::Text::close, app::Language::de) == "ENDE");
    app::set_language_pack_texts({});
    CHECK(app::text(app::Text::ok, app::Language::en) == "OK");
}

TEST_CASE("language pack: the pack folder is listed and a pack applied", "[app][i18n][i269]") {
    const PackGuard guard;
    const fs::path dir = oa4::test::unique_root("lang-packs") / "languages";
    CHECK(app::list_language_packs(dir).empty());  // no folder, no packs
    write(dir / "fr.txt", "pack.language = fr\npack.name = Francais\nok = D'ACCORD\n");
    write(dir / "template.txt", app::language_pack_template());  // the template is no pack
    write(dir / "bad name.txt", "ok = X\n");
    write(dir / "notes.md", "x");
    const auto packs = app::list_language_packs(dir);
    REQUIRE(packs.size() == 1);
    CHECK(packs[0] == app::LanguagePackInfo{"fr", "FRANCAIS"});
    CHECK(app::apply_language_pack(dir, "fr") == "FRANCAIS");
    CHECK(app::text(app::Text::ok, app::Language::en) == "D'ACCORD");
    CHECK(app::apply_language_pack(dir, "nope").empty());  // unknown: the built-in texts
    CHECK(app::text(app::Text::ok, app::Language::en) == "OK");
    CHECK(app::apply_language_pack(dir, "fr") == "FRANCAIS");
    CHECK(app::apply_language_pack(dir, "").empty());  // none
    CHECK(app::text(app::Text::ok, app::Language::en) == "OK");
}

TEST_CASE("accessibility settings (#267, #269): stored, off by default, dropped by a Classic run",
          "[app][settings][i267]") {
    const fs::path dir = oa4::test::unique_root("i267-settings");
    fs::create_directories(dir);
    bool found = false;
    CHECK_FALSE(app::load_settings(dir / "none.json", found).extras.auto_pause_messages);
    app::Settings s;
    CHECK_FALSE(s.extras.auto_pause_messages);
    CHECK_FALSE(s.extras.colour_blind);
    CHECK(s.language_pack.empty());
    s.extras.auto_pause_messages = true;
    s.extras.colour_blind = true;
    CHECK_FALSE(s.extras.larger_text);
    s.extras.larger_text = true;
    s.language_pack = "fr";
    std::string error;
    REQUIRE(app::save_settings(dir / "openA4.json", s, &error));
    const app::Settings back = app::load_settings(dir / "openA4.json", found);
    CHECK(back == s);
    // Classic: both switches off for the run, the stored choice comes back when the file is written.
    app::Settings run = back;
    app::apply_classic_run(run);
    CHECK_FALSE(run.extras.auto_pause_messages);
    CHECK_FALSE(run.extras.colour_blind);
    CHECK_FALSE(run.extras.larger_text);
    app::Settings to_store = run;
    app::keep_stored_classic_choice(to_store, back);
    CHECK(to_store.extras.auto_pause_messages);
    CHECK(to_store.extras.colour_blind);
    CHECK(to_store.extras.larger_text);
}

TEST_CASE("overlay colours (#267): the colour-blind set differs where red and green were used",
          "[app][overlay][i267]") {
    using render::OverlayKind;
    const formats::Rgb land = render::overlay_colour(OverlayKind::land_value, 5);
    const formats::Rgb demand = render::overlay_colour(OverlayKind::demand, 5);
    const formats::Rgb material = render::overlay_colour(OverlayKind::material, 3);
    CHECK_FALSE(render::overlay_colour_blind());
    render::set_overlay_colour_blind(true);
    CHECK(render::overlay_colour_blind());
    CHECK_FALSE(render::overlay_colour(OverlayKind::land_value, 5) == land);
    CHECK_FALSE(render::overlay_colour(OverlayKind::demand, 5) == demand);
    CHECK(render::overlay_colour(OverlayKind::material, 3) == material);  // already apart: unchanged
    // Every level of a ramp differs from its neighbour (lightness steps), so the legend stays readable.
    for (const OverlayKind k : {OverlayKind::land_value, OverlayKind::demand}) {
        for (int level = 1; level < 5; ++level) {
            CHECK_FALSE(render::overlay_colour(k, level) == render::overlay_colour(k, level + 1));
        }
    }
    render::set_overlay_colour_blind(false);
    CHECK(render::overlay_colour(OverlayKind::land_value, 5) == land);
}
