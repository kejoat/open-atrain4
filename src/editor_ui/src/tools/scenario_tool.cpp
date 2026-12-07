#include "oa4/editor_ui/scenario_tool.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <exception>
#include <format>
#include <string>

#include "oa4/editor/document.hpp"
#include "oa4/save/new_game.hpp"

namespace oa4::editor_ui {

namespace {

struct Text {
    const char* de;
    const char* en;
};
constexpr Text kName{"Kartenname (16 Zeichen)", "Map name (16 characters)"};
constexpr Text kProfile{"Szenario-Profil (Ziel-Slot MAPnn)", "Scenario profile (target slot MAPnn)"};
constexpr Text kPlaysLike{"Spielt sich wie Karte", "Plays like map"};
constexpr Text kAmountDm{"Betrag (DM, 0 = leer)", "Amount (DM, 0 = empty)"};
constexpr Text kRatePercent{"Zins (% pro Jahr)", "Interest (% per year)"};
constexpr Text kDueDate{"Fällig am (Tag, Monat, Jahr)", "Due on (day, month, year)"};
constexpr Text kCamera{"Startansicht Fenster", "Start view window"};
constexpr Text kCell{"Zelle oben links", "Top-left cell"};
constexpr Text kZoom{"Zoom (1 normal, 2 weit)", "Zoom (1 normal, 2 wide)"};
constexpr Text kLevel{"Tiefste sichtbare Ebene", "Deepest visible level"};
constexpr Text kFromView{"Aktuelle Ansicht übernehmen", "Use the current view"};
constexpr Text kLoans{"Kredite beim Start", "Loans at the start"};
constexpr Text kLoan{"Kredit", "Loan"};
constexpr Text kAmount{"Betrag (x 10 DM, 0 = leer)", "Amount (x 10 DM, 0 = empty)"};
constexpr Text kRate{"Zins (0..1000)", "Rate (0..1000)"};
constexpr Text kDue{"Fällig (Jahr, Monat, Tag)", "Due (year, month, day)"};
constexpr Text kStamm{"Stammkapital (x 10 DM)", "Stammkapital (x 10 DM)"};
constexpr Text kEconomy{"Konjunktur-Index (5..220)", "Economy index (5..220)"};
constexpr Text kRemake{"Nur im Remake (DOSBox ignoriert das)", "Remake only (DOSBox ignores this)"};
constexpr Text kCash{"Startkapital (x 10 DM)", "Start cash (x 10 DM)"};
constexpr Text kDate{"Startdatum (Jahr, Monat, Tag)", "Start date (year, month, day)"};
constexpr Text kDescDe{"Beschreibung (deutsch)", "Description (German)"};
constexpr Text kDescEn{"Beschreibung (englisch)", "Description (English)"};
constexpr Text kApply{"Übernehmen", "Apply"};
constexpr Text kReset{"Verwerfen", "Discard"};
constexpr Text kHint{
    "Die Werte gelten erst nach \"Übernehmen\" (ein Rückgängig-Schritt). Startkapital, Startdatum und Beschreibung "
    "liest nur das Remake; das Original setzt bei jedem neuen Spiel 12.500.000 und den 1. April Jahr 1.",
    "The values take effect with \"Apply\" (one undo step). Start cash, start date and description are read by the "
    "remake only; the original starts every new game with 12,500,000 and 1 April year 1."};

const char* pick(const Text& t, Lang lang) noexcept {
    return lang == Lang::de ? t.de : t.en;
}

std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\0')) {
        s.pop_back();
    }
    return s;
}

template <std::size_t N>
void to_buffer(std::array<char, N>& buf, const std::string& text) {
    buf.fill('\0');
    std::memcpy(buf.data(), text.data(), std::min(text.size(), N - 1));
}

void clamp_int(std::int32_t& v, std::int32_t lo, std::int32_t hi) {
    v = std::clamp(v, lo, hi);
}

}  // namespace

std::string scenario_profile_name(std::int32_t slot, Lang lang) {
    static constexpr std::array<Text, 10> kNames{{{"Berlin", "Berlin"},
                                                  {"Göteborg", "Goeteborg"},
                                                  {"Seattle", "Seattle"},
                                                  {"Barcelona", "Barcelona"},
                                                  {"Wien", "Vienna"},
                                                  {"Moskau", "Moscow"},
                                                  {"Paris", "Paris"},
                                                  {"London", "London"},
                                                  {"Kaimaninseln", "Cayman Islands"},
                                                  {"Washington D.C.", "Washington D.C."}}};
    if (slot < 1 || slot > 10) {
        return {};
    }
    return pick(kNames[static_cast<std::size_t>(slot - 1)], lang);
}

