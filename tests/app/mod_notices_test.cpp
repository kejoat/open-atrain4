// Mod problems the player is told about (roadmap M8.12, owner decision D5): the message box texts (de/en) name the
// mod (id, version, file) and the reason; a running game reports a suspended mod once and a sim script that cannot
// start; installed mods that cannot load are listed; the crash report's app info lists the game's mods. Own
// synthetic data only (no game data).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "oa4/app/game_mods.hpp"
#include "oa4/app/session.hpp"
#include "oa4/save/save_set.hpp"

namespace {

namespace fs = std::filesystem;
using namespace oa4;
using app::Language;
using app::ModNotice;
using app::ModNoticeKind;

fs::path temp_dir(const char* name) {
    const fs::path dir = oa4::test::unique_root("oa4-mod-notices-test") / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void write_text(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
}

// A map folder MAP01 with zeroed layers and a valid start date.
fs::path write_map(const fs::path& root) {
    save::SaveSet set(save::SetKind::map);
    save::AvImage av = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
    av.state.year = 1;
    av.state.month = 4;
    av.state.day = 1;
    av.state.weekday = 1;
    av.state.stammkapital = 4000;
    set.set_av(av, save::AvWriteMode::preserve);
    const fs::path folder = root / "MAP01";
    save::IoReport report;
    set.write(folder, save::WriteKind::map_folder, report);
    REQUIRE(report.ok());
    return folder;
}

void write_lua_mod(const fs::path& mods, const std::string& id, const std::string& script,
                   const std::string& extra = {}) {
    write_text(mods / id / "mod.json", R"({"manifest": 1, "id": ")" + id +
                                           R"(", "name": "Test", "version": "1.0.0",)"
                                           R"( "authors": ["Test"], "license": "CC0-1.0", "game": "*", "api": "1.0",)" +
                                           extra + R"( "contents": {"scripts": {"sim": "scripts/main.lua"}}})");
    write_text(mods / id / "scripts" / "main.lua", script);
}

ModNotice suspended(scripting::SuspendCause cause) {
    return {.kind = ModNoticeKind::suspended,
            .id = "demo",
            .version = "1.2.0",
            .file = "demo.zip",
            .cause = cause,
            .hook = "time.month",
            .reason = "scripts/main.lua:4: boom",
            .errors = 3};
}

}  // namespace

TEST_CASE("mod notices: message box texts in German and English", "[app][mods][errors]") {
    using scripting::SuspendCause;
    CHECK(app::mod_notice_text(suspended(SuspendCause::errors), Language::de) ==
          "MOD DEMO 1.2.0 (DEMO.ZIP) ANGEHALTEN: 3 SKRIPTFEHLER, ZULETZT IN TIME.MONTH. DETAILS IM LOG.");
    CHECK(app::mod_notice_text(suspended(SuspendCause::errors), Language::en) ==
          "MOD DEMO 1.2.0 (DEMO.ZIP) SUSPENDED: 3 SCRIPT ERRORS, LAST IN TIME.MONTH. DETAILS IN THE LOG.");
    CHECK(app::mod_notice_text(suspended(SuspendCause::budget), Language::de) ==
          "MOD DEMO 1.2.0 (DEMO.ZIP) ANGEHALTEN: RECHENZEIT hBERSCHRITTEN IN TIME.MONTH. DETAILS IM LOG.");
    CHECK(app::mod_notice_text(suspended(SuspendCause::memory), Language::en) ==
          "MOD DEMO 1.2.0 (DEMO.ZIP) SUSPENDED: MEMORY CAP EXCEEDED IN TIME.MONTH. DETAILS IN THE LOG.");
    ModNotice start = suspended(SuspendCause::errors);
    start.kind = ModNoticeKind::cannot_start;
    start.reason = "scripts/main.lua:1: unexpected symbol";
    CHECK(app::mod_notice_text(start, Language::en) ==
          "MOD DEMO 1.2.0 (DEMO.ZIP) CANNOT START: SCRIPTS/MAIN.LUA:1: UNEXPECTED SYMBOL");
    start.reason = "100%1 %2";  // placeholders inside a value stay as they are
    CHECK(app::mod_notice_text(start, Language::en) == "MOD DEMO 1.2.0 (DEMO.ZIP) CANNOT START: 100%1 %2");
    ModNotice missing{.kind = ModNoticeKind::not_loaded,
                      .id = "addon",
                      .version = "",
                      .file = "",
                      .cause = SuspendCause::errors,
                      .hook = {},
                      .reason = "missing dependency\nforged line",
                      .errors = 0};
    CHECK(app::mod_notice_text(missing, Language::de) == "MOD ADDON NICHT GELADEN: MISSING DEPENDENCY\\X0AFORGED LINE");
}

