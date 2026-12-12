// The sample mods in examples/mods (M8.15, D11), read as real packages (folder and zip): "cheap_stations" (data mod:
// rule patch + own texts) and "loyalty_bonus" (Lua mod: event handler, storage, settings, message, migrate).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../content/memory_layer.hpp"
#include "../sim/sim_test_util.hpp"
#include "../test_tmp.hpp"
#include "oa4/mods/art_check.hpp"
#include "oa4/mods/display_preset.hpp"
#include "oa4/mods/mod_texts.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/mods/resolver.hpp"
#include "oa4/mods/rule_patch.hpp"
#include "oa4/mods/vfs_layer.hpp"
#include "oa4/mods/zip_writer.hpp"
#include "oa4/render/display_effects.hpp"
#include "oa4/scripting/lua_hooks.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/tables.hpp"
#include "oa4_test_paths.hpp"

using namespace oa4;
namespace fs = std::filesystem;

namespace {

mods::Package read_example(std::string_view name) {
    mods::Package p = mods::read_package(fs::path(OA4_EXAMPLE_MODS_DIR) / name, {});
    for (const auto& e : p.errors) {
        INFO(e.message);
    }
    REQUIRE(p.ok());
    return p;
}

// Packs the folder's files into a zip file and reads it back: the shape players install. The zip goes to disk because
// the game (and the rule patcher) read packages from their location.
mods::Package as_zip(const mods::Package& folder) {
    std::vector<mods::ZipFile> entries;
    for (const mods::PackageFile& f : folder.files) {
        mods::ZipFile z{.path = f.path, .data = {}};
        REQUIRE_FALSE(mods::read_package_file(folder, f.path, z.data));
        entries.push_back(std::move(z));
    }
    const fs::path dir = test::unique_root("example-zip", fs::current_path());
    fs::create_directories(dir);
    const fs::path file = dir / (folder.manifest->id + ".zip");
    const auto error = mods::write_zip(file, entries);
    INFO(error.value_or(""));
    REQUIRE_FALSE(error.has_value());
    mods::Package zip = mods::read_package(file, {});
    for (const auto& e : zip.errors) {
        INFO(e.message);
    }
    REQUIRE(zip.ok());
    return zip;
}
}  // namespace

TEST_CASE("sample mod cheap_stations: valid as folder and zip, patches the upkeep, texts in de and en",
          "[mods][sample]") {
    const mods::Package folder = read_example("cheap_stations");
    const mods::Package zip = as_zip(folder);
    CHECK(zip.hash == folder.hash);
    CHECK(folder.manifest->id == "cheap_stations");

    for (const mods::Package* pkg : {&folder, &zip}) {
        const std::vector<const mods::Package*> available{pkg};
        const mods::Resolution resolution = mods::resolve(available, mods::ResolveRequest{});
        REQUIRE(resolution.load_order.size() == 1);

        const sim::transport::Tables transport;
        const sim::city::CityTables city;
        sim::RuleSet rules = sim::RuleSet::vanilla(&transport, &city);
        const sim::RuleOptions options;
        const std::string vanilla_hash = rules.hash(options);
        CHECK(rules.get("economy.upkeep.station.small") == 3);

        const mods::RulePatchReport report = mods::apply_rule_patches(rules, resolution.load_order);
        CHECK(report.clean());
        CHECK(report.files_applied == 1);
        CHECK(report.keys_set == 3);
        CHECK(rules.get("economy.upkeep.station.small") == 1);
        CHECK(rules.get("economy.upkeep.station.large") == 2);
        CHECK(rules.get("economy.upkeep.station.extra") == 1);
        const sim::RuleParams params = rules.params();
        CHECK(params.upkeep_station_small == 1);
        CHECK(params.upkeep_station_large == 2);
        CHECK(rules.hash(options) != vanilla_hash);

        content::Vfs vfs;
        vfs.mount(std::make_shared<test::MemoryLayer>("base"));
        vfs.mount(std::make_shared<mods::PackageLayer>(*pkg));
        for (const char* lang : {"en", "de"}) {
            const mods::ModTexts texts = mods::ModTexts::load(vfs, lang);
            CHECK(texts.rejections().empty());
            const mods::ModText* about = texts.mod_text("cheap_stations", "about");
            REQUIRE(about != nullptr);
            CHECK_FALSE(about->utf8.empty());
        }
    }
}

namespace {

constexpr std::string_view kBonus = "loyalty_bonus";

struct BonusSample {
    mods::Package package = read_example("loyalty_bonus");
    content::Vfs vfs;
    mods::ModTexts texts;

    BonusSample() {
        vfs.mount(std::make_shared<test::MemoryLayer>("base"));
        vfs.mount(std::make_shared<mods::PackageLayer>(package));
        texts = mods::ModTexts::load(vfs, "en");
        CHECK(texts.rejections().empty());
    }

