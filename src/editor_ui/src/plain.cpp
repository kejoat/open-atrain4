#include "oa4/editor_ui/plain.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

namespace oa4::editor_ui {

namespace {

using editor::CellKind;
using editor::Surface;
using sim::cmd::Reason;

struct Text {
    std::string_view de;
    std::string_view en;
};

std::string say(const Text& t, Lang lang) {
    return std::string{lang == Lang::de ? t.de : t.en};
}

bool has(const std::string& s, std::string_view part) {
    return s.find(part) != std::string::npos;
}

// The building tool's status codes (transport.md 3.8.5b).
std::string building_code(int code, Lang lang) {
    switch (code) {
        case -1:
            return say({"Braucht Wasser am Ufer.", "Needs water at the shore."}, lang);
        case -3:
        case -4:
        case -80:
            return say({"Platz nicht frei oder nicht bebaubar.", "The cells are not free or not buildable."}, lang);
        case -6:
            return say({"Keine passende Ebene.", "No fitting level."}, lang);
        case -10:
        case -12:
        case -13:
            return say({"Der Hang passt nicht.", "The slope does not fit."}, lang);
        case -14:
            return say({"Es gibt schon einen Flughafen.", "There is already an airport."}, lang);
        case -15:
            return say({"Alle Häfen sind vergeben.", "All ports are taken."}, lang);
        case -20:
            return say({"Zu hoch für diese Stelle.", "Too high for this place."}, lang);
        default:
            return say({"Das Gebäude passt hier nicht hin.", "The building does not fit here."}, lang);
    }
}

// Sim refusals of the game's tools (execute.hpp Reason), in free mode (no money involved).
std::string sim_reason(const editor::Result& r, Lang lang) {
    switch (r.sim.reason) {
        case Reason::building_refused:
            return building_code(r.sim.code, lang);
        case Reason::cell_occupied:
            return say({"Platz belegt. Erst abreißen.", "The place is occupied. Demolish first."}, lang);
        case Reason::slope_or_switch:
            return say({"Nicht auf einer Rampe, Weiche oder Kreuzung.", "Not on a slope, switch or crossing."}, lang);
        case Reason::no_track:
            return say({"Hier liegt kein Gleis.", "There is no track here."}, lang);
        case Reason::wrong_piece:
            return say({"Hier liegt kein passendes Gleis.", "No fitting track here."}, lang);
        case Reason::start_refused:
            return say({"Hier kann der Bau nicht beginnen.", "Building cannot start here."}, lang);
        case Reason::layout_failed:
            return say({"So lässt sich die Strecke nicht bauen.", "The line cannot be built this way."}, lang);
        case Reason::catalogue_full:
            return say({"Kartenspeicher voll.", "The map's catalogue is full."}, lang);
        case Reason::no_vehicle:
            return say({"Hier ist kein Fahrzeug.", "No vehicle here."}, lang);
        case Reason::slot_occupied:
            return say({"Dieses Fahrzeug steht schon auf der Karte.", "This vehicle is already on the map."}, lang);
        case Reason::slot_empty:
            return say({"Erst ein Fahrzeug wählen oder kaufen.", "Choose or buy a vehicle first."}, lang);
        case Reason::on_map:
            return say({"Das Fahrzeug steht schon auf der Karte.", "The vehicle is already on the map."}, lang);
        case Reason::bus_in_train_tool:
            return say({"Ein Bus fährt auf der Straße, nicht auf Gleisen.", "A bus runs on roads, not on rails."},
                       lang);
        case Reason::train_in_bus_tool:
            return say({"Ein Zug fährt auf Gleisen, nicht auf der Straße.", "A train runs on rails, not on roads."},
                       lang);
        case Reason::project_train:
            return say({"Die Züge der Super-Projekte setzt das Spiel selbst.",
                        "The game places the Super Project trains itself."},
                       lang);
        case Reason::stage_refused:
            return say({"Der Bahnhof lässt sich so nicht ändern.", "The station cannot be changed that way."}, lang);
        case Reason::record_failed:
            return say({"Alle Bahnhöfe oder Haltestellen sind vergeben.", "All stations or stops are taken."}, lang);
        case Reason::position_refused:
            return say({"Der Bahnhof passt hier nicht hin.", "The station does not fit here."}, lang);
        case Reason::no_materials:
            return say({"Zu wenig Baumaterial in der Nähe.", "Not enough building material nearby."}, lang);
        case Reason::no_ground:
            return say({"Hier ist kein Boden.", "There is no ground here."}, lang);
        case Reason::subsidiary_table_full:
            return say({"Filialtabelle voll.", "The subsidiary table is full."}, lang);
        case Reason::under_construction:
            return say({"Hier wird noch gebaut.", "This is still under construction."}, lang);
        default:
            break;
    }
    if (has(r.message, "unsuitable")) {
        return say({"Der Ort passt nicht für das Projekt (kein freier Platz auf der Linie).",
                    "The site does not suit the project (no free place along the line)."},
                   lang);
    }
    if (has(r.message, "blocked")) {
        return say(
            {"Die Linie ist blockiert und kann nicht fertig werden.", "The line is blocked and cannot be finished."},
            lang);
    }
    return say({"Das Spiel erlaubt das hier nicht.", "The game does not allow that here."}, lang);
}

}  // namespace

std::string surface_label(Surface s, Lang lang) {
    switch (s) {
        case Surface::open_land:
            return say({"Freies Land", "Open land"}, lang);
        case Surface::field:
            return say({"Feld", "Farmland"}, lang);
        case Surface::forest:
            return say({"Wald", "Forest"}, lang);
        case Surface::own_land:
            return say({"Gekauftes Land", "Bought land"}, lang);
        case Surface::houses:
            return say({"Kleine Häuser", "Small houses"}, lang);
        case Surface::apartments:
            return say({"Wohnblöcke", "Apartment blocks"}, lang);
    }
    return "?";
}

std::string surface_hint(Surface s, Lang lang) {
    switch (s) {
        case Surface::open_land:
            return say({"Unbebautes Land. Die Stadt baut hier Häuser.", "Unbuilt land. The town builds houses here."},
                       lang);
        case Surface::field:
            return say({"Acker. Die Stadt baut auch darauf.", "Farmland. The town builds on it too."}, lang);
        case Surface::forest:
            return say({"Wald; junger Wald wächst im Spiel alle zwei Stunden nach.",
                        "Forest; young forest grows every two hours in the game."},
                       lang);
        case Surface::own_land:
            return say({"Land der Spielerfirma; Baumaterial und Lager brauchen es.",
                        "Land of the player's company; building material and storage need it."},
                       lang);
        case Surface::houses:
            return say({"Kleine Häuser, wie die Stadt sie baut.", "Small houses as the town builds them."}, lang);
        case Surface::apartments:
            return say({"Wohnblöcke, wie die Stadt sie baut; daraus wachsen Hochhäuser.",
                        "Apartment blocks as the town builds them; high-rises grow from them."},
                       lang);
    }
    return {};
}

std::string forest_stage_label(int stage, Lang lang) {
    static constexpr std::array<Text, 4> kStages{{
        {"Junger Wald 1", "Young forest 1"},
        {"Junger Wald 2", "Young forest 2"},
        {"Junger Wald 3", "Young forest 3"},
        {"Hoher Wald", "Tall forest"},
    }};
    return say(kStages[static_cast<std::size_t>(std::clamp(stage, 0, 3))], lang);
}

std::string cell_kind_label(CellKind k, Lang lang) {
    switch (k) {
        case CellKind::empty:
            return say({"nichts", "nothing"}, lang);
        case CellKind::open_land:
            return surface_label(Surface::open_land, lang);
        case CellKind::field:
            return surface_label(Surface::field, lang);
        case CellKind::forest:
            return surface_label(Surface::forest, lang);
        case CellKind::own_land:
            return surface_label(Surface::own_land, lang);
        case CellKind::slope:
            return say({"Hang", "Slope"}, lang);
        case CellKind::water:
            return say({"Wasser", "Water"}, lang);
        case CellKind::other_ground:
            return say({"Sonderboden", "Special ground"}, lang);
        case CellKind::houses:
            return surface_label(Surface::houses, lang);
        case CellKind::apartments:
            return surface_label(Surface::apartments, lang);
        case CellKind::tower:
            return say({"Hochhaus", "High-rise"}, lang);
        case CellKind::factory:
            return say({"Fabrik", "Factory"}, lang);
        case CellKind::factory_yard:
            return say({"Fabrikhof", "Factory yard"}, lang);
        case CellKind::building:
            return say({"Gebäude", "Building"}, lang);
    }
    return "?";
}

std::string surface_refusal_text(editor::SurfaceRefusal r, const editor::CellInfo& cell, Lang lang) {
    using R = editor::SurfaceRefusal;
    switch (r) {
        case R::none:
            return {};
        case R::outside:
            return say({"Außerhalb der Karte.", "Outside the map."}, lang);
        case R::not_flat:
            return say({"Nur auf ebenem Land.", "Only on flat land."}, lang);
        case R::water:
            return say({"Hier ist Wasser. Das Gelände-Werkzeug macht daraus Land.",
                        "This is water. The terrain tool turns it into land."},
                       lang);
        case R::building:
            return std::format("{} {}", say({"Hier steht:", "In the way:"}, lang), cell_kind_label(cell.kind, lang)) +
                   say({". Erst abreißen.", ". Demolish first."}, lang);
        case R::track:
            return say({"Hier liegt ein Gleis oder eine Straße. Boden darunter nur im Expertenmodus.",
                        "A track or road lies here. Ground under it only in expert mode."},
                       lang);
    }
    return {};
}

std::string plain_refusal(const editor::Result& r, Lang lang) {
    using editor::Refusal;
    const std::string& m = r.message;
    if (has(m, "piles lie only")) {
        return say({"Baumaterial nur auf eigenem Land oder einem Fabrikhof.",
                    "Building material only on own land or a factory yard."},
                   lang);
    }
    switch (r.refusal) {
        case Refusal::none:
            return {};
        case Refusal::catalogue_full:
            return say({"Kartenspeicher voll.", "The map's catalogue is full."}, lang);
        case Refusal::table_full:
            return has(m, "subsidiary") ? say({"Filialtabelle voll.", "The subsidiary table is full."}, lang)
                                        : say({"Tabelle voll.", "The table is full."}, lang);
        case Refusal::occupied:
            if (has(m, "track") || has(m, "station")) {
                return say({"Hier liegt ein Gleis oder eine Straße. Erst abreißen.",
                            "A track or road lies here. Demolish first."},
                           lang);
            }
            return say({"Hier steht ein Gebäude oder liegt ein Gleis. Erst abreißen.",
                        "A building or track is in the way. Demolish first."},
                       lang);
        case Refusal::terrain_conflict:
            return say({"Die Höhen lassen sich hier nicht verbinden.", "The heights cannot be joined here."}, lang);
        case Refusal::not_in_editor:
            return say({"Im Editor nicht möglich.", "Not possible in the editor."}, lang);
        case Refusal::sim_refused:
            return sim_reason(r, lang);
        case Refusal::invalid_argument:
            break;
    }
    if (has(m, "roof would reach")) {
        return say({"Hochhaus zu hoch für diese Stelle.", "The high-rise is too tall for this place."}, lang);
    }
    if (has(m, "no tower here")) {
        return say({"Hier ist kein Hochhaus.", "No high-rise here."}, lang);
    }
    if (has(m, "portals only")) {
        return say({"Portale nur am Kartenrand.", "Portals only at the map edge."}, lang);
    }
    if (has(m, "clear it first") || has(m, "is not empty")) {
        return say({"Das Projekt ist schon gesetzt. Erst entfernen.", "The project is already set. Clear it first."},
                   lang);
    }
    if (has(m, "same direction")) {
        return say({"Beide Projekte hätten dieselbe Linie.", "Both projects would have the same line."}, lang);
    }
    if (has(m, "void row")) {
        return say({"Diesen Stapel verwendet die Karte nicht.", "The map does not use this stack."}, lang);
    }
    if (has(m, "outside the map")) {
        return say({"Außerhalb der Karte.", "Outside the map."}, lang);
    }
    return say({"Das geht hier nicht.", "That is not possible here."}, lang);
}

std::string with_detail(std::string plain, std::string_view technical, bool expert) {
    if (!expert || technical.empty() || plain == technical) {
        return plain;
    }
    return std::format("{} [{}]", plain, technical);
}

std::string describe_cell_text(const editor::CellInfo& c, bool owned_by_player, Lang lang) {
    std::string out = cell_kind_label(c.kind, lang);
    if (c.kind == CellKind::forest) {
        out += std::format(" ({})", forest_stage_label(c.stage, lang));
    }
    out += std::format(", {} {}", say({"Ebene", "level"}, lang), c.level);
    out += c.flat ? say({", eben.", ", flat."}, lang) : say({", schräg.", ", sloped."}, lang);
    const bool player = owned_by_player || c.kind == CellKind::own_land;
    out += say({" Gehört: ", " Owned by: "}, lang) +
           (player ? say({"der Spielerfirma.", "the player's company."}, lang) : say({"niemandem.", "nobody."}, lang));
    std::string track;
    if (c.track) {
        track = say({"auf dem Boden", "on the ground"}, lang);
    }
    if (c.elevated) {
        track += std::string{track.empty() ? "" : ", "} + say({"darüber", "above"}, lang);
    }
    if (c.underground) {
        track += std::string{track.empty() ? "" : ", "} + say({"darunter", "below"}, lang);
    }
    out += say({" Gleis / Straße: ", " Track / road: "}, lang) +
           (track.empty() ? say({"keins", "none"}, lang) : track) + ".";
    return out;
}

}  // namespace oa4::editor_ui