std::vector<std::string> scenario_profile_lines(const save::ScenarioProfile& p, Lang lang) {
    const bool de = lang == Lang::de;
    std::vector<std::string> out;
    out.push_back(de ? std::format("Fremde Anleger halten zu Beginn {} Aktien.", p.outside_holder)
                     : std::format("Outside investors hold {} shares at the start.", p.outside_holder));
    out.push_back(de ? std::format("Die A-IV-Aktie startet mit {} Aktien.", p.a4_shares)
                     : std::format("The A-IV stock starts with {} shares.", p.a4_shares));
    if (p.news_10_34_off) {
        out.emplace_back(de ? "Zwei Nachrichten (10 und 34) kommen auf dieser Karte nie."
                            : "Two news items (10 and 34) never appear on this map.");
    }
    return out;
}

std::string loan_summary(const StartLoan& loan, Lang lang) {
    if (loan.amount == 0) {
        return {};
    }
    if (lang == Lang::de) {
        return std::format("{} % pro Jahr, fällig {}.{}. im Jahr {}", loan.rate, loan.day, loan.month, loan.year);
    }
    return std::format("{} % per year, due {}/{} in year {}", loan.rate, loan.month, loan.day, loan.year);
}

ScenarioValues read_scenario(const editor::Document& doc) {
    const save::AvImage& av = doc.av();
    ScenarioValues v;
    v.name = trimmed(av.name());
    v.profile = av.scenario();
    for (std::size_t w = 0; w < 2; ++w) {
        v.camera[w] = {.x = av.word(0x003E + 2 * w),
                       .y = av.word(0x0042 + 2 * w),
                       .zoom = av.word(0x0054 + 2 * w),
                       .level = av.word(0x005C + 2 * w)};
    }
    for (std::size_t k = 0; k < v.loans.size(); ++k) {
        const sim::Loan& l = av.state.loan_slots[k];
        if (!l.empty()) {
            v.loans[k] = {.amount = l.amount / 4,
                          .rate = l.rate,
                          .year = static_cast<std::int32_t>(l.due >> 16U),
                          .month = static_cast<std::int32_t>((l.due >> 8U) & 0xFFU),
                          .day = static_cast<std::int32_t>(l.due & 0xFFU)};
        }
    }
    v.stammkapital = av.state.stammkapital / 4;
    v.economy_index = av.state.economy_index;
    v.options = editor::scenario_options_from_json(doc.map_info());
    return v;
}

ScenarioEdit scenario_edit(const ScenarioValues& from, const ScenarioValues& to) {
    ScenarioEdit e;
    if (to.name != from.name) {
        e.commands.emplace_back(editor::SetMapName{.name = to.name});
    }
    if (to.profile != from.profile) {
        e.commands.emplace_back(editor::SetScenarioProfile{.slot = to.profile});
    }
    for (std::size_t w = 0; w < to.camera.size(); ++w) {
        const StartCamera& c = to.camera[w];
        if (c != from.camera[w]) {
            e.commands.emplace_back(editor::SetStartCamera{
                .window = static_cast<std::int32_t>(w), .x = c.x, .y = c.y, .zoom = c.zoom, .level = c.level});
        }
    }
    for (std::size_t k = 0; k < to.loans.size(); ++k) {
        const StartLoan& l = to.loans[k];
        if (l != from.loans[k]) {
            e.commands.emplace_back(editor::SetLoan{.slot = static_cast<std::int32_t>(k),
                                                    .amount = l.amount,
                                                    .rate = l.rate,
                                                    .year = l.year,
                                                    .month = l.month,
                                                    .day = l.day});
        }
    }
    if (to.stammkapital != from.stammkapital) {
        e.commands.emplace_back(editor::SetStammkapital{.amount = to.stammkapital});
    }
    if (to.economy_index != from.economy_index) {
        e.commands.emplace_back(editor::SetEconomyIndex{.value = to.economy_index});
    }
    if (to.options != from.options) {
        e.options = to.options;
    }
    return e;
}