    scripting::ModInfo info(const std::vector<std::pair<std::string, scripting::SettingValue>>& overrides = {}) {
        const mods::Package* pkg = &package;
        const mods::ModTexts* t = &texts;
        return scripting::make_mod_info(
            *package.manifest,
            [pkg](std::string_view path) -> std::optional<std::string> {
                std::vector<std::uint8_t> bytes;
                if (mods::read_package_file(*pkg, path, bytes)) {
                    return std::nullopt;
                }
                return std::string(bytes.begin(), bytes.end());
            },
            [t](std::string_view key) -> std::optional<std::string> {
                const mods::ModText* text = t->mod_text(kBonus, key);
                return text == nullptr ? std::nullopt : std::optional<std::string>(text->utf8);
            },
            overrides);
    }
};

struct Run {
    std::string storage;
    std::vector<scripting::UiMessage> messages;
    std::int64_t cash = 0;
};

// A new game from 1 April year 1 to 1 July 5:00 with the mod (month events on 1 May, 1 June and 1 July).
Run play(scripting::ModInfo info) {
    sim::test::CountingWorld world;
    world.row_value = 7812;
    sim::GameState state;
    state.land_sum = 128 * 7812;
    sim::Events events;
    sim::economy::start_new_game(state, world, events, {});
    scripting::LuaModHooks hooks;
    const scripting::CallResult r = hooks.add_mod(std::move(info));
    INFO(r.message);
    REQUIRE(r.ok());
    hooks.game_init(state, 2026);
    sim::Simulation sim{state, world};
    sim.set_hooks(&hooks);
    Run out;
    while (!(sim.state().month == 7 && sim.state().day == 1 && sim.state().hour == 5)) {
        REQUIRE(sim.tick() == sim::Outcome::running);
        for (scripting::UiMessage& m : hooks.take_ui_messages()) {
            out.messages.push_back(std::move(m));
        }
    }
    out.storage = hooks.storage(kBonus);
    out.cash = sim.state().cash;
    CHECK(hooks.sandbox(kBonus)->error_count() == 0);
    return out;
}

}  // namespace

TEST_CASE("sample mod loyalty_bonus: valid as folder and zip; pays every N months with a message and storage",
          "[scripting][sample]") {
    BonusSample sample;
    CHECK(as_zip(sample.package).hash == sample.package.hash);
    REQUIRE(sample.package.manifest->api);

    // Every month: 1 May, 1 June, 1 July.
    const Run monthly = play(sample.info({{"interval", std::int64_t{1}}, {"bonus", std::int64_t{200'000}}}));
    REQUIRE(monthly.messages.size() == 3);
    CHECK(monthly.messages[0].text == "LOYALTY BONUS OF 2000000 DM PAID. TOTAL SO FAR: 2000000 DM.");
    CHECK(monthly.messages[2].text == "LOYALTY BONUS OF 2000000 DM PAID. TOTAL SO FAR: 6000000 DM.");
    CHECK(monthly.storage == R"({"s:months":3,"s:paid":600000})");

    // Every second month: only the 2nd month event pays; the counter still counts all three.
    const Run second = play(sample.info({{"interval", std::int64_t{2}}, {"bonus", std::int64_t{200'000}}}));
    CHECK(second.messages.size() == 1);
    CHECK(second.storage == R"({"s:months":3,"s:paid":200000})");
    CHECK(monthly.cash - second.cash >= 400'000);  // two more payments (plus a little deposit interest)
}

TEST_CASE("sample mod loyalty_bonus: a save of version 1.0.0 is migrated", "[scripting][sample]") {
    BonusSample sample;
    scripting::LuaModHooks hooks;
    REQUIRE(hooks.add_mod(sample.info()).ok());
    sim::GameState state;
    const std::vector<scripting::ModRecord> old{
        {.mod = std::string(kBonus), .version = "1.0.0", .storage = R"({"s:count":2})", .rng = 5}};
    hooks.game_load(state, old, 1);
    // Defaults: interval 3, bonus 100000.
    CHECK(hooks.storage(kBonus) == R"({"s:months":6,"s:paid":200000})");
    const std::vector<scripting::ModRecord> saved = hooks.game_save(state);
    REQUIRE(saved.size() == 1);
    CHECK(saved[0].version == "1.1.0");
}

TEST_CASE("sample mod hd_colours: valid package, its true-colour HD sprite passes the art check",
          "[mods][sample][hd]") {
    const mods::Package folder = read_example("hd_colours");
    CHECK(folder.manifest->id == "hd_colours");
    const mods::Package zip = as_zip(folder);
    CHECK(zip.hash == folder.hash);
    for (const mods::Package* pkg : {&folder, &zip}) {
        const std::vector<mods::PackageError> errors = mods::check_hd_art(*pkg);
        for (const auto& e : errors) {
            INFO(e.to_string());
        }
        CHECK(errors.empty());
        const auto sprite = std::ranges::count_if(
            pkg->files, [](const mods::PackageFile& f) { return f.path == "hd/2x/sprites/T01.X32/0.png"; });
        CHECK(sprite == 1);
    }
}

TEST_CASE("sample mod display_presets: valid package, both presets pass the preset check", "[mods][sample][i441]") {
    const mods::Package folder = read_example("display_presets");
    const mods::Package zip = as_zip(folder);
    CHECK(zip.hash == folder.hash);
    for (const mods::Package* pkg : {&folder, &zip}) {
        CHECK(mods::check_display_presets(*pkg, render::preset_names()).empty());
        CHECK(mods::list_display_presets(*pkg) == std::vector<std::string>{"night-glass", "soft-crt"});
        for (const std::string& id : mods::list_display_presets(*pkg)) {
            const auto loaded = mods::load_display_preset(*pkg, id, render::preset_names());
            CHECK(loaded.preset.has_value());
        }
    }
}
