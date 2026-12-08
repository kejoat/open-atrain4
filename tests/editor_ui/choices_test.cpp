// Named choices of the editor's tool panels (#67): every list maps its entries to the values the panels store, the
// names come in both languages, and the commands behind each picture build on a blank map (so the thumbnails show the
// real thing). With A4_TEST_EXE the building picker offers every player building of the game.
#include "oa4/editor_ui/choices.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <string>

#include "../sim/build_test_util.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor_ui/picture_list.hpp"
#include "oa4/editor_ui/preview.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/world/exe_tables.hpp"

using namespace oa4;
using editor_ui::Choice;
using editor_ui::Lang;

namespace {

editor::Tables test_tables() {
    editor::Tables t;
    t.transport = sim::test::make_build_tables();
    return t;
}

std::string env(const char* name) {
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

// Runs the choice's commands on `doc` in one transaction and rolls back; true when all were accepted.
bool builds(editor::Document& doc, const Choice& c) {
    doc.begin("choice");
    bool ok = true;
    for (const editor::Command& cmd : c.build) {
        const editor::Result r = doc.execute(cmd);
        INFO(c.name << ": " << r.message);
        ok = ok && r.ok();
    }
    doc.rollback();
    return ok;
}

}  // namespace

TEST_CASE("choices: station and bus-stop types map to their numbers and build on a blank map", "[editor_ui][choices]") {
    auto doc = editor::Document::create_blank(test_tables(), 1, "CHOICES");
    for (const bool bus : {false, true}) {
        const auto en = editor_ui::station_choices(doc->network().tables, bus, Lang::en);
        const auto de = editor_ui::station_choices(doc->network().tables, bus, Lang::de);
        REQUIRE(en.size() == 8);
        REQUIRE(de.size() == 8);
        for (std::int32_t type = 0; type < 8; ++type) {
            const auto i = static_cast<std::size_t>(editor_ui::find_choice(en, type));
            REQUIRE(i == static_cast<std::size_t>(type));
            CHECK(en[i].hint == "type " + std::to_string(type));
            CHECK(de[i].hint == "Typ " + std::to_string(type));
            CHECK(en[i].name.find(type < 4 ? "Small" : "Large") != std::string::npos);
            CHECK(de[i].name.find(type < 4 ? "Klein" : "Groß") != std::string::npos);
            CHECK(en[i].name.find("rotation " + std::to_string(type % 4 + 1)) != std::string::npos);
            // The last command is the station tool with this type; the whole list builds.
            const auto* sim = std::get_if<editor::SimCommand>(&en[i].build.back());
            REQUIRE(sim != nullptr);
            CHECK(std::get<sim::cmd::StationTool>(sim->command).type == type);
            CHECK(builds(*doc, en[i]));
        }
    }
    CHECK(editor_ui::find_choice(editor_ui::station_choices(doc->network().tables, false, Lang::en), 9) == -1);
}

TEST_CASE("choices: slopes, pieces and towers", "[editor_ui][choices]") {
    auto doc = editor::Document::create_blank(test_tables(), 1, "CHOICES");
    for (const bool road : {false, true}) {
        const auto slopes = editor_ui::slope_choices(road, Lang::en);
        REQUIRE(slopes.size() == 4);
        for (std::int32_t v = 1; v <= 4; ++v) {
            CHECK(editor_ui::find_choice(slopes, v) == v - 1);
            const Choice& c = slopes[static_cast<std::size_t>(v - 1)];
            // #93: an arrow picture and the direction in words; the raw number is only the hint.
            CHECK(c.arrow == 2 * v - 1);
            CHECK(c.name.find(editor_ui::direction_label(c.arrow, Lang::en)) != std::string::npos);
            CHECK(c.name.find(std::to_string(2 * v - 1)) == std::string::npos);
            CHECK(c.hint.find(std::to_string(2 * v - 1)) != std::string::npos);
        }
    }
    const auto pieces = editor_ui::piece_choices(Lang::de);
    CHECK(pieces.size() == 0xFF);
    CHECK(editor_ui::find_choice(pieces, 0x41) == 0x41);
    const auto towers = editor_ui::tower_choices(Lang::en);
    REQUIRE(towers.size() == 13);
    CHECK(towers[static_cast<std::size_t>(editor_ui::find_choice(towers, 0x96))].name == "Tower");
    CHECK(towers[static_cast<std::size_t>(editor_ui::find_choice(towers, 0x97))].name == "Monuments");
    CHECK(editor_ui::tower_choices(Lang::de)[1].name == "Wahrzeichen");
    for (const Choice& c : towers) {
        CHECK(builds(*doc, c));
    }
}

TEST_CASE("choices: the building picker groups", "[editor_ui][choices]") {
    auto doc = editor::Document::create_blank(test_tables(), 1, "CHOICES");
    using K = editor::Brush::Kind;
    for (const editor::Strictness s : {editor::Strictness::game_rules, editor::Strictness::format_only}) {
        const auto groups = editor_ui::building_groups(doc->city(), s, Lang::en);
        REQUIRE(groups.size() == 5);
        CHECK(groups[0].title == "Player buildings");
        // Town high-rises: no landmark; Game rules only the sprites town growth starts.
        for (const Choice& c : groups[1].choices) {
            CHECK(c.brush.kind == K::tower);
            CHECK(c.brush.sprite != 0x96);
            CHECK(c.brush.sprite != 0x97);
            if (s == editor::Strictness::game_rules) {
                CHECK(c.brush.sprite <= 0x9F);
            }
            CHECK(builds(*doc, c));
        }
        CHECK(groups[1].choices.size() == (s == editor::Strictness::game_rules ? 8U : 11U));
        REQUIRE(groups[2].choices.size() == 2);
        CHECK(groups[2].choices[1].brush.large);
        REQUIRE(groups[3].choices.size() == 4);
        CHECK(groups[3].choices[3].brush.units == 4);
        CHECK(groups[4].choices.size() == 42);
        CHECK(groups[4].choices[0].name == "Add: Factory");
    }
    CHECK(editor_ui::building_groups(doc->city(), editor::Strictness::game_rules, Lang::de)[4].choices[20].name ==
          "Hinzufügen: Wolkenkratzer");
    CHECK(editor_ui::category_name(13, Lang::en) == "Monuments");
}

TEST_CASE("choices: thumbnails leave the scratch map unchanged", "[editor_ui][choices]") {
    const editor_ui::PreviewSet set = editor_ui::make_preview_set();
    render::MapRenderer renderer(set.graphics, set.tables);
    const editor::Tables tables = test_tables();
    editor_ui::ThumbnailCache cache(tables, &renderer, set.palette);
    auto doc = editor::Document::create_blank(tables, 1, "CHOICES");
    const auto stations = editor_ui::station_choices(doc->network().tables, false, Lang::en);
    const editor_ui::Thumbnail a = cache.make(stations[1].build);
    const editor_ui::Thumbnail b = cache.make(stations[1].build);  // the first one was rolled back
    CHECK(a.w == b.w);
    CHECK(a.h == b.h);
    CHECK(a.pixels == b.pixels);
    CHECK(cache.make({}).empty());
}

TEST_CASE("choices: a raised-ground thumbnail has no solid black base", "[editor_ui][choices]") {
    const editor_ui::PreviewSet set = editor_ui::make_preview_set();
    render::MapRenderer renderer(set.graphics, set.tables);
    const editor::Tables tables = test_tables();
    editor_ui::ThumbnailCache cache(tables, &renderer, set.palette);
    const std::vector<editor::Command> build{
        editor::TerrainEdit{.tool = "set", .x = 40, .y = 40, .radius = 2, .height = 40}};  // #340
    const editor_ui::Thumbnail t = cache.make(build);
    // (the preview graphics draw no raised ground; with the real graphics the picture holds the green slope only)
    CHECK(std::ranges::none_of(t.pixels, [](std::int16_t v) { return v == 0; }));
}

TEST_CASE("real exe: the building picker offers every player building (A4_TEST_EXE)", "[editor_ui][choices][real]") {
    const std::string exe = env("A4_TEST_EXE");
    if (exe.empty()) {
        SKIP("A4_TEST_EXE not set");
    }
    const editor::Tables tables = editor::tables_from_game(world::read_exe_tables(formats::FileSource(exe)));
    auto doc = editor::Document::create_blank(tables, 1, "REAL");
    const auto groups = editor_ui::building_groups(doc->city(), editor::Strictness::game_rules, Lang::en);
    std::vector<int> tools;
    for (const Choice& c : groups[0].choices) {
        tools.push_back(c.brush.building.tool);
    }
    for (const int tool : {10, 11, 12, 13, 14, 15, 16, 17, 18}) {
        INFO("tool " << tool);
        CHECK(std::ranges::find(tools, tool) != tools.end());
    }
    // The landmarks are player buildings with their names.
    CHECK(std::ranges::any_of(groups[0].choices, [](const Choice& c) { return c.name == "Tower"; }));
    CHECK(std::ranges::any_of(groups[0].choices, [](const Choice& c) { return c.name == "Monuments"; }));
}

TEST_CASE("choices: direction arrows and the Super Project pictures", "[editor_ui][choices]") {
    CHECK(editor_ui::direction_label(1, Lang::en) == "upper left");
    CHECK(editor_ui::direction_label(3, Lang::de) == "links unten");
    CHECK(editor_ui::direction_label(5, Lang::en) == "lower right");
    CHECK(editor_ui::direction_label(7, Lang::de) == "rechts oben");
    CHECK(editor_ui::direction_label(2, Lang::en).empty());
    // The four diagonals point to four different screen corners; other values have no arrow.
    for (const int d : {1, 3, 5, 7}) {
        const auto [x, y] = editor_ui::direction_vector(d);
        CHECK(x != 0.0F);
        CHECK(y != 0.0F);
        CHECK((x < 0.0F) == (d == 1 || d == 3));
        CHECK((y < 0.0F) == (d == 1 || d == 7));
    }
    CHECK(editor_ui::direction_vector(0) == std::pair<float, float>{0.0F, 0.0F});

    auto doc = editor::Document::create_blank(test_tables(), 1, "SUPER");
    const auto projects = editor_ui::super_project_choices(doc->network().tables, Lang::de);
    REQUIRE(projects.size() == 2);
    CHECK(projects[0].name == "Hochgeschwindigkeitsbahn");
    CHECK(projects[1].name == "Schwebebahn");
    CHECK(editor_ui::find_choice(projects, 1) == 1);
    for (const Choice& c : projects) {
        CHECK_FALSE(c.build.empty());
        CHECK(builds(*doc, c));
    }
    const auto dirs = editor_ui::super_direction_choices(Lang::en);
    REQUIRE(dirs.size() == 2);
    CHECK(dirs[0].arrow == 3);
    CHECK(dirs[1].arrow == 5);
    CHECK(dirs[0].name == "Line to the lower left");
    CHECK(dirs[1].name.find("Linie") == std::string::npos);
    CHECK(editor_ui::find_choice(dirs, 1) == 1);
}

TEST_CASE("real exe: ski resort and marina are listed once per variant and can be placed (#309)",
          "[editor_ui][choices][real]") {
    const std::string exe = env("A4_TEST_EXE");
    if (exe.empty()) {
        SKIP("A4_TEST_EXE not set");
    }
    const editor::Tables tables = editor::tables_from_game(world::read_exe_tables(formats::FileSource(exe)));
    auto doc = editor::Document::create_blank(tables, 1, "REAL");
    const auto groups = editor_ui::building_groups(doc->city(), editor::Strictness::game_rules, Lang::en);
    // Every tile has its own name; two ski slopes, one marina, one aquarium, one port.
    std::vector<std::string> names;
    int ski = 0;
    int marina = 0;
    for (const Choice& c : groups[0].choices) {
        CHECK(std::ranges::count(names, c.name) == 0);
        names.push_back(c.name);
        ski += c.name.starts_with("Ski resort") ? 1 : 0;
        marina += c.name.starts_with("Marina") ? 1 : 0;
    }
    CHECK(ski == 2);
    CHECK(marina == 1);
    CHECK(std::ranges::any_of(groups[0].choices, [](const Choice& c) { return c.name == "Seaport"; }));
    // The site the picture is made on accepts the building through the editor's own click path.
    int placed = 0;
    for (const Choice& c : groups[0].choices) {
        const editor::BuildingChoice& b = c.brush.building;
        if (b.cls != sim::city::BuildingClass::ski && b.cls != sim::city::BuildingClass::water_small &&
            b.cls != sim::city::BuildingClass::water_large && b.cls != sim::city::BuildingClass::port) {
            continue;
        }
        INFO(c.name);
        REQUIRE_FALSE(c.build.empty());
        CHECK(builds(*doc, c));
        doc->begin("site");
        for (const editor::Command& cmd : editor::site_commands(doc->city(), b, 20, 40)) {
            REQUIRE(doc->execute(cmd).ok());
        }
        for (const editor::Command& cmd : editor::paint_commands(c.brush, doc->map(), 20, 40, std::nullopt)) {
            const editor::Result r = doc->execute(cmd);
            INFO(r.message);
            CHECK(r.ok());
            placed += r.ok() ? 1 : 0;
        }
        doc->rollback();
    }
    CHECK(placed == 5);
}