TEST_CASE("mod notices: a suspended mod and a script that cannot start are reported once", "[app][mods][errors]") {
    const fs::path root = temp_dir("session");
    const fs::path map = write_map(root);
    const fs::path mods_dir = root / "mods";
    write_lua_mod(mods_dir, "failing", R"(
oa4.on("time.hour", function(ev) if ev.hour >= 2 then error("broken at " .. ev.hour) end end)
)");
    write_lua_mod(mods_dir, "broken", "this is not lua");
    const app::GameMods mods(mods_dir);
    auto s = app::GameSession::new_game(map, 1, nullptr, {}, {}, &mods);

    std::vector<ModNotice> notices = s->take_mod_notices();
    REQUIRE(notices.size() == 1);
    CHECK(notices[0].kind == ModNoticeKind::cannot_start);
    CHECK(notices[0].id == "broken");
    CHECK(notices[0].version == "1.0.0");
    CHECK(notices[0].file == "broken");
    CHECK(notices[0].reason.find("main.lua") != std::string::npos);
    CHECK(s->take_mod_notices().empty());

    while (s->state().hour < 6) {
        REQUIRE(s->tick() == sim::Outcome::running);
    }
    notices = s->take_mod_notices();
    REQUIRE(notices.size() == 1);
    CHECK(notices[0].kind == ModNoticeKind::suspended);
    CHECK(notices[0].id == "failing");
    CHECK(notices[0].file == "failing");
    CHECK(notices[0].cause == scripting::SuspendCause::errors);
    CHECK(notices[0].errors == 3);
    CHECK(notices[0].hook == "time.hour");
    CHECK(s->take_mod_notices().empty());

    // The crash report's app info names the game's mods with their state.
    const std::vector<std::pair<std::string, std::string>> info = app::mods_crash_info();
    REQUIRE(info.size() == 2);
    CHECK(info[0].first == "mods.active[1]");
    CHECK(info[0].second.starts_with("broken 1.0.0 sha256:"));
    CHECK(info[0].second.ends_with("(data only)"));  // its script never started
    CHECK(info[1].second.starts_with("failing 1.0.0 sha256:"));
    CHECK(info[1].second.find("(suspended: 3 script errors") != std::string::npos);
    s.reset();
    CHECK(app::mods_crash_info().empty());
}

