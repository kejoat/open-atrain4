// Mod display-effect presets (#441): strict validation, loading from a package, `--shader <mod>:<preset>` selection.
#include "oa4/mods/display_preset.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>

#include "mod_test_util.hpp"
#include "oa4/app/mod_effect.hpp"
#include "oa4/mods/mod_setup.hpp"
#include "oa4/render/display_effects.hpp"

namespace {

using namespace oa4;
constexpr std::array<std::string_view, 3> kEffects{"off", "crt", "crt-curved"};

}  // namespace

TEST_CASE("display preset: a valid file is read", "[mods][preset][i441]") {
    const auto r = mods::parse_display_preset(
        "soft", R"({"name":{"en":"Soft","de":"Weich"},"effect":"crt","strength":80,"scanlines":35,"mask":0})",
        kEffects);
    REQUIRE(r.preset);
    CHECK(r.preset->effect == "crt");
    CHECK(r.preset->strength == 80);
    CHECK(r.preset->scanlines == 35);
    CHECK(r.preset->mask == 0);
    CHECK_FALSE(r.preset->curvature.has_value());
    CHECK(r.preset->name.get("de") == "Weich");
}

TEST_CASE("display preset: errors are clear and unknown keys are rejected", "[mods][preset][i441]") {
    const auto bad = [](std::string_view json) { return mods::parse_display_preset("p", json, kEffects); };
    auto r = bad(R"({"effect":"crt","shader":"x"})");
    REQUIRE(r.problems.size() == 1);
    CHECK(r.problems[0].pointer == "/shader");
    CHECK(r.problems[0].message.find("unknown property") != std::string::npos);

    r = bad(R"({"effect":"neon"})");
    REQUIRE(r.problems.size() == 1);
    CHECK(r.problems[0].message.find("unknown effect 'neon' (known: off, crt, crt-curved)") != std::string::npos);

    r = bad(R"({"effect":"crt","scanlines":101})");
    CHECK(r.problems[0].message == "101 is outside 0..100");
    r = bad(R"({"effect":"crt","mask":"high"})");
    CHECK(r.problems[0].pointer == "/mask");
    r = bad(R"({"effect":"crt","vignette":2.5})");
    CHECK_FALSE(r.preset);
    r = bad(R"({"scanlines":10})");
    CHECK(r.problems[0].message.find("no \"effect\"") != std::string::npos);
    r = bad("{");
    CHECK(r.problems[0].message.find("not valid JSON") != std::string::npos);
    r = bad("[]");
    CHECK_FALSE(r.preset);
    r = bad(R"({"effect":"crt","name":{"fr":"x"}})");
    CHECK(r.problems[0].message.find("unknown language") != std::string::npos);
    CHECK_FALSE(mods::parse_display_preset("Bad Id", "{}", kEffects).preset);
}

TEST_CASE("display preset: ids and references", "[mods][preset][i441]") {
    CHECK(mods::is_valid_preset_id("soft-crt_2"));
    CHECK_FALSE(mods::is_valid_preset_id(""));
    CHECK_FALSE(mods::is_valid_preset_id("-x"));
    CHECK_FALSE(mods::is_valid_preset_id("A"));
    const auto ref = mods::parse_preset_ref("my_mod:soft-crt");
    REQUIRE(ref);
    CHECK(ref->mod == "my_mod");
    CHECK(ref->preset == "soft-crt");
    CHECK_FALSE(mods::parse_preset_ref("crt"));
    CHECK_FALSE(mods::parse_preset_ref("my_mod:"));
    CHECK_FALSE(mods::parse_preset_ref("Bad:crt"));
}

TEST_CASE("display preset: package check, listing and loading", "[mods][preset][i441]") {
    const test::ModTempDir dir("presets");
    const auto root = dir.path() / "pm";
    test::write_text(root / "mod.json", test::mod_json("pm"));
    test::write_text(root / "assets/display/presets/good.json", R"({"effect":"crt","strength":50})");
    test::write_text(root / "assets/display/presets/bad.json", R"({"effect":"crt","gloss":1})");
    test::write_text(root / "assets/display/presets/Wrong Name.json", "{}");
    test::write_text(root / "assets/display/presets/readme.txt", "x");
    const mods::Package p = mods::read_package(root, {});
    INFO(test::errors_text(p));
    REQUIRE(p.ok());
    const auto errors = mods::check_display_presets(p, kEffects);
    REQUIRE(errors.size() == 3);
    CHECK(errors[0].file == "assets/display/presets/Wrong Name.json");
    CHECK(errors[1].file == "assets/display/presets/bad.json /gloss");
    CHECK(errors[2].file == "assets/display/presets/readme.txt");
    CHECK(mods::list_display_presets(p) == std::vector<std::string>{"bad", "good"});
    CHECK(mods::load_display_preset(p, "good", kEffects).preset.has_value());
    const auto missing = mods::load_display_preset(p, "nope", kEffects);
    CHECK(missing.error.find("no display preset 'nope' (it ships: bad, good)") != std::string::npos);
    CHECK(mods::load_display_preset(p, "bad", kEffects).error.find("/gloss") != std::string::npos);
}

TEST_CASE("display preset: --shader <mod>:<preset> selection", "[mods][preset][app][i441]") {
    const test::ModTempDir dir("presets_sel");
    const auto mods_dir = dir.path() / "mods";
    const auto root = mods_dir / "pm";
    test::write_text(root / "mod.json", test::mod_json("pm"));
    test::write_text(root / "assets/display/presets/soft.json",
                     R"({"effect":"crt","strength":50,"scanlines":30,"vignette":10})");
    const mods::LoadedMods loaded(mods_dir, {});

    // A built-in name passes through untouched; mods are not needed.
    render::EffectSpec builtin;
    builtin.preset = "crt";
    CHECK(app::apply_mod_preset(builtin, nullptr, nullptr) == builtin);

    render::EffectSpec spec;
    spec.preset = "pm:soft";
    spec.vignette = 40;  // explicit start parameter wins over the preset
    std::string error;
    const auto out = app::apply_mod_preset(spec, &loaded, &error);
    INFO(error);
    REQUIRE(out);
    CHECK(out->preset == "crt");
    CHECK(out->strength == 50);
    CHECK(out->scanlines == 30);
    CHECK(out->vignette == 40);
    const auto effect = render::resolve_effect(*out, &error);
    REQUIRE(effect);
    CHECK(effect->enabled());
    CHECK(effect->scanlines == 0.3F);

    spec.preset = "pm:nope";
    CHECK_FALSE(app::apply_mod_preset(spec, &loaded, &error));
    CHECK(error.find("no display preset 'nope'") != std::string::npos);
    spec.preset = "other:soft";
    CHECK_FALSE(app::apply_mod_preset(spec, &loaded, &error));
    CHECK(error.find("not installed or not enabled") != std::string::npos);
    CHECK_FALSE(app::apply_mod_preset(spec, nullptr, &error));
    spec.preset = "pm:";
    CHECK_FALSE(app::apply_mod_preset(spec, &loaded, &error));
    CHECK(error.find("not a mod preset") != std::string::npos);
}