void ScenarioTool::reset(const editor::Document& doc) {
    base_ = read_scenario(doc);
    edit_ = base_;
    base_hash_ = doc.state_hash();
    base_info_ = doc.map_info().dump(false);
    to_buffer(name_buf_, edit_.name);
    to_buffer(desc_de_, edit_.options.description_de);
    to_buffer(desc_en_, edit_.options.description_en);
}

void ScenarioTool::sync(const editor::Document& doc) {
    // Undo, redo or another tool changed the document: unapplied edits refer to an old state, start again from it.
    if (doc.state_hash() != base_hash_ || doc.map_info().dump(false) != base_info_) {
        reset(doc);
    }
}

std::optional<ScenarioEdit> ScenarioTool::ui_panel(Lang lang, const editor::Document* doc,
                                                   std::optional<render::Point> view, bool expert) {
    if (doc == nullptr) {
        return std::nullopt;
    }
    sync(*doc);
    ScenarioValues& v = edit_;

    if (ImGui::InputText(pick(kName, lang), name_buf_.data(), 17)) {
        v.name = name_buf_.data();
    }
    if (expert) {
        if (ImGui::SliderInt(pick(kProfile, lang), &v.profile, 1, 10)) {
            clamp_int(v.profile, 1, 10);
        }
    } else {
        // The profile by the map it plays like (#93); the sentence says what that means.
        const std::string current = std::format("{} ({})", scenario_profile_name(v.profile, lang), v.profile);
        if (ImGui::BeginCombo(pick(kPlaysLike, lang), current.c_str())) {
            for (std::int32_t slot = 1; slot <= 10; ++slot) {
                const std::string label = std::format("{} ({})", scenario_profile_name(slot, lang), slot);
                if (ImGui::Selectable(label.c_str(), slot == v.profile)) {
                    v.profile = slot;
                }
            }
            ImGui::EndCombo();
        }
    }
    try {
        const save::ScenarioProfile profile = save::scenario_profile(static_cast<unsigned>(v.profile));
        if (expert) {
            for (const std::string& line : save::describe_profile(profile)) {
                ImGui::BulletText("%s", line.c_str());
            }
        } else {
            for (const std::string& line : scenario_profile_lines(profile, lang)) {
                ImGui::BulletText("%s", line.c_str());
            }
        }
    } catch (const std::exception& e) {
        ImGui::TextDisabled("%s", e.what());
    }

    for (std::size_t w = 0; w < v.camera.size(); ++w) {
        StartCamera& c = v.camera[w];
        ImGui::PushID(static_cast<int>(w));
        const std::string head = std::format("{} {}", pick(kCamera, lang), w + 1);
        if (ImGui::CollapsingHeader(head.c_str(), w == 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
            std::array<int, 2> cell{c.x, c.y};
            if (ImGui::InputInt2(pick(kCell, lang), cell.data())) {
                c.x = std::clamp(cell[0], 0, 127);
                c.y = std::clamp(cell[1], 0, 127);
            }
            if (expert) {
                ImGui::SliderInt(pick(kZoom, lang), &c.zoom, 1, 2);
                ImGui::SliderInt(pick(kLevel, lang), &c.level, 0, 15);
            }
            ImGui::BeginDisabled(!view.has_value());
            if (ImGui::Button(pick(kFromView, lang)) && view) {
                c.x = std::clamp(view->x, 0, 127);
                c.y = std::clamp(view->y, 0, 127);
            }
            ImGui::EndDisabled();
        }
        ImGui::PopID();
    }

    if (ImGui::CollapsingHeader(pick(kLoans, lang))) {
        for (std::size_t k = 0; k < v.loans.size(); ++k) {
            StartLoan& l = v.loans[k];
            ImGui::PushID(static_cast<int>(10 + k));
            const std::string head = std::format("{} {}", pick(kLoan, lang), k + 1);
            ImGui::SeparatorText(head.c_str());
            if (expert) {
                if (ImGui::InputInt(pick(kAmount, lang), &l.amount, 10'000, 1'000'000)) {
                    clamp_int(l.amount, 0, 100'000'000);
                }
                if (ImGui::InputInt(pick(kRate, lang), &l.rate)) {
                    clamp_int(l.rate, 0, 1000);
                }
                std::array<int, 3> due{l.year, l.month, l.day};
                if (ImGui::InputInt3(pick(kDue, lang), due.data())) {
                    l.year = std::clamp(due[0], 1, 999);
                    l.month = std::clamp(due[1], 1, 12);
                    l.day = std::clamp(due[2], 1, 31);
                }
            } else {
                // Player's words: DM (the file counts units of 10 DM), percent per year, a due date.
                int dm = l.amount * 10;
                if (ImGui::InputInt(pick(kAmountDm, lang), &dm, 100'000, 10'000'000)) {
                    l.amount = std::clamp(dm, 0, 1'000'000'000) / 10;
                }
                if (ImGui::SliderInt(pick(kRatePercent, lang), &l.rate, 0, 28, "%d %%")) {
                    clamp_int(l.rate, 0, 1000);
                }
                std::array<int, 3> due{l.day, l.month, l.year};
                if (ImGui::InputInt3(pick(kDueDate, lang), due.data())) {
                    l.day = std::clamp(due[0], 1, 31);
                    l.month = std::clamp(due[1], 1, 12);
                    l.year = std::clamp(due[2], 1, 999);
                }
                if (const std::string sum = loan_summary(l, lang); !sum.empty()) {
                    ImGui::TextDisabled("%s", sum.c_str());
                }
            }
            ImGui::PopID();
        }
    }
    if (expert) {
        if (ImGui::InputInt(pick(kStamm, lang), &v.stammkapital, 10'000, 1'000'000)) {
            clamp_int(v.stammkapital, 0, 100'000'000);
        }
        if (ImGui::SliderInt(pick(kEconomy, lang), &v.economy_index, 5, 220)) {
            clamp_int(v.economy_index, 5, 220);
        }
    }

    ImGui::SeparatorText(pick(kRemake, lang));
    bool cash_on = v.options.start_cash.has_value();
    if (ImGui::Checkbox(pick(kCash, lang), &cash_on)) {
        v.options.start_cash = cash_on ? std::optional<std::int32_t>{12'500'000} : std::nullopt;
    }
    if (v.options.start_cash) {
        int cash = *v.options.start_cash;
        if (ImGui::InputInt("##cash", &cash, 100'000, 1'000'000)) {
            v.options.start_cash = std::clamp(cash, 0, 2'000'000'000);
        }
    }
    bool date_on = v.options.start_date.has_value();
    if (ImGui::Checkbox(pick(kDate, lang), &date_on)) {
        v.options.start_date = date_on ? std::optional<std::array<unsigned, 3>>{{1U, 4U, 1U}} : std::nullopt;
    }
    if (v.options.start_date) {
        auto& d = *v.options.start_date;
        std::array<int, 3> date{static_cast<int>(d[0]), static_cast<int>(d[1]), static_cast<int>(d[2])};
        if (ImGui::InputInt3("##date", date.data())) {
            d = {static_cast<unsigned>(std::clamp(date[0], 1, 999)), static_cast<unsigned>(std::clamp(date[1], 1, 12)),
                 static_cast<unsigned>(std::clamp(date[2], 1, 31))};
        }
    }
    if (ImGui::InputTextMultiline(pick(kDescDe, lang), desc_de_.data(), desc_de_.size(), ImVec2(0.0F, 60.0F))) {
        v.options.description_de = desc_de_.data();
    }
    if (ImGui::InputTextMultiline(pick(kDescEn, lang), desc_en_.data(), desc_en_.size(), ImVec2(0.0F, 60.0F))) {
        v.options.description_en = desc_en_.data();
    }

    ImGui::Separator();
    const std::optional<std::string> invalid = editor::check_scenario_options(v.options);
    if (invalid) {
        ImGui::TextColored(ImVec4(1.0F, 0.4F, 0.3F, 1.0F), "%s", invalid->c_str());
    }
    std::optional<ScenarioEdit> out;
    ImGui::BeginDisabled(!modified() || invalid.has_value());
    if (ImGui::Button(pick(kApply, lang))) {
        out = scenario_edit(base_, edit_);
    }
    ImGui::SameLine();
    if (ImGui::Button(pick(kReset, lang))) {
        reset(*doc);
    }
    ImGui::EndDisabled();
    ImGui::TextWrapped("%s", pick(kHint, lang));
    return out;
}

}  // namespace oa4::editor_ui