TEST_CASE("mod notices: the game runs the ui scripts; their messages, commands and suspensions reach the player",
          "[app][mods][errors][ui]") {
    const fs::path root = temp_dir("ui");
    const fs::path map = write_map(root);
    const fs::path mods_dir = root / "mods";
    const auto write_ui_mod = [&mods_dir](const std::string& id, const std::string& script) {
        write_text(mods_dir / id / "mod.json",
                   R"({"manifest": 1, "id": ")" + id +
                       R"(", "name": "Test", "version": "1.0.0", "authors": ["Test"], "license": "CC0-1.0",)"
                       R"( "game": "*", "api": "1.0", "contents": {"scripts": {"ui": "scripts/ui.lua"}}})");
        write_text(mods_dir / id / "scripts" / "ui.lua", script);
        write_text(mods_dir / id / "texts" / "en.json", R"({"mod": {"opened": "OPENED %1"}})");
    };
    write_ui_mod("greeter", R"(
oa4.on("ui.screen_opened", function(ev)
  oa4.ui.message("opened", ev.name)
  oa4.commands.set_speed{speed = 20}
end)
)");
    write_ui_mod("grumpy", R"(oa4.on("ui.window_opened", function(ev) error("no " .. ev.name) end))");
    write_ui_mod("broken_ui", "this is not lua");
    const app::GameMods mods(mods_dir);
    auto s = app::GameSession::new_game(map, 1, nullptr, {}, {}, &mods);
    REQUIRE(s->mods() != nullptr);
    REQUIRE(s->mods()->ui() != nullptr);
    CHECK(s->mods()->ui()->mod_count() == 2);

    std::vector<ModNotice> notices = s->take_mod_notices();
    REQUIRE(notices.size() == 1);
    CHECK(notices[0].kind == ModNoticeKind::cannot_start);
    CHECK(notices[0].id == "broken_ui");
    CHECK(notices[0].file == "broken_ui");

    // The map screen opens: the message box text and the player command (run at the next tick's step 6).
    s->notify_mod_ui(scripting::UiEvent::screen_opened, "map");
    const std::vector<scripting::UiMessage> messages = s->take_mod_messages();
    REQUIRE(messages.size() == 1);
    CHECK(messages[0].mod == "greeter");
    CHECK(messages[0].text == "OPENED map");
    CHECK(s->simulation().pending_commands() == 1);

    // Three errors suspend the ui script for the session, with one notice that names it.
    for (int i = 0; i < 3; ++i) {
        s->notify_mod_ui(scripting::UiEvent::window_opened, "bank");
    }
    notices = s->take_mod_notices();
    REQUIRE(notices.size() == 1);
    CHECK(notices[0].kind == ModNoticeKind::suspended);
    CHECK(notices[0].id == "grumpy");
    CHECK(notices[0].file == "grumpy");
    CHECK(notices[0].hook == "ui.window_opened");
    CHECK(notices[0].errors == 3);
    CHECK(app::mod_notice_text(notices[0], Language::en).find("GRUMPY") != std::string::npos);
    s->notify_mod_ui(scripting::UiEvent::window_opened, "bank");
    CHECK(s->take_mod_notices().empty());

    // The crash report lists the ui scripts with their state.
    bool listed = false;
    for (const auto& [key, value] : app::mods_crash_info()) {
        listed = listed || (key.starts_with("mods.ui[") && value.starts_with("grumpy 1.0.0 (suspended"));
    }
    CHECK(listed);
}

TEST_CASE("mod notices: installed mods that cannot load", "[app][mods][errors]") {
    const fs::path mods_dir = temp_dir("problems") / "mods";
    write_lua_mod(mods_dir, "fine", "");
    write_lua_mod(mods_dir, "needy", "", R"( "dependencies": {"base_lib": ">=1.2.0"},)");
    write_text(mods_dir / "bad_id" / "mod.json",
               R"({"manifest": 1, "id": "Bad Id", "name": "Bad", "version": "1.0.0", "authors": ["T"],)"
               R"( "license": "CC0-1.0", "game": "*"})");
    const app::GameMods mods(mods_dir, "en", app::ModChoices{});
    const std::vector<ModNotice> problems = mods.load_problems();
    INFO(problems.size());
    REQUIRE(problems.size() == 2);
    CHECK(problems[0].kind == ModNoticeKind::not_loaded);
    CHECK(problems[0].file == "bad_id");
    CHECK(problems[0].reason.find("/id") != std::string::npos);  // the JSON pointer of the validation error
    CHECK(problems[1].id == "needy");
    CHECK(problems[1].version == "1.0.0");
    CHECK(problems[1].file == "needy");
    CHECK(problems[1].reason.find("base_lib") != std::string::npos);
    CHECK(app::GameMods{}.load_problems().empty());
}
