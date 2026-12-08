#include "oa4/editor_ui/choices.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <string_view>
#include <utility>

#include "oa4/editor/ground.hpp"
#include "oa4/editor/super_project_commands.hpp"
#include "oa4/editor/tower.hpp"
#include "oa4/editor_ui/plain.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/super_project.hpp"

namespace oa4::editor_ui {

namespace {

namespace tr = sim::transport;
namespace ct = sim::city;
using editor::MapCell;

struct Text {
    std::string_view de;
    std::string_view en;
};

std::string pick(const Text& t, Lang lang) {
    return std::string{lang == Lang::de ? t.de : t.en};
}

// Row direction a and track direction c of a station orientation (DS:0x47C6 / 0x47C2, transport.md 3.8.4a).
constexpr std::array<int, 4> kRowDirection{3, 5, 5, 3};
constexpr std::array<int, 4> kTrackDirection{1, 7, 3, 5};

MapCell step(const tr::Tables& tables, MapCell c, int dir, int n = 1) {
    for (int k = 0; k < n; ++k) {
        const tr::Cell p = tr::neighbour(tables, c.x, c.y, dir);
        c = {p.x, p.y};
    }
    return c;
}

// Subsidiary categories (DS:0x0C22; English edition string table 0x697fe, written out where it abbreviates).
constexpr std::array<Text, 21> kCategories{{
    {"Fabrik", "Factory"},
    {"Vergnügung", "Amusement"},
    {"Stadion", "Stadium"},
    {"Aquarium", "Aquarium"},
    {"Hotel", "Hotel"},
    {"Pension", "Bed & breakfast"},
    {"Motel", "Motel"},
    {"Kaufhaus", "Stores"},
    {"Restaurant", "Restaurant"},
    {"Golfclub", "Golf club"},
    {"Skistation", "Ski resort"},
    {"Jachthafen", "Marina"},
    {"Turm", "Tower"},
    {"Wahrzeichen", "Monuments"},
    {"Messehalle", "Exhibit hall"},
    {"Wohnungen", "Apartments"},
    {"Häuser", "Houses"},
    {"Villen", "Condos"},
    {"Bürohaus", "Medium building"},
    {"Hochhaus", "High building"},
    {"Wolkenkratzer", "Big building"},
}};

// Tool window titles (A4.FMT windows 40..54) for buildings without a category.
std::string tool_name(int tool, Lang lang) {
    switch (tool) {
        case 10:
            return pick({"Fabrik", "Factory"}, lang);
        case 11:
            return pick({"Vergnügung", "Amusement"}, lang);
        case 12:
            return pick({"Hotel", "Hotel"}, lang);
        case 13:
            return pick({"Kaufhaus", "Stores"}, lang);
        case 14:
            return pick({"Freizeit", "Leisure"}, lang);
        case 15:
            return pick({"Stadtpark / Wald / Kirche, Schule", "City park / woods / church, school"}, lang);
        case 16:
            return pick({"Wahrzeichen", "Monuments"}, lang);
        case 17:
            return pick({"Wohnungen", "Apartments"}, lang);
        case 18:
            return pick({"Bürohaus", "Lease building"}, lang);
        case ct::kAirportTool:
            return pick({"Flughafen", "Airport"}, lang);
        case ct::kPortTool:
            return pick({"Hafen", "Seaport"}, lang);
        default:
            return std::format("tool {}", tool);
    }
}

std::vector<editor::Command> paint_at(const editor::Brush& b, std::optional<std::int32_t> level = std::nullopt) {
    // The thumbnail map is flat (no stacks yet), so paint_commands needs no real map: an empty layer set is enough.
    static const tr::MapLayers blank{};
    return editor::paint_commands(b, blank, kThumbCell.x, kThumbCell.y, level);
}

}  // namespace

int find_choice(const std::vector<Choice>& choices, std::int32_t value) noexcept {
    for (std::size_t i = 0; i < choices.size(); ++i) {
        if (choices[i].value == value) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void hide_numbers(std::vector<Choice>& choices) noexcept {
    for (Choice& c : choices) {
        c.hint.clear();
    }
}

namespace {

Choice surface_choice(editor::Surface s, std::int32_t stage, Lang lang) {
    static const tr::MapLayers blank{};  // flat ground at level 3, like the thumbnail map
    Choice c;
    c.value = static_cast<std::int32_t>(s);
    c.name = surface_label(s, lang);
    c.tip = surface_hint(s, lang);
    c.hint = std::format("0x{:02X}", editor::surface_sprite(s));
    c.build = editor::surface_commands(blank, kThumbCell.x, kThumbCell.y, s, stage, {}).commands;
    return c;
}

}  // namespace

std::vector<Choice> ground_choices(Lang lang, std::int32_t forest_stage) {
    std::vector<Choice> out;
    for (const editor::Surface s : editor::kGroundSurfaces) {
        out.push_back(surface_choice(s, forest_stage, lang));
    }
    return out;
}

std::vector<Choice> forest_stage_choices(Lang lang) {
    std::vector<Choice> out;
    for (std::int32_t stage = 0; stage < 4; ++stage) {
        Choice c = surface_choice(editor::Surface::forest, stage, lang);
        c.value = stage;
        c.name = forest_stage_label(stage, lang);
        c.tip = stage < 3 ? pick({"Wächst im Spiel weiter.", "Keeps growing in the game."}, lang)
                          : pick({"Ausgewachsen.", "Fully grown."}, lang);
        c.hint = std::format("{} {}", lang == Lang::de ? "Stufe" : "stage", stage);
        out.push_back(std::move(c));
    }
    return out;
}

std::vector<Choice> town_choices(Lang lang, bool expert, std::int32_t storeys) {
    std::vector<Choice> out;
    for (const auto& [value, surface] :
         {std::pair{kTownHouses, editor::Surface::houses}, std::pair{kTownApartments, editor::Surface::apartments}}) {
        Choice c = surface_choice(surface, 3, lang);
        c.value = value;
        out.push_back(std::move(c));
    }
    for (Choice c : tower_choices(lang, storeys)) {
        const auto s = static_cast<std::uint8_t>(c.value);
        // Landmarks belong to the building tool (#69); the other non-town sprites are format-only.
        if (editor::is_landmark(s) || (!expert && s > 0x9F)) {
            continue;
        }
        c.tip =
            pick({"Hochhaus der Stadt; Stockwerke wie im Spiel.", "A town high-rise; storeys as in the game."}, lang);
        out.push_back(std::move(c));
    }
    return out;
}

std::string category_name(int category, Lang lang) {
    if (category < 0 || category >= static_cast<int>(kCategories.size())) {
        return std::format("{}", category);
    }
    return pick(kCategories[static_cast<std::size_t>(category)], lang);
}

std::vector<Choice> station_choices(const tr::Tables& tables, bool bus, Lang lang) {
    std::vector<Choice> out;
    for (std::int32_t type = 0; type < 8; ++type) {
        const auto o = static_cast<std::size_t>(type & 3);
        const bool large = type >= 4;
        Choice c;
        c.value = type;
        const Text kind =
            bus ? (large ? Text{"Große Haltestelle", "Large bus stop"} : Text{"Kleine Haltestelle", "Small bus stop"})
                : (large ? Text{"Großer Bahnhof (Stadt, auch hoch / tief)",
                                "Large station (city, also elevated / underground)"}
                         : Text{"Kleiner Bahnhof (Land)", "Small station (country)"});
        c.name = std::format("{}, {} {}", pick(kind, lang), lang == Lang::de ? "Drehung" : "rotation", o + 1);
        c.hint = std::format("{} {}", lang == Lang::de ? "Typ" : "type", type);
        // The track (bus stop: road) the tool needs beside the cursor, then the station itself.
        const int a = kRowDirection[o];
        const MapCell track = step(tables, kThumbCell, kTrackDirection[o]);
        if (bus) {
            c.build.emplace_back(editor::SimCommand{editor::track_drag_command(tables, tr::TrackTool::road, false,
                                                                               step(tables, track, (a + 4) & 7),
                                                                               step(tables, track, a), kThumbLevel)});
        } else {
            c.build.emplace_back(editor::SimCommand{editor::track_drag_command(
                tables, tr::TrackTool::rail, false, track, step(tables, track, a, 4), kThumbLevel)});
        }
        c.build.emplace_back(editor::SimCommand{editor::station_command(bus, type, false, kThumbCell, kThumbLevel)});
        out.push_back(std::move(c));
    }
    return out;
}

std::string direction_label(std::int32_t direction, Lang lang) {
    switch (direction) {
        case 1:
            return pick({"links oben", "upper left"}, lang);
        case 3:
            return pick({"links unten", "lower left"}, lang);
        case 5:
            return pick({"rechts unten", "lower right"}, lang);
        case 7:
            return pick({"rechts oben", "upper right"}, lang);
        default:
            return {};
    }
}

std::pair<float, float> direction_vector(std::int32_t direction) noexcept {
    switch (direction) {
        case 1:
            return {-1.0F, -0.5F};
        case 3:
            return {-1.0F, 0.5F};
        case 5:
            return {1.0F, 0.5F};
        case 7:
            return {1.0F, -0.5F};
        default:
            return {0.0F, 0.0F};
    }
}

std::vector<Choice> slope_choices(bool road, Lang lang) {
    std::vector<Choice> out;
    for (std::int32_t v = 1; v <= 4; ++v) {
        Choice c;
        c.value = v;
        c.arrow = 2 * v - 1;
        c.name = lang == Lang::de ? std::format("Rampe, steigt nach {}", direction_label(c.arrow, lang))
                                  : std::format("Slope rising to the {}", direction_label(c.arrow, lang));
        c.hint = std::format("{} {} ({} {})", lang == Lang::de ? "Variante" : "variant", v,
                             lang == Lang::de ? "Richtung" : "direction", c.arrow);
        c.build.emplace_back(editor::SimCommand{editor::slope_command(road, v, false, kThumbCell, kThumbLevel)});
        out.push_back(std::move(c));
    }
    return out;
}

std::vector<Choice> super_project_choices(const sim::transport::Tables& tables, Lang lang) {
    std::vector<Choice> out;
    for (std::int32_t project = 0; project < 2; ++project) {
        Choice c;
        c.value = project;
        c.name = project == 0 ? pick({"Hochgeschwindigkeitsbahn", "High-speed rail"}, lang)
                              : pick({"Schwebebahn", "Maglev"}, lang);
        c.hint = std::format("{} {}", lang == Lang::de ? "Projekt" : "project", project);
        c.tip = pick({"Eine Strecke quer über die Karte, die mit dem Bauschritt des Spiels entsteht.",
                      "A line across the map, built with the game's build step."},
                     lang);
        // The first cells of a line through the thumbnail cell (the same pick the tool uses).
        if (const auto p = tr::pick_through_cell(tables, 1, kThumbCell.x, kThumbCell.y)) {
            c.build.emplace_back(editor::SetSuperProject{
                .project = project, .flag = 1, .x = p->x, .y = p->y + tr::kReducedMapFirstRow, .state = 1, .cells = 3});
        }
        out.push_back(std::move(c));
    }
    return out;
}

std::vector<Choice> super_direction_choices(Lang lang) {
    std::vector<Choice> out;
    for (std::int32_t flag = 0; flag < 2; ++flag) {
        Choice c;
        c.value = flag;
        c.arrow = flag == 0 ? 3 : 5;
        c.name = lang == Lang::de ? std::format("Linie nach {}", direction_label(c.arrow, lang))
                                  : std::format("Line to the {}", direction_label(c.arrow, lang));
        c.hint = std::format("d = {}", c.arrow);
        c.tip = pick({"Die Linie läuft schräg über die Karte; die Vorschau zeigt den Verlauf.",
                      "The line runs diagonally across the map; the preview shows its course."},
                     lang);
        out.push_back(std::move(c));
    }
    return out;
}

std::vector<Choice> piece_choices(Lang lang) {
    std::vector<Choice> out;
    for (std::int32_t p = 0; p < 0xFF; ++p) {
        Choice c;
        c.value = p;
        c.name = std::format("{} {:02X}", lang == Lang::de ? "Gleisstück" : "Track piece", p);
        c.hint = std::format("0x{:02X}", p);
        c.build.emplace_back(
            editor::SetTrackPiece{.x = kThumbCell.x, .y = kThumbCell.y, .level = kThumbLevel, .sprite = p});
        out.push_back(std::move(c));
    }
    return out;
}

std::vector<Choice> tower_choices(Lang lang, std::int32_t storeys) {
    static constexpr std::array<std::int32_t, 13> kSprites{0x96, 0x97, 0x98, 0x99, 0x9A, 0x9B, 0x9C,
                                                           0x9D, 0x9E, 0x9F, 0xA0, 0xA1, 0xA7};
    std::vector<Choice> out;
    for (const std::int32_t s : kSprites) {
        Choice c;
        c.value = s;
        const int cat = editor::tower_category(static_cast<std::uint8_t>(s));
        c.name = cat >= 0 ? category_name(cat, lang) : pick({"Hochhaus (Sonderform)", "Tower (special)"}, lang);
        if (s >= 0x98 && s <= 0xA1) {
            c.name += std::format(" {}", (s - 0x98) % 5 + 1);
        }
        c.hint = std::format("0x{:02X}", s);
        const int n = editor::is_landmark(static_cast<std::uint8_t>(s)) ? (s == 0x96 ? 5 : 3) : storeys;
        c.build.emplace_back(editor::SetTower{
            .x = kThumbCell.x, .y = kThumbCell.y, .sprite = s, .built = n - 1, .target = n - 1, .growing = 1});
        out.push_back(std::move(c));
    }
    return out;
}

std::vector<ChoiceGroup> building_groups(const ct::City& city, editor::Strictness strictness, Lang lang) {
    using K = editor::Brush::Kind;
    std::vector<ChoiceGroup> out;

    // 1. The game's building tools (10..18, airport, port), landmarks included.
    ChoiceGroup player{.title = pick({"Spielergebäude", "Player buildings"}, lang), .choices = {}};
    for (const editor::BuildingChoice& b : editor::building_choices(city)) {
        Choice c;
        c.value = static_cast<std::int32_t>(player.choices.size());
        // The port's id 1 is no ski slope: the subsidiary category table knows only the ids of real buildings.
        const int cat = b.cls == ct::BuildingClass::port ? -1 : ct::building_category(b.id);
        c.name = cat >= 0 ? category_name(cat, lang) : tool_name(b.tool, lang);
        if (b.tool == 18) {
            c.name += std::format(" {}", b.variant + 1);
        }
        c.hint = std::format("{} {} / {}{}, id 0x{:02X}", lang == Lang::de ? "Werkzeug" : "tool", b.tool, b.variant,
                             b.tool == 18 ? std::format(" g{}", b.group) : std::string{}, b.id);
        c.brush.kind = K::building;
        c.brush.building = b;
        // Ponds and slopes first: the water projects and the ski resort only stand on such ground (#309).
        c.build = editor::site_commands(city, b, kThumbCell.x, kThumbCell.y);
        // The ski slope's top cell lies above the blank map's ground; the click on a real slope resolves to this level.
        const std::optional<std::int32_t> level =
            b.cls == ct::BuildingClass::ski ? std::optional{editor::site_level(b)} : std::nullopt;
        for (editor::Command& cmd : paint_at(c.brush, level)) {
            c.build.push_back(std::move(cmd));
        }
        player.choices.push_back(std::move(c));
    }
    // Same names get a running number so the tiles stay apart.
    std::vector<std::string> base;
    for (const Choice& c : player.choices) {
        base.push_back(c.name);
    }
    for (std::size_t i = 0; i < base.size(); ++i) {
        const auto same = std::ranges::count(base, base[i]);
        if (same > 1) {
            const auto k = std::count(base.begin(), base.begin() + static_cast<std::ptrdiff_t>(i), base[i]) + 1;
            player.choices[i].name += std::format(" ({})", k);
        }
    }
    out.push_back(std::move(player));

    // 2. Town high-rises as town growth leaves them: finished, not owned. Game rules: the sprites town growth starts
    // (0x98..0x9F) with their storey range; Format only also the other tower sprites of the shipped maps.
    ChoiceGroup town{.title = pick({"Stadtgebäude (Hochhäuser)", "Town buildings (high-rises)"}, lang), .choices = {}};
    for (Choice c : tower_choices(lang)) {
        const auto s = static_cast<std::uint8_t>(c.value);
        if (editor::is_landmark(s) || (strictness == editor::Strictness::game_rules && s > 0x9F)) {
            continue;
        }
        const editor::TowerStoreys range = editor::tower_storeys(city, s, strictness);
        c.brush.kind = K::tower;
        c.brush.sprite = c.value;
        c.brush.storeys = std::min(3, range.max);
        c.value = static_cast<std::int32_t>(town.choices.size());
        c.build = paint_at(c.brush);
        town.choices.push_back(std::move(c));
    }
    out.push_back(std::move(town));

    // 3. Factories, 4. material piles, 5. subsidiary entries.
    ChoiceGroup factories{.title = pick({"Fabriken", "Factories"}, lang), .choices = {}};
    for (const bool large : {false, true}) {
        Choice c;
        c.value = large ? 1 : 0;
        c.name = large ? pick({"Große Fabrik", "Large factory"}, lang) : pick({"Kleine Fabrik", "Small factory"}, lang);
        c.hint = large ? "0x3B" : "0x38";
        c.brush.kind = K::factory;
        c.brush.large = large;
        c.build = paint_at(c.brush);
        factories.choices.push_back(std::move(c));
    }
    out.push_back(std::move(factories));

    ChoiceGroup piles{.title = pick({"Materialhaufen", "Material piles"}, lang), .choices = {}};
    for (std::int32_t units = 1; units <= 4; ++units) {
        Choice c;
        c.value = units;
        c.name = lang == Lang::de ? std::format("Materialhaufen, {} Einheiten", units)
                                  : std::format("Material pile, {} units", units);
        c.hint = std::format("0x{:02X}", 0xFA + units);
        c.brush.kind = K::pile;
        c.brush.units = units;
        c.build = paint_at(c.brush);
        piles.choices.push_back(std::move(c));
    }
    out.push_back(std::move(piles));

    ChoiceGroup subs{.title = pick({"Filialeinträge", "Subsidiary entries"}, lang), .choices = {}};
    for (const bool remove : {false, true}) {
        for (std::int32_t cat = 0; cat < 21; ++cat) {
            Choice c;
            c.value = (remove ? 100 : 0) + cat;
            c.name =
                std::format("{}: {}", remove ? pick({"Entfernen", "Remove"}, lang) : pick({"Hinzufügen", "Add"}, lang),
                            category_name(cat, lang));
            c.hint = std::format("{} {}", lang == Lang::de ? "Kategorie" : "category", cat);
            c.brush.kind = remove ? K::subsidiary_remove : K::subsidiary_add;
            c.brush.category = cat;
            subs.choices.push_back(std::move(c));  // no picture: an entry changes no map cell
        }
    }
    out.push_back(std::move(subs));
    return out;
}

}  // namespace oa4::editor_ui
