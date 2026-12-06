// The D11 sample Lua mod "monthly subsidy" (tests/scripting/mods/monthly_subsidy, docs/modding/
// example-monthly-subsidy.md): read as a real package with its manifest, settings and texts, it pays on the 1st of a
// month while cash is low, shows its message, counts in oa4.storage and migrates saves of version 1.0.0.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../content/memory_layer.hpp"
#include "../sim/sim_test_util.hpp"
#include "oa4/mods/mod_texts.hpp"
#include "oa4/mods/package.hpp"
#include "oa4/mods/vfs_layer.hpp"
#include "oa4/scripting/lua_hooks.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4_test_paths.hpp"

using namespace oa4;

namespace {

constexpr std::string_view kId = "monthly_subsidy";

struct Sample {
    mods::Package package;
    content::Vfs vfs;
    mods::ModTexts texts;

    Sample() {
        package = mods::read_package(std::filesystem::path(OA4_SCRIPTING_MODS_DIR) / "monthly_subsidy", {});
        for (const auto& e : package.errors) {
            INFO(e.message);
        }
        REQUIRE(package.ok());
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
                const mods::ModText* text = t->mod_text(kId, key);
                return text == nullptr ? std::nullopt : std::optional<std::string>(text->utf8);
            },
            overrides);
    }
};

struct Run {
    std::string storage;
    std::vector<scripting::UiMessage> messages;
    std::int32_t cash = 0;
};

// New game from 1 April year 1 to 1 July 5:00 with the mod.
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
    out.storage = hooks.storage(kId);
    out.cash = sim.state().cash;
    CHECK(hooks.sandbox(kId)->error_count() == 0);
    return out;
}

}  // namespace

TEST_CASE("sample mod monthly subsidy: pays while cash is low, shows a message, counts in storage",
          "[scripting][api][sample]") {
    Sample sample;
    const mods::ModManifest& m = *sample.package.manifest;
    CHECK(m.id == kId);
    REQUIRE(m.api);
    CHECK(m.contents.scripts->sim == "scripts/main.lua");

    // Default threshold 1,000,000 (10 Mio DM): the start cash of 12.5 Mio units is far above it - nothing is paid.
    const Run rich = play(sample.info());
    CHECK(rich.messages.empty());
    CHECK(rich.storage == R"({"s:paid":0,"s:payments":0})");

    // Threshold above the cash: paid on 1 May, 1 June and 1 July.
    const Run poor = play(sample.info({{"threshold", std::int64_t{50'000'000}}, {"amount", std::int64_t{200'000}}}));
    REQUIRE(poor.messages.size() == 3);
    CHECK(poor.messages[0].text == "THE STATE PAYS YOU A SUBSIDY OF 2000000 DM.");
    CHECK(poor.storage == R"({"s:paid":600000,"s:payments":3})");
    CHECK(poor.cash - rich.cash >= 600'000);  // plus the deposit interest on the extra cash
}

TEST_CASE("sample mod monthly subsidy: a save of version 1.0.0 is migrated", "[scripting][api][sample]") {
    Sample sample;
    scripting::LuaModHooks hooks;
    REQUIRE(hooks.add_mod(sample.info()).ok());
    sim::GameState state;
    const std::vector<scripting::ModRecord> old{
        {.mod = std::string(kId), .version = "1.0.0", .storage = R"({"s:payments":2})", .rng = 5}};
    hooks.game_load(state, old, 1);
    CHECK(hooks.storage(kId) == R"({"s:paid":200000,"s:payments":2})");
    const std::vector<scripting::ModRecord> saved = hooks.game_save(state);
    REQUIRE(saved.size() == 1);
    CHECK(saved[0].version == "1.1.0");
    CHECK(saved[0].rng == 5);
}
