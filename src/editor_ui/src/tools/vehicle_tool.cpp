#include "oa4/editor_ui/vehicle_tool.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <format>
#include <span>

#include "oa4/core/log.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/sim/transport/schedule.hpp"

namespace oa4::editor_ui {

namespace {

namespace tr = sim::transport;
namespace sc = sim::cmd;
using editor::MapCell;

// The panel's texts (only this tool uses them; the shell's table stays in texts.cpp).
struct Text {
    const char* de;
    const char* en;
};
constexpr Text kSlot{"Platz", "Slot"};
constexpr Text kTrain{"Zug", "Train"};
constexpr Text kBus{"Bus", "Bus"};
constexpr Text kEmpty{"leer", "empty"};
constexpr Text kOnMap{"auf der Karte", "on the map"};
constexpr Text kProject{"Super-Projekt, nur lesen", "Super Project, read-only"};
constexpr Text kModel{"Modell", "Model"};
constexpr Text kCars{"Wagen", "Cars"};
constexpr Text kBuy{"Kaufen (kostenlos)", "Buy (free of charge)"};
constexpr Text kSell{"Verkaufen", "Sell"};
constexpr Text kName{"Name", "Name"};
constexpr Text kRename{"Umbenennen", "Rename"};
constexpr Text kPlace{"Einsetzen", "Place"};
constexpr Text kReverse{"Wenden", "Reverse"};
constexpr Text kHint{
    "Linke Taste: das gewählte Fahrzeug einsetzen (wie das Spielwerkzeug, ohne Kosten) bzw. das Fahrzeug unter dem "
    "Zeiger wenden. Rechte Taste: das Fahrzeug unter dem Zeiger von der Karte nehmen.",
    "Left button: place the selected vehicle (the game's tool, free of charge) or reverse the vehicle under the "
    "pointer. Right button: take the vehicle under the pointer off the map."};
constexpr Text kSchedule{"Fahrplan", "Schedule"};
constexpr Text kMonths{"Fährt in den Monaten (SPEZIAL)", "Runs in the months (SPECIAL)"};
constexpr std::array<const char*, 12> kMonthNames{"1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12"};
constexpr Text kStops{"Haltestellen (Probefahrt des Spiels)", "Stops (the game's trial run)"};
constexpr Text kNoStops{"keine Haltestellenliste, Fehler", "no stop list, error"};
constexpr std::array<Text, 5> kActions{{
    {"DURCH", "PASS"},
    {"NACH", "TO"},
    {"UMKEHR", "TURN"},
    {"AB", "START"},
    {"1 STUNDE", "1 HOUR"},
}};
constexpr Text kHour{"Abfahrt (Stunde)", "Departure (hour)"};
constexpr Text kSet{"Setzen", "Set"};
constexpr Text kSetAll{"Alle setzen", "Set all"};
constexpr Text kDelete{"Löschen", "Delete"};
constexpr Text kStation{"Bahnhof / Haltestelle", "Station / stop"};
constexpr Text kUseStation{"Für die Zeile wählen", "Use for the row"};
constexpr Text kRaw{"Abfahrt je Bahnhof (AS / SB, roh)", "Departure per station (AS / SB, raw)"};
constexpr std::array<const char*, 14> kDepartures{"0", "1", "2", "3",  "4",  "5",        "6",
                                                  "7", "8", "9", "10", "11", "14 1 STD", "15 DURCH"};
constexpr Text kPm{"PM", "PM"};
constexpr Text kTurn{"UMKEHR", "TURN"};
constexpr Text kJunctions{"Weichen und Kreuzungen (AP / PB)", "Switches and junctions (AP / PB)"};
constexpr Text kNoJunctions{"keine Einträge", "no records"};
constexpr Text kBranch{"Abzweig", "Branch"};
constexpr std::array<const char*, 4> kFields{"gerade", "+2", "-2", "(3 = gerade)"};

const char* pick(const Text& t, Lang lang) noexcept {
    return lang == Lang::de ? t.de : t.en;
}

std::string game_name(std::span<const std::uint8_t> bytes) {
    std::string name;
    for (const std::uint8_t ch : bytes) {
        if (ch == 0) {
            break;
        }
        name.push_back(static_cast<char>(ch));
    }
    return formats::game_text_to_utf8(name);
}

std::string stop_name(const tr::StopTable& t, std::size_t i) {
    std::array<std::uint8_t, 16> bytes{};
    for (std::size_t k = 0; k < bytes.size(); ++k) {
        bytes[k] = t.byte(i, 0x10 + k);
    }
    const std::string name = game_name(bytes);
    return name.empty() ? std::format("{:02}", i) : name;
}

std::string slot_label(const tr::Network& net, std::int32_t slot, Lang lang) {
    const auto s = static_cast<std::size_t>(slot);
    const tr::Vehicle& v = net.vehicles[s];
    const bool bus = editor::bus_slot(slot);
    const std::int32_t number = bus ? slot - static_cast<std::int32_t>(tr::kFirstBusSlot) + 1 : slot + 1;
    std::string out = std::format("{} {:02}: ", slot >= editor::kEditableSlots ? "SP" : pick(bus ? kBus : kTrain, lang),
                                  slot >= editor::kEditableSlots ? slot - editor::kEditableSlots + 1 : number);
    if (v.model == 0) {
        return out + pick(kEmpty, lang);
    }
    out +=
        std::format("{} ({} {}, {} {})", game_name(v.name), pick(kModel, lang), v.model, v.cars_n, pick(kCars, lang));
    if (v.on_map()) {
        out += std::format(", {}", pick(kOnMap, lang));
    }
    if (slot >= editor::kEditableSlots) {
        out += std::format(" [{}]", pick(kProject, lang));
    }
    return out;
}

// The departure nibble as an index of kDepartures (0..11 hours, 14, 15; 12 / 13 shown as 14).
int departure_index(std::int32_t nibble) noexcept {
    if (nibble >= 0 && nibble <= 11) {
        return nibble;
    }
    return nibble == 15 ? 13 : 12;
}

std::int32_t departure_of(int index) noexcept {
    return index <= 11 ? index : (index == 13 ? 15 : 14);
}

}  // namespace

ToolCommand VehicleTool::command(const editor::Document& doc, render::Point cell, std::int32_t level,
                                 bool remove) const {
    const MapCell c{cell.x, cell.y};
    const tr::Network& net = doc.network();
    ToolCommand out;
    if (remove || settings_.mode == VehicleMode::reverse) {
        if (remove) {
            if (const auto r = editor::remove_command(net, c, level)) {
                out.command = editor::SimCommand{*r};
                out.label = "remove vehicle";
            }
        } else if (const auto r = editor::reverse_command(net, c, level)) {
            out.command = editor::SimCommand{*r};
            out.label = "reverse vehicle";
        }
        if (!out.command) {
            out.refusal = std::format("({}, {}) L{}: no vehicle of slots 0..49 there", c.x, c.y, level);
        }
        return out;
    }
    if (!editor::editable_slot(settings_.slot)) {
        out.refusal = std::format("slot {}: the editor places slots 0..49 (50/51: Super Project, E10)", settings_.slot);
        return out;
    }
    out.command = editor::SimCommand{editor::place_command(settings_.slot, c, level)};
    out.label = "place vehicle";
    return out;
}

const TransportPreview& VehicleTool::preview(const editor::Document& doc, render::Point cell, std::int32_t level,
                                             bool remove) const {
    const std::string key = std::format("{} {} {} {} | {} {}", cell.x, cell.y, level, remove, settings_.slot,
                                        static_cast<int>(settings_.mode));
    if (doc.state_hash() == cache_hash_ && key == cache_key_) {
        return cache_;
    }
    cache_hash_ = doc.state_hash();
    cache_key_ = key;
    cache_ = {};
    const ToolCommand c = command(doc, cell, level, remove);
    if (!c.command) {
        cache_.message = c.refusal;
    } else {
        const editor::CommandPreview p = doc.try_command(*c.command);
        cache_.ok = p.result.ok();
        cache_.message = p.result.ok() ? editor::to_string(*c.command) : p.result.message;
        cache_.command = c.command;
        cache_.result = p.result;
    }
    cache_.cells.push_back(cell);
    // The selected vehicle's cars, so the slot's train is easy to find on the map.
    if (editor::editable_slot(settings_.slot)) {
        const tr::Vehicle& v = doc.network().vehicles[static_cast<std::size_t>(settings_.slot)];
        for (unsigned j = 0; v.model != 0 && v.on_map() && j < v.n(); ++j) {
            cache_.cells.push_back({v.cars[j].x, v.cars[j].y});
        }
    }
    return cache_;
}

std::optional<editor::Command> VehicleTool::ui_panel(Lang lang, const editor::Document* doc) {
    std::optional<editor::Command> out;
    if (doc == nullptr) {
        return out;
    }
    const tr::Network& net = doc->network();
    settings_.slot = std::clamp(settings_.slot, 0, editor::kEditableSlots - 1);
    const std::string current = slot_label(net, settings_.slot, lang);
    if (ImGui::BeginCombo(pick(kSlot, lang), current.c_str())) {
        for (std::int32_t s = 0; s < static_cast<std::int32_t>(tr::kSlots); ++s) {
            const std::string label = slot_label(net, s, lang);
            ImGui::BeginDisabled(!editor::editable_slot(s));
            if (ImGui::Selectable(label.c_str(), s == settings_.slot)) {
                settings_.slot = s;
            }
            ImGui::EndDisabled();
        }
        ImGui::EndCombo();
    }
    if (const auto c = ui_purchase(lang, *doc)) {
        out = c;
    }
    if (net.vehicles[static_cast<std::size_t>(settings_.slot)].model != 0) {
        if (ImGui::CollapsingHeader(pick(kSchedule, lang), ImGuiTreeNodeFlags_DefaultOpen)) {
            if (const auto c = ui_schedule(lang, *doc)) {
                out = c;
            }
        }
        if (ImGui::CollapsingHeader(pick(kJunctions, lang))) {
            if (const auto c = ui_junctions(lang, *doc)) {
                out = c;
            }
        }
    }
    if (out) {
        OA4_LOG_DEBUG("editor.ui", "vehicle panel: {}", editor::to_string(*out));
    }
    return out;
}

std::optional<editor::Command> VehicleTool::ui_purchase(Lang lang, const editor::Document& doc) {
    std::optional<editor::Command> out;
    const std::int32_t slot = settings_.slot;
    const tr::Vehicle& v = doc.network().vehicles[static_cast<std::size_t>(slot)];
    const bool bus = editor::bus_slot(slot);
    if (v.model == 0) {
        const auto [lo, hi] = editor::model_range(slot);
        settings_.model = std::clamp(settings_.model, lo, hi);
        ImGui::SliderInt(pick(kModel, lang), &settings_.model, lo, hi);
        if (!bus) {
            ImGui::SliderInt(pick(kCars, lang), &settings_.cars, editor::kMinTrainCars, editor::kMaxTrainCars);
            settings_.cars = std::clamp(settings_.cars, editor::kMinTrainCars, editor::kMaxTrainCars);
        }
        if (ImGui::Button(pick(kBuy, lang))) {
            out = editor::SimCommand{
                sc::VehicleBuy{.slot = slot, .model = settings_.model, .cars = bus ? 1 : settings_.cars}};
        }
        return out;
    }
    if (name_slot_ != slot) {
        name_slot_ = slot;
        name_edit_ = game_name(v.name);
    }
    std::array<char, 64> buf{};
    std::copy_n(name_edit_.begin(), std::min(name_edit_.size(), buf.size() - 1), buf.begin());
    if (ImGui::InputText(pick(kName, lang), buf.data(), buf.size())) {
        name_edit_ = buf.data();
    }
    if (ImGui::Button(pick(kRename, lang))) {
        out = editor::SetVehicleName{.slot = slot, .name = name_edit_};
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(v.on_map());
    if (ImGui::Button(pick(kSell, lang))) {
        out = editor::SimCommand{sc::VehicleSell{.slot = slot}};
    }
    ImGui::EndDisabled();
    if (ImGui::RadioButton(pick(kPlace, lang), settings_.mode == VehicleMode::place)) {
        settings_.mode = VehicleMode::place;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton(pick(kReverse, lang), settings_.mode == VehicleMode::reverse)) {
        settings_.mode = VehicleMode::reverse;
    }
    ImGui::TextWrapped("%s", pick(kHint, lang));
    return out;
}

std::optional<editor::Command> VehicleTool::ui_schedule(Lang lang, const editor::Document& doc) {
    std::optional<editor::Command> out;
    const std::int32_t slot = settings_.slot;
    const tr::Network& net = doc.network();
    const tr::Vehicle& v = net.vehicles[static_cast<std::size_t>(slot)];
    const bool bus = editor::bus_slot(slot);
    const tr::StopTable& table = bus ? net.bus_stops : net.stations;

    // SPECIAL: the month mask (bit m - 1 set = no run in month m).
    ImGui::TextUnformatted(pick(kMonths, lang));
    for (unsigned m = 0; m < 12; ++m) {
        const auto mask_now = static_cast<unsigned>(v.month_mask);
        bool runs = ((mask_now >> m) & 1U) == 0;
        if (m % 6 != 0) {
            ImGui::SameLine();
        }
        if (ImGui::Checkbox(kMonthNames[m], &runs)) {
            const auto mask = static_cast<std::int32_t>(runs ? (mask_now & ~(1U << m)) : (mask_now | (1U << m)));
            out = editor::SimCommand{sc::ScheduleMonths{.slot = slot, .mask = mask}};
        }
    }

    // The stop list of the schedule window (the game's trial run) and its edits (the game's router).
    ImGui::Separator();
    ImGui::TextUnformatted(pick(kStops, lang));
    const tr::StopList list = tr::stop_list(net, static_cast<unsigned>(slot), static_cast<int>(doc.av().state.hour),
                                            static_cast<int>(doc.av().state.sub_tick));
    if (list.result != 0) {
        ImGui::TextDisabled("%s %d", pick(kNoStops, lang), list.error);
    }
    const int last = tr::stop_list_last(list);
    row_ = std::clamp(row_, 0, static_cast<int>(tr::kStopRows) - 1);
    for (int r = 0; r <= last && r < static_cast<int>(tr::kStopRows); ++r) {
        const tr::StopRow& row = list.rows[static_cast<std::size_t>(r)];
        std::string label = std::format("{:2}  -", r + 1);
        if (!row.empty()) {
            static constexpr std::array<int, 16> kFlagAction{0, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3};
            const int action = row.flags == 0 ? 0 : kFlagAction[row.flags & 15U];
            const std::string arrival = row.flags == 0              ? std::string{"-"}
                                        : row.flags < tr::kRowStart ? std::format("{:02}:00", row.hour)
                                                                    : std::string{"--:--"};
            const std::string departure = row.flags == 0                    ? std::string{"-"}
                                          : (row.flags & tr::kRowHour) == 0 ? std::format("{:02}:00", row.departure)
                                                                            : std::string{"1 STD"};
            label = std::format("{:2}  {:<16} {}  {:<7} {} {}", r + 1, stop_name(table, row.station), row.platform + 1,
                                pick(kActions[static_cast<std::size_t>(action)], lang), arrival, departure);
        }
        ImGui::PushID(r);
        if (ImGui::Selectable(label.c_str(), r == row_)) {
            row_ = r;
        }
        ImGui::PopID();
    }
    const auto edit = [&](tr::StopEdit e, std::int32_t row, std::int32_t value) {
        out = editor::SimCommand{sc::ScheduleStop{
            .slot = slot, .edit = static_cast<std::int32_t>(e), .row = row, .value = value, .extend = -1}};
    };
    for (std::size_t a = 0; a < kActions.size(); ++a) {
        if (a != 0) {
            ImGui::SameLine();
        }
        if (ImGui::Button(pick(kActions[a], lang))) {
            edit(tr::StopEdit::action, row_, static_cast<std::int32_t>(a));
        }
    }
    ImGui::SliderInt(pick(kHour, lang), &hour_, 0, 23);
    if (ImGui::Button(pick(kSet, lang))) {
        edit(tr::StopEdit::time, row_, hour_);
    }
    ImGui::SameLine();
    if (ImGui::Button(pick(kSetAll, lang))) {
        edit(tr::StopEdit::time_all, 0, hour_);
    }
    ImGui::SameLine();
    if (ImGui::Button(pick(kDelete, lang))) {
        edit(tr::StopEdit::remove, row_, 0);
    }
    if (!bus) {
        ImGui::SameLine();
        if (ImGui::Button("+")) {
            edit(tr::StopEdit::platform_up, row_, 0);
        }
        ImGui::SameLine();
        if (ImGui::Button("-")) {
            edit(tr::StopEdit::platform_down, row_, 0);
        }
    }
    station_ = std::clamp(station_, 0, static_cast<int>(table.count()) - 1);
    const std::string picked = table.active(static_cast<std::size_t>(station_))
                                   ? stop_name(table, static_cast<std::size_t>(station_))
                                   : std::string{"-"};
    if (ImGui::BeginCombo(pick(kStation, lang), picked.c_str())) {
        for (std::size_t i = 0; i < table.count() && table.active(i); ++i) {
            if (ImGui::Selectable(std::format("{:02} {}", i, stop_name(table, i)).c_str(),
                                  static_cast<std::size_t>(station_) == i)) {
                station_ = static_cast<std::int32_t>(i);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!table.active(static_cast<std::size_t>(station_)));
    if (ImGui::Button(pick(kUseStation, lang))) {
        edit(tr::StopEdit::station, row_, station_);
    }
    ImGui::EndDisabled();

    // The raw bits of every station: departure nibble, PM, TURN (schedule_set).
    if (ImGui::TreeNode(pick(kRaw, lang))) {
        for (std::size_t i = 0; i < table.count() && table.active(i); ++i) {
            const editor::ScheduleEntry e = editor::schedule_entry(net, slot, i);
            ImGui::PushID(static_cast<int>(i));
            int index = departure_index(e.departure);
            bool pm = e.pm;
            bool turn = e.turn;
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0F);
            bool changed = ImGui::Combo("##dep", &index, kDepartures.data(), static_cast<int>(kDepartures.size()));
            ImGui::SameLine();
            changed = ImGui::Checkbox(pick(kPm, lang), &pm) || changed;
            ImGui::SameLine();
            changed = ImGui::Checkbox(pick(kTurn, lang), &turn) || changed;
            ImGui::SameLine();
            ImGui::TextUnformatted(std::format("{:02} {}", i, stop_name(table, i)).c_str());
            if (changed) {
                out = editor::SimCommand{sc::ScheduleSet{.slot = slot,
                                                         .stop = static_cast<std::int32_t>(i),
                                                         .departure = departure_of(index),
                                                         .pm = pm ? 1 : 0,
                                                         .turn = turn ? 1 : 0}};
            }
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
    return out;
}

std::optional<editor::Command> VehicleTool::ui_junctions(Lang lang, const editor::Document& doc) {
    std::optional<editor::Command> out;
    const std::int32_t slot = settings_.slot;
    const bool bus = editor::bus_slot(slot);
    const auto rows = editor::junction_choices(doc.network(), slot);
    if (rows.empty()) {
        ImGui::TextDisabled("%s", pick(kNoJunctions, lang));
    }
    for (const editor::JunctionChoiceRow& r : rows) {
        ImGui::PushID(static_cast<int>(r.record));
        const std::string where = std::format("{} {}: ({}, {}) L{} {:#04x}", bus ? "PB" : "AP", r.record, r.cell.x,
                                              r.cell.y, r.level, r.piece);
        const auto set = [&](std::int32_t field, std::int32_t value) {
            out = editor::SetJunctionChoice{
                .x = r.cell.x, .y = r.cell.y, .level = r.level, .slot = slot, .field = field, .value = value};
        };
        if (!bus) {
            bool branch = r.values[0] != 0;
            if (ImGui::Checkbox(std::format("{}##b", pick(kBranch, lang)).c_str(), &branch)) {
                set(0, branch ? 1 : 0);
            }
            ImGui::SameLine();
            ImGui::TextUnformatted(where.c_str());
        } else {
            ImGui::TextUnformatted(where.c_str());
            for (std::int32_t f = 0; f < 4; ++f) {
                ImGui::PushID(f);
                int value = r.values[static_cast<std::size_t>(f)];
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0F);
                // Field f: the junction's default directions 2f and 2f + 1 (transport.md 3.5).
                if (ImGui::Combo(std::format("{}/{}", 2 * f, 2 * f + 1).c_str(), &value, kFields.data(),
                                 static_cast<int>(kFields.size()))) {
                    set(f, value);
                }
                if (f % 2 == 0) {
                    ImGui::SameLine();
                }
                ImGui::PopID();
            }
        }
        ImGui::PopID();
    }
    return out;
}

}  // namespace oa4::editor_ui
