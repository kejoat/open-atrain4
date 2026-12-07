// Fonts, texts and sounds of mods in the game (issue #26): the remake's own texts with their fit checks, and
// app::GameArt replacing fonts, A4.FMT / message texts and handing out sounds and music on the synthetic data folder
// and mods (own data, never game files); without mods (and in Classic, #87) everything is the original again.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "assets.hpp"
#include "data_set.hpp"
#include "game_ui.hpp"
#include "oa4/app/game_art.hpp"
#include "oa4/app/game_mods.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/user_data.hpp"
#include "oa4/formats/wav.hpp"
#include "oa4/ui/message.hpp"
#include "synthetic_data.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using app::Language;
using app::Text;

void write(const fs::path& file, std::string_view text) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out << text;
    REQUIRE(out.good());
}

// Clears the process-wide text overrides even when a check fails.
struct OverrideGuard {
    OverrideGuard() { app::clear_text_overrides(); }
    ~OverrideGuard() { app::clear_text_overrides(); }
    OverrideGuard(const OverrideGuard&) = delete;
    OverrideGuard& operator=(const OverrideGuard&) = delete;
};

}  // namespace

TEST_CASE("remake texts: ids, overrides and fit rules", "[app][mods][texts]") {
    const OverrideGuard guard;
    for (std::size_t i = 0; i < static_cast<std::size_t>(Text::count_); ++i) {
        const auto id = static_cast<Text>(i);
        REQUIRE_FALSE(app::text_id_name(id).empty());
        CHECK(app::parse_text_id(app::text_id_name(id)) == id);
        // Every built-in text passes its own rule in both languages.
        CHECK_FALSE(app::check_text_override(id, app::text(id, Language::de)));
        CHECK_FALSE(app::check_text_override(id, app::text(id, Language::en)));
    }
    CHECK(app::text_id_name(Text::bank_closed) == "bank_closed");
    CHECK_FALSE(app::parse_text_id("no_such_text"));

    // Captions: no longer than the longer built-in text (OPTIONEN = 8).
    CHECK_FALSE(app::check_text_override(Text::options, "SETTINGS"));
    CHECK(app::check_text_override(Text::options, "PREFERENCES")->find("the built-in text at most 8") !=
          std::string::npos);
    // Messages: the box (3 lines of 32 columns), any length below that.
    CHECK_FALSE(app::check_text_override(Text::bank_closed, "THE BANK IS SHUT TODAY. COME BACK TOMORROW AT NINE."));
    CHECK(app::check_text_override(Text::bank_closed, std::string(120, 'X') + " Y")->find("does not fit") !=
          std::string::npos);
    // Placeholders: only those the built-in text fills in.
    CHECK_FALSE(app::check_text_override(Text::mod_not_loaded, "%1: %2"));
    CHECK(*app::check_text_override(Text::mod_not_loaded, "%1 %3") ==
          "placeholder %3 is not filled in for this text (it has %1 %2)");
    CHECK(app::check_text_override(Text::ok, "%1")->find("it has none") != std::string::npos);

    app::set_text_overrides(Language::en, {{Text::ok, "JA"}});
    CHECK(app::text(Text::ok, Language::en) == "JA");
    CHECK(app::text(Text::ok, Language::de) == "OK");
    app::set_text_overrides(Language::en, {});
    CHECK(app::text(Text::ok, Language::en) == "OK");
}

TEST_CASE("remake texts: every text shown in a message box fits it", "[app][texts]") {
    // Texts shown through own_message / queue_own_text; a new one belongs here (and gets a fit rule in texts.cpp).
    for (const Text id : {Text::bank_closed,        Text::no_loan_slot,         Text::game_won,
                          Text::game_lost,          Text::game_lost_bankrupt,   Text::game_lost_year,
                          Text::game_lost_takeover, Text::load_failed,          Text::save_failed,
                          Text::slot_empty,         Text::classic_save_refused, Text::mods_later,
                          Text::mods_changed,       Text::mod_suspended,        Text::mod_cannot_start,
                          Text::mod_not_loaded,     Text::ghost_refused,        Text::monorail_start,
                          Text::picture_saved,      Text::picture_failed,       Text::not_implemented}) {
        INFO(app::text_id_name(id));
        CHECK(app::is_message_text(id));
        for (const Language lang : {Language::de, Language::en}) {
            CHECK(ui::message_text_fits(app::to_game_text(app::builtin_text(id, lang))));
        }
    }
}

