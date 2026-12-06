#include "oa4/editor_ui/transport_tool.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor_ui/choices.hpp"
#include "oa4/editor_ui/picture_list.hpp"
#include "oa4/editor_ui/plain.hpp"
#include "oa4/formats/font.hpp"

namespace oa4::editor_ui {

namespace {

namespace tr = sim::transport;
using editor::MapCell;
using editor::Strictness;

// The panel's texts (only these tools use them; the shell's table stays in texts.cpp).
struct Text {
    const char* de;
    const char* en;
};
constexpr std::array<Text, 7> kTrackModes{{
    {"Gleis / Straße", "Track / road"},
    {"Tunnel", "Tunnel"},
    {"Brücke", "Bridge"},
    {"Einschienenbahn", "Monorail"},
    {"Steigung", "Slope"},
    {"Portal am Kartenrand", "Map-edge portal"},
    {"Gleisstück (roh)", "Raw track piece"},
}};
constexpr std::array<Text, 4> kStationModes{{
    {"Bahnhof", "Train station"},
    {"Bushaltestelle", "Bus stop"},
    {"Erweitern", "Expand"},
    {"Verkleinern", "Reduce"},
}};
constexpr Text kStrictness{"Strenge", "Strictness"};
constexpr Text kGameRules{"Spielregeln", "Game rules"};
constexpr Text kFormatOnly{"Nur Format", "Format only"};
constexpr Text kStrictHint{
    "Spielregeln: nur was ein Spieler bauen kann. Nur Format: auch Portale und rohe Gleisstücke wie in den "
    "Originalkarten; Formatfehler bleiben unmöglich.",
    "Game rules: only what a player can build. Format only: also portals and raw track pieces as in the shipped "
    "maps; format errors stay impossible."};
constexpr Text kSlopeVariant{"Rampe", "Slope"};
constexpr Text kSlopeConnect{"Rampe anschliessen (Extra)", "Auto-connect ramp (extra)"};
constexpr Text kSlopeRotate{"Mausrad (beim Gleis auch R): Rampe drehen. Strg+Mausrad: Arbeitsebene.",
                            "Mouse wheel (rail: also R): turn the slope. Ctrl+wheel: working level."};
constexpr Text kType{"Bahnhof (klein: Land, groß: Stadt)", "Station (small: country, large: city)"};
constexpr Text kStopType{"Bushaltestelle", "Bus stop"};
constexpr Text kPiece{"Gleisstück (hex)", "Track piece (hex)"};
constexpr Text kRepair{"AP/PB-Einträge reparieren", "Repair AP/PB records"};
constexpr Text kTrackHint{
    "Linke Taste ziehen: bauen, rechte Taste: entfernen (wie das Spielwerkzeug, ohne Kosten). Ebene: Arbeitsebene "
    "oder der Boden der Zelle.",
    "Left drag: build, right button: remove (the game's tool, free of charge). Level: the working level or the "
    "cell's ground."};
constexpr Text kRecords{"Bahnhöfe und Haltestellen", "Stations and stops"};
constexpr Text kName{"Name", "Name"};
constexpr Text kRename{"Umbenennen", "Rename"};
constexpr Text kNone{"(keine)", "(none)"};
constexpr Text kDemolishHint{
    "Klick: entfernt Bahnhof, Haltestelle, Gleis, Straße oder Gebäude unter dem Zeiger mit dem passenden "
    "Spielwerkzeug.",
    "Click: removes the station, stop, track, road or building under the pointer with the matching game tool."};
constexpr Text kSmallStation{
    "Kleiner Bahnhof (Landbahnhof, Typ 0-3): behält seine Größe. Nur große Bahnhöfe (Typ 4-7) lassen sich "
    "erweitern oder verkleinern.",
    "Small (country) station, type 0-3: keeps its size. Only large stations (type 4-7) can be expanded or reduced."};
constexpr Text kNoStation{"kein Bahnhof an dieser Zelle", "no station at this cell"};
constexpr Text kNothing{"nichts zu entfernen", "nothing to remove"};

constexpr Text kNeedsFormatTier{"Nur in der Strenge \"Nur Format\".", "Only with the strictness \"format only\"."};
constexpr Text kAutoOrient{"Nach dem Gleis ausrichten", "Turn to the track"};
constexpr Text kRotateHint{
    "R oder Mausrad: nächster Typ (Drehung, dann große Art), Umschalt+R zurück. Ausrichten: auf das gerade Gleis "
    "(die Straße) zeigen, der Bahnhof dreht sich dazu. Strg+Mausrad: Arbeitsebene.",
    "R or mouse wheel: next type (rotation, then the large kind), Shift+R back. Turn to the track: point at the "
    "straight rails (the road), the station turns to them. Ctrl+wheel: working level."};
// The station tool's status codes (transport.md 3.8.4b) and the stage results (3.8.4a) in words.
constexpr std::array<std::pair<int, Text>, 13> kStationCodes{{
    {-1, {"Ebene unter 0.", "Level below 0."}},
    {-2,
     {"Ein kleiner Bahnhof und eine Haltestelle stehen auf dem Boden; darüber nur ein großer Bahnhof.",
      "A small station and a bus stop stand on the ground; above it only a large station."}},
    {-3, {"Unter der Erde nur ein großer Bahnhof.", "Below the ground only a large station."}},
    {-30, {"Die Zellen darunter sind nicht frei.", "The cells below are not free."}},
    {-4,
     {"Ein Bahnhof braucht 5 gerade Schienen neben dem Gebäude; eine Haltestelle eine Straße.",
      "A station needs 5 straight rails beside the building; a bus stop needs a road."}},
    {-5,
     {"Die Schienen müssen gerade und parallel zum Bahnsteig liegen.",
      "The rails must be straight and parallel to the platform."}},
    {-6, {"Platz für das Gebäude belegt.", "The building's cells are not free."}},
    {-11, {"Ebene unter 0.", "Level below 0."}},
    {-12, {"Hier ist kein Bahnhof.", "No station here."}},
    {-13, {"Hier ist keine Haltestelle.", "No bus stop here."}},
    {-21, {"Platz für die Bahnsteige belegt.", "The platform cells are not free."}},
    {-23, {"Der Bahnhof hat schon seine größte Stufe.", "The station is already at its largest."}},
    {-24, {"Der Bahnhof hat schon seine kleinste Stufe.", "The station is already at its smallest."}},
}};

const char* pick(const Text& t, Lang lang) noexcept {
    return lang == Lang::de ? t.de : t.en;
}

tr::TrackTool track_tool(Tool tool, TrackMode mode) noexcept {
    const bool road = tool == Tool::road;
    switch (mode) {
        case TrackMode::tunnel:
            return road ? tr::TrackTool::tunnel_road : tr::TrackTool::tunnel_rail;
        case TrackMode::bridge:
            return road ? tr::TrackTool::bridge_road : tr::TrackTool::bridge_rail;
        case TrackMode::monorail:
            return road ? tr::TrackTool::road : tr::TrackTool::monorail;
        default:
            return road ? tr::TrackTool::road : tr::TrackTool::rail;
    }
}

std::string_view track_tool_name(tr::TrackTool t) noexcept {
    switch (t) {
        case tr::TrackTool::rail:
            return "rail";
        case tr::TrackTool::road:
            return "road";
        case tr::TrackTool::tunnel_rail:
            return "rail tunnel";
        case tr::TrackTool::tunnel_road:
            return "road tunnel";
        case tr::TrackTool::bridge_rail:
            return "rail bridge";
        case tr::TrackTool::bridge_road:
            return "road bridge";
        case tr::TrackTool::monorail:
            return "monorail";
    }
    return "track";
}

std::string record_label(const tr::StopTable& t, std::size_t i, bool bus) {
    std::string name;
    for (std::size_t k = 0x10; k < 0x20; ++k) {
        const std::uint8_t ch = t.byte(i, k);
        if (ch == 0) {
            break;
        }
        name.push_back(static_cast<char>(ch));
    }
    return std::format("{} {}: {} ({}, {}) L{}", bus ? "SB" : "AS", i, formats::game_text_to_utf8(name), t.x(i), t.y(i),
                       t.level(i));
}

}  // namespace

bool TransportTool::rotate(int dir) noexcept {
    std::int32_t* type = settings_.station == StationMode::station    ? &settings_.station_type
                         : settings_.station == StationMode::bus_stop ? &settings_.stop_type
                                                                      : nullptr;
    if (type == nullptr || dir == 0) {
        return false;
    }
    *type = (*type + (dir > 0 ? 1 : 7)) & 7;
    OA4_LOG_DEBUG("editor.ui", "station tool: type {}", *type);
    return true;
}

bool TransportTool::rotate_slope(Tool tool, int dir) noexcept {
    const bool slope = (tool == Tool::rail && settings_.rail == TrackMode::slope) ||
                       (tool == Tool::road && settings_.road == TrackMode::slope);
    if (!slope || dir == 0) {
        return false;
    }
    settings_.slope_variant = (std::clamp(settings_.slope_variant, 1, 4) - 1 + (dir > 0 ? 1 : 3)) % 4 + 1;
    OA4_LOG_DEBUG("editor.ui", "slope tool: variant {}", settings_.slope_variant);
    return true;
}

std::string TransportTool::reason(const TransportPreview& p, Lang lang, bool expert) {
    if (p.ok) {
        return {};
    }
    std::string plain;
    if (p.message.find("keeps its size") != std::string::npos) {
        plain = pick(kSmallStation, lang);
    } else if (p.message.find("format only") != std::string::npos) {
        plain = pick(kNeedsFormatTier, lang);
    } else if (p.message == kNothing.en) {
        plain = pick(kNothing, lang);
    } else if (p.message == kNoStation.en) {
        plain = pick(kNoStation, lang);
    } else if (p.station && p.code != 0) {
        for (const auto& [code, text] : kStationCodes) {
            if (code == p.code) {
                plain = pick(text, lang);
            }
        }
    }
    if (plain.empty() && p.command) {
        plain = plain_refusal(p.result, lang);
    }
    if (plain.empty()) {
        plain = p.message;  // a tool's own refusal without a command (already in words)
    }
    return with_detail(std::move(plain), p.message, expert);
}

bool TransportTool::drags(Tool tool) const noexcept {
    if (tool != Tool::rail && tool != Tool::road) {
        return false;
    }
    const TrackMode m = tool == Tool::rail ? settings_.rail : settings_.road;
    return m == TrackMode::track || m == TrackMode::tunnel || m == TrackMode::bridge || m == TrackMode::monorail;
}

ToolCommand TransportTool::command(const editor::Document& doc, Tool tool, render::Point start, render::Point end,
                                   std::int32_t level, bool remove) const {
    const MapCell a{start.x, start.y};
    const MapCell b{end.x, end.y};
    const tr::Network& net = doc.network();
    const std::string verb = remove ? "remove " : "";
    ToolCommand out;
    if (tool == Tool::rail || tool == Tool::road) {
        const TrackMode mode = tool == Tool::rail ? settings_.rail : settings_.road;
        const bool road = tool == Tool::road;
        switch (mode) {
            case TrackMode::slope:
                out.command = editor::SimCommand{editor::slope_command(road, std::clamp(settings_.slope_variant, 1, 4),
                                                                       remove, a, level, settings_.slope_connect)};
                out.label = verb + (road ? "road slope" : "rail slope");
                break;
            case TrackMode::portal:
                out.command = editor::SetPortal{.x = a.x, .y = a.y, .level = level, .remove = remove ? 1 : 0};
                out.label = verb + "portal";
                break;
            case TrackMode::piece:
                out.command = editor::SetTrackPiece{
                    .x = a.x, .y = a.y, .level = level, .sprite = remove ? 0xFF : std::clamp(settings_.piece, 0, 0xFF)};
                out.label = remove ? "remove track piece" : "track piece";
                break;
            default: {
                const tr::TrackTool t = track_tool(tool, mode);
                out.command = editor::SimCommand{editor::track_drag_command(net.tables, t, remove, a, b, level)};
                out.label = verb + std::string{track_tool_name(t)};
                break;
            }
        }
    } else if (tool == Tool::station) {
        switch (settings_.station) {
            case StationMode::station:
            case StationMode::bus_stop: {
                const bool bus = settings_.station == StationMode::bus_stop;
                const std::int32_t type = std::clamp(bus ? settings_.stop_type : settings_.station_type, 0, 7);
                const std::optional<sim::cmd::StationTool> turned =
                    settings_.auto_orient ? editor::auto_station_command(doc, bus, type, a, level, remove)
                                          : std::nullopt;
                out.command = editor::SimCommand{turned.value_or(editor::station_command(bus, type, remove, a, level))};
                out.label = verb + (bus ? "bus stop" : "station");
                break;
            }
            case StationMode::expand:
            case StationMode::reduce: {
                const bool expand = (settings_.station == StationMode::expand) != remove;
                if (const auto c = editor::stage_command(net, a, level, expand)) {
                    out.command = editor::SimCommand{*c};
                    out.label = expand ? "expand station" : "reduce station";
                } else {
                    out.refusal = pick(kNoStation, Lang::en);
                }
                break;
            }
        }
    } else if (tool == Tool::demolish) {
        out.command = editor::demolish_command(doc, a, level, settings_.strictness);
        out.label = "demolish";
        if (!out.command) {
            out.refusal = pick(kNothing, Lang::en);
        }
    } else {
        out.refusal = "not a transport tool";
    }
    if (out.command) {
        if (std::string why = editor::tier_refusal(net, *out.command, settings_.strictness); !why.empty()) {
            out.refusal = std::move(why);
            out.command.reset();
        }
    }
    return out;
}

const TransportPreview& TransportTool::preview(const editor::Document& doc, Tool tool, render::Point start,
                                               render::Point end, std::int32_t level, bool remove) const {
    const TransportSettings& s = settings_;
    const std::string key =
        std::format("{} {} {} {} {} {} {} | {} {} {} {} {} {} {} {} {} {}", static_cast<int>(tool), start.x, start.y,
                    end.x, end.y, level, remove, static_cast<int>(s.rail), static_cast<int>(s.road), s.slope_variant,
                    s.slope_connect, s.station_type, s.stop_type, static_cast<int>(s.station), s.piece,
                    static_cast<int>(s.strictness), s.auto_orient);
    if (doc.state_hash() == cache_hash_ && key == cache_key_) {
        return cache_;
    }
    cache_hash_ = doc.state_hash();
    cache_key_ = key;
    cache_ = {};
    const ToolCommand c = command(doc, tool, start, end, level, remove);
    cache_.station = tool == Tool::station;
    if (!c.command) {
        cache_.message = c.refusal;
        return cache_;
    }
    cache_.command = c.command;
    const editor::CommandPreview p = doc.try_command(*c.command);
    cache_.ok = p.result.ok();
    cache_.result = p.result;
    cache_.message = p.result.ok() ? editor::to_string(*c.command) : p.result.message;
    cache_.code = p.result.ok() ? 0 : p.result.sim.code;
    for (const MapCell cell : p.cells) {
        cache_.cells.push_back({cell.x, cell.y});
    }
    // A refused station or stop shows where it would stand (the game's red footprint).
    const auto* sim_command = std::get_if<editor::SimCommand>(&*c.command);
    const auto* st = sim_command != nullptr ? std::get_if<sim::cmd::StationTool>(&sim_command->command) : nullptr;
    if (!cache_.ok && st != nullptr && st->remove == 0) {
        for (const MapCell cell : editor::station_footprint(doc.network().tables, *st)) {
            cache_.cells.push_back({cell.x, cell.y});
        }
    }
    return cache_;
}

std::optional<editor::Command> TransportTool::ui_panel(Tool tool, Lang lang, const editor::Document* doc,
                                                       ThumbnailCache* thumbs, bool expert) {
    std::optional<editor::Command> out;
    if (expert) {
        ImGui::TextUnformatted(pick(kStrictness, lang));
        if (ImGui::RadioButton(pick(kGameRules, lang), settings_.strictness == Strictness::game_rules)) {
            settings_.strictness = Strictness::game_rules;
        }
        ImGui::SameLine();
        if (ImGui::RadioButton(pick(kFormatOnly, lang), settings_.strictness == Strictness::format_only)) {
            settings_.strictness = Strictness::format_only;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", pick(kStrictHint, lang));
        }
        ImGui::Separator();
    }
    const bool format = settings_.strictness == Strictness::format_only;
    const auto numbers = [expert](std::vector<Choice> c) {
        if (!expert) {
            hide_numbers(c);
        }
        return c;
    };
    if (tool == Tool::rail || tool == Tool::road) {
        TrackMode& mode = tool == Tool::rail ? settings_.rail : settings_.road;
        for (std::size_t i = 0; i < kTrackModes.size(); ++i) {
            const auto m = static_cast<TrackMode>(i);
            if (m == TrackMode::monorail && tool == Tool::road) {
                continue;
            }
            const bool needs_format = m == TrackMode::portal || m == TrackMode::piece;
            if (needs_format && !expert) {
                continue;  // format-only edits live in expert mode (#71 item 14)
            }
            ImGui::BeginDisabled(needs_format && !format);
            if (ImGui::RadioButton(pick(kTrackModes[i], lang), mode == m)) {
                mode = m;
            }
            ImGui::EndDisabled();
        }
        if (mode == TrackMode::slope) {
            ImGui::TextUnformatted(pick(kSlopeVariant, lang));
            const std::vector<Choice> slopes = numbers(slope_choices(tool == Tool::road, lang));
            if (const int i = picture_list("slopes", slopes, find_choice(slopes, settings_.slope_variant), thumbs);
                i >= 0) {
                settings_.slope_variant = slopes[static_cast<std::size_t>(i)].value;
            }
            ImGui::Checkbox(pick(kSlopeConnect, lang), &settings_.slope_connect);
            ImGui::TextWrapped("%s", pick(kSlopeRotate, lang));
        }
        if (mode == TrackMode::piece) {
            ImGui::InputInt(pick(kPiece, lang), &settings_.piece, 1, 16, ImGuiInputTextFlags_CharsHexadecimal);
            settings_.piece = std::clamp(settings_.piece, 0, 0xFE);
            const std::vector<Choice> pieces = piece_choices(lang);
            if (ImGui::BeginChild("pieces", ImVec2(0.0F, ImGui::GetFontSize() * 18.0F))) {
                if (const int i = picture_list("pieces", pieces, find_choice(pieces, settings_.piece), thumbs);
                    i >= 0) {
                    settings_.piece = pieces[static_cast<std::size_t>(i)].value;
                }
            }
            ImGui::EndChild();
        }
        ImGui::TextWrapped("%s", pick(kTrackHint, lang));
        if (expert && doc != nullptr && ImGui::Button(pick(kRepair, lang))) {
            out = editor::RepairJunctions{};
        }
        return out;
    }
    if (tool == Tool::demolish) {
        ImGui::TextWrapped("%s", pick(kDemolishHint, lang));
        return out;
    }
    if (tool != Tool::station) {
        return out;
    }
    for (std::size_t i = 0; i < kStationModes.size(); ++i) {
        const auto m = static_cast<StationMode>(i);
        if (ImGui::RadioButton(pick(kStationModes[i], lang), settings_.station == m)) {
            settings_.station = m;
        }
        if (i % 2 == 0) {
            ImGui::SameLine();
        }
    }
    if ((settings_.station == StationMode::station || settings_.station == StationMode::bus_stop) && doc != nullptr) {
        const bool bus = settings_.station == StationMode::bus_stop;
        std::int32_t& type = bus ? settings_.stop_type : settings_.station_type;
        ImGui::TextUnformatted(pick(bus ? kStopType : kType, lang));
        const std::vector<Choice> types = numbers(station_choices(doc->network().tables, bus, lang));
        if (const int i = picture_list(bus ? "stops" : "stations", types, find_choice(types, type), thumbs); i >= 0) {
            type = types[static_cast<std::size_t>(i)].value;
        }
    }
    if (settings_.station == StationMode::station || settings_.station == StationMode::bus_stop) {
        ImGui::Checkbox(pick(kAutoOrient, lang), &settings_.auto_orient);
        ImGui::TextWrapped("%s", pick(kRotateHint, lang));
    }
    ImGui::TextWrapped("%s", pick(kTrackHint, lang));
    if (doc == nullptr) {
        return out;
    }
    // The records with name editing and the stage buttons of the station window.
    ImGui::Separator();
    ImGui::TextUnformatted(pick(kRecords, lang));
    const tr::Network& net = doc->network();
    const tr::StopTable& sel_table = selected_bus_ ? net.bus_stops : net.stations;
    const bool valid = selected_ >= 0 && static_cast<std::size_t>(selected_) < sel_table.count() &&
                       sel_table.active(static_cast<std::size_t>(selected_));
    const std::string preview_label =
        valid ? record_label(sel_table, static_cast<std::size_t>(selected_), selected_bus_) : pick(kNone, lang);
    if (ImGui::BeginCombo("##records", preview_label.c_str())) {
        for (const bool bus : {false, true}) {
            const tr::StopTable& t = bus ? net.bus_stops : net.stations;
            for (std::size_t i = 0; i < t.count() && t.active(i); ++i) {
                const std::string label = record_label(t, i, bus);
                const bool is_sel = bus == selected_bus_ && static_cast<std::size_t>(selected_) == i;
                if (ImGui::Selectable(label.c_str(), is_sel)) {
                    selected_bus_ = bus;
                    selected_ = static_cast<std::int32_t>(i);
                    std::string name;
                    for (std::size_t k = 0x10; k < 0x20 && t.byte(i, k) != 0; ++k) {
                        name.push_back(static_cast<char>(t.byte(i, k)));
                    }
                    name_edit_ = formats::game_text_to_utf8(name);
                }
            }
        }
        ImGui::EndCombo();
    }
    if (!valid) {
        return out;
    }
    std::array<char, 64> buf{};
    std::copy_n(name_edit_.begin(), std::min(name_edit_.size(), buf.size() - 1), buf.begin());
    if (ImGui::InputText(pick(kName, lang), buf.data(), buf.size())) {
        name_edit_ = buf.data();
    }
    if (ImGui::Button(pick(kRename, lang))) {
        out = editor::SetStopName{.bus = selected_bus_ ? 1 : 0, .record = selected_, .name = name_edit_};
    }
    if (!selected_bus_) {
        // The game's window 85 (small station) has no stage buttons: the tier decides (editor::tier_refusal).
        const auto level = static_cast<std::int32_t>(sel_table.level(static_cast<std::size_t>(selected_)));
        for (const int expand : {1, 0}) {
            const editor::Command c =
                editor::SimCommand{sim::cmd::StationStage{.station = selected_, .expand = expand, .view_level = level}};
            const std::string why = editor::tier_refusal(net, c, settings_.strictness);
            ImGui::SameLine();
            ImGui::BeginDisabled(!why.empty());
            if (ImGui::Button(pick(kStationModes[expand != 0 ? 2 : 3], lang))) {
                out = c;
            }
            ImGui::EndDisabled();
            if (!why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("%s", pick(kSmallStation, lang));
            }
        }
    }
    if (out) {
        OA4_LOG_DEBUG("editor.ui", "station panel: {}", editor::to_string(*out));
    }
    return out;
}

}  // namespace oa4::editor_ui