TEST_CASE("game art: fonts, texts and sounds of mods follow the selection", "[app][mods][texts]") {
    const OverrideGuard guard;
    const fs::path root = test::unique_root("oa4-mod-texts-fonts");
    fs::remove_all(root);
    viewer::write_synthetic_data(root / "data");
    viewer::write_synthetic_mod(root / "mods" / "synthetic_art");  // ASC08L font, BEEP sound, en texts
    write(root / "mods" / "extra" / "mod.json",
          R"({"manifest":1,"id":"extra","name":"Extra","version":"1.0.0","authors":["OpenA4 tests"],)"
          R"("license":"CC0-1.0","game":"*"})");
    write(root / "mods" / "extra" / "texts" / "en.json",
          R"({"remake":{"ok":"JA","options":"MUCH TOO LONG"},"messages":{"PNAME.TXT/1":"MOD SPEAKER:"}})");
    write(root / "mods" / "extra" / "texts" / "de.json", R"({"remake":{"ok":"JO"}})");
    fs::create_directories(root / "mods" / "extra" / "music");
    const formats::PcmSound loop{.sample_rate = 22050, .channels = 1, .samples = std::vector<std::int16_t>(2205, 500)};
    formats::write_wav(root / "mods" / "extra" / "music" / "TRACK03.wav", loop);
    fs::create_directories(root / "empty");

    const viewer::DataSet set = viewer::DataSet::scan(root / "data");
    viewer::GameUiData ui(set);
    formats::MessageTable dial = viewer::load_messages(viewer::need_file(set, "DIALH.TXT"));
    formats::MessageTable pname = viewer::load_messages(viewer::need_file(set, "PNAME.TXT"));
    const formats::A4Fmt fmt_original = ui.fmt;
    const std::string title = ui.fmt.window(0).records.at(0).text;
    const std::string first_message = dial.at(0).text;
    const std::string speaker = pname.at(1).text;
    std::vector<formats::Sprite> sprites;
    app::GameArt art(set, ui.cache, sprites);
    art.attach_ui(ui.fonts, &ui.fmt, &dial, &pname);
    const ui::FmtFonts fonts = art.fonts();
    REQUIRE(fonts.asc08l != nullptr);
    REQUIRE(fonts.asc16l != nullptr);
    CHECK(fonts.asc08l != ui.fonts.asc08l);               // the art's own copy, replaced in place
    CHECK(art.set_text_language(Language::en) == false);  // nothing applied yet

    const app::GameMods mods(root / "mods", "en");
    art.apply_mods(&mods);
    CHECK(art.stats().fonts == 1);
    CHECK(fonts.asc08l->glyph(1)[0] == 0x42);  // the mod's boxes: row 0 of a cell has x 1 and x 6 set
    CHECK(art.fonts().asc08l == fonts.asc08l);
    CHECK(*fonts.asc16l->glyph(33).data() == *ui.fonts.asc16l->glyph(33).data());  // not replaced
    CHECK(ui.fmt.window(0).records.at(0).text == " MOD TITLE");
    CHECK(dial.at(0).text == "MOD MESSAGE");
    CHECK(pname.at(1).text == "MOD SPEAKER:");
    CHECK(app::text(Text::ok, Language::en) == "JA");
    CHECK(app::text(Text::ok, Language::de) == "JO");
    CHECK(app::text(Text::options, Language::en) == "OPTIONS");  // too long: rejected, the built-in text stays
    CHECK(art.rejected() >= 1);
    CHECK(art.mod_clip("BEEP.VOC"));
    CHECK_FALSE(art.mod_clip("NEWS.VOC"));
    REQUIRE(art.mod_music(2));
    CHECK(art.mod_music(2)->kind == content::SoundFileKind::wav);
    CHECK_FALSE(art.mod_music(1));
    const std::uint64_t generation = art.sound_generation();

    // German menu: the game texts of texts/de.json (none here), the remake's own texts of both stay.
    CHECK(art.set_text_language(Language::de));
    CHECK(ui.fmt.window(0).records.at(0).text == title);
    CHECK(dial.at(0).text == first_message);
    CHECK(art.set_text_language(Language::en));
    CHECK(dial.at(0).text == "MOD MESSAGE");

    // Classic (#87) loads no mod: everything is the original again.
    app::Settings classic;
    app::apply_classic_run(classic);
    const app::GameMods none(root / "mods", "en", classic.mods);
    art.apply_mods(&none);
    CHECK(art.sound_generation() != generation);
    CHECK(art.stats().layers == 0);
    CHECK(fonts.asc08l->glyph(1)[0] == ui.fonts.asc08l->glyph(1)[0]);
    CHECK(ui.fmt.window(0).records.at(0).text == title);
    CHECK(dial.at(0).text == first_message);
    CHECK(pname.at(1).text == speaker);
    CHECK(app::text(Text::ok, Language::en) == "OK");
    CHECK_FALSE(art.mod_clip("BEEP.VOC"));
    CHECK_FALSE(art.mod_music(2));
    CHECK(ui.fmt.windows().size() == fmt_original.windows().size());
}
