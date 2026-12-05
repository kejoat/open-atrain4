#include "oa4/app/rule_page.hpp"

#include <algorithm>
#include <array>

#include "oa4/core/log.hpp"

namespace oa4::app {

namespace {

constexpr std::size_t kMaxDigits = 11;  // 10 billion DM = the largest amount field

constexpr std::array<RuleGroup, 7> kGroups{{
    {"economy", "Wirtschaft", "Economy"},
    {"land", "Grundstückswert", "Land value"},
    {"transport", "Verkehr", "Transport"},
    {"construction", "Bau", "Construction"},
    {"city", "Stadtwachstum", "City growth"},
    {"market", "Börse", "Stock market"},
    {"news", "Nachrichten", "News"},
}};

struct Label {
    std::string_view id;
    std::string_view de;
    std::string_view en;
};

// At most 26 characters (the value button starts at column 36 of the window).
constexpr std::array kLabels{
    Label{"fix.economy.saturating_cash", "Kasse: Überlauf abfangen", "Cash: clamp bookings"},
    Label{"fix.economy.stop_upkeep_size", "Haltestellen-Unterhalt", "Bus stop upkeep size"},
    Label{"fix.economy.dividend_signed_change", "Dividende bei Kursfall", "Dividend on falling price"},
    Label{"fix.economy.leap_day_loans", "Kredit am 29. Februar", "Loans due 29 February"},
    Label{"fix.economy.keep_tax_on_load", "Steuer beim Laden", "Tax kept on load"},
    Label{"fix.economy.no_milestone_marker", "Kein Meilenstein-Marker", "No milestone marker"},
    Label{"fix.economy.vehicle_value_sell_mode", "Fahrzeugwert ohne Verkauf", "Vehicle value, no sell"},
    Label{"fix.land.valuation_xy", "Grundstück: Zellenwert", "Land cell valuation"},
    Label{"fix.land.last_row", "Grundstück: letzte Reihe", "Land: last map row"},
    Label{"fix.transport.station_track_field", "Bahnhof: Gleisfeld", "Station track field"},
    Label{"fix.transport.schedule_12_13", "Fahrplan 12 und 13", "Schedule 12 and 13"},
    Label{"fix.transport.station_revenue_stat", "Bahnhof: Ertragsstatistik", "Station revenue stat"},
    Label{"fix.transport.boarding_cost_category", "Einstiegskosten Bus", "Bus boarding cost"},
    Label{"fix.transport.freight_income", "Frachteinnahmen", "Freight income"},
    Label{"fix.transport.no_self_block", "Keine Selbstblockade", "No self-blocking"},
    Label{"fix.transport.bus_sale", "Bus verkaufen ohne Kasse", "Sell bus without cash"},
    Label{"fix.transport.removal_fee", "Abbaugebühr Fahrzeug", "Vehicle removal fee"},
    Label{"fix.transport.bus_on_monorail", "Bus nicht auf Monorail", "No bus on monorail"},
    Label{"fix.transport.reversal_sprites", "Wendebilder", "Reversal sprites"},
    Label{"fix.transport.station_stat_cap", "Bahnhofsstatistik: Grenze", "Station stat limit"},
    Label{"fix.transport.signed_demand", "Negative Nachfrage", "Negative demand"},
    Label{"fix.construction.drag_price_overflow", "Ziehpreis: Überlauf", "Drag price overflow"},
    Label{"fix.construction.slope_price", "Hangpreis prüfen", "Slope price test"},
    Label{"fix.construction.station_price", "Bahnhofspreis prüfen", "Station price test"},
    Label{"fix.city.growth_period", "Wachstum: 100 Plätze", "Growth: 100 slots"},
    Label{"fix.city.jitter_range_check", "Wachstum: Kartenrand", "Growth: map edge"},
    Label{"fix.city.all_building_types", "Alle Gebäudetypen", "All building types"},
    Label{"fix.city.material_check", "Materialprüfung", "Material check"},
    Label{"fix.city.growth_view_independent", "Wachstum ohne Ansicht", "Growth ignores view"},
    Label{"fix.city.stats_start_at_zero", "Stadtstatistik ab Null", "City stats start at 0"},
    Label{"fix.market.stock_base_prices", "Aktien-Basispreise", "Stock base prices"},
    Label{"fix.market.percent_overflow", "Börse: Prozent-Überlauf", "Market percent overflow"},
    Label{"fix.market.takeover_check", "Übernahmeprüfung", "Takeover check"},
    Label{"fix.market.takeover_warning", "Übernahmewarnung", "Takeover warning"},
    Label{"fix.market.sell_fee", "Verkaufsgebühr Aktien", "Share sale fee"},
    Label{"fix.news.price_op_overflow", "Nachrichten: Kursüberlauf", "News price overflow"},
    Label{"fix.news.keep_scenario", "Nachricht 0x40: Szenario", "News 0x40: scenario"},
    Label{"fix.news.group_counter_floor", "Nachrichten-Zähler", "News group counter"},
    Label{"fix.news.summer_mask", "Sommer-Nachrichten", "Summer news"},
    Label{"fix.news.pick_any_candidate", "Nachrichten-Auswahl", "News pick"},
    Label{"fix.news.cooldown_replace", "Nachrichten-Pause", "News cooldown"},
    Label{"tweak.bank_always_open", "Bank immer geöffnet", "Bank always open"},
    Label{"tweak.no_tax", "Keine Steuer", "No tax"},
    Label{"tweak.monthly_payment", "Monatliche Zahlung", "Monthly payment"},
    Label{"tweak.monthly_payment.amount", "Betrag", "Amount"},
    Label{"tweak.cash_floor", "Mindestkasse", "Cash floor"},
    Label{"tweak.cash_floor.amount", "Betrag", "Amount"},
    Label{"tweak.higher_loan_limit", "Höherer Kreditrahmen", "Higher loan limit"},
    Label{"tweak.higher_loan_limit.percent", "Prozent der Aktiva", "Percent of assets"},
    Label{"tweak.real_time_rng", "Echtzeit-Zufall", "Real-time random"},
};

bool ends_with(std::string_view s, std::string_view suffix) noexcept {
    return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

// "fix.<area>.<name>" -> area.
std::string_view area_of(std::string_view id) noexcept {
    if (!id.starts_with("fix.")) {
        return {};
    }
    id.remove_prefix(4);
    return id.substr(0, id.find('.'));
}

// Amount fields are shown and typed in DM (a unit is 10 DM).
bool is_amount(const sim::OptionInfo& info) noexcept {
    return ends_with(info.id, ".amount");
}

}  // namespace

std::span<const RuleGroup> rule_groups() noexcept {
    return kGroups;
}

std::string rule_option_label(std::string_view id, Language language) {
    for (const Label& l : kLabels) {
        if (l.id == id) {
            return to_game_text(language == Language::de ? l.de : l.en);
        }
    }
    return {};
}

RulePage::RulePage(sim::RuleOptions& options, Language language, bool read_only, std::span<const RuleGroup> groups)
    : options_(&options), language_(language), read_only_(read_only), groups_(groups) {
    group_expanded_.assign(groups_.size(), false);
}

std::size_t RulePage::group_of(const sim::OptionInfo& info) const noexcept {
    const std::string_view area = area_of(info.id);
    for (std::size_t g = 0; g < groups_.size(); ++g) {
        if (groups_[g].area == area) {
            return g;
        }
    }
    return groups_.size();
}

RulePage::Tally RulePage::tally_group(std::size_t group) const {
    Tally t;
    if (group >= groups_.size() || !groups_[group].visible) {
        return t;
    }
    for (const sim::OptionInfo& info : sim::option_catalogue()) {
        if (info.kind == sim::OptionKind::fix && group_of(info) == group) {
            ++t.total;
            t.on += sim::option_flag(*options_, info) ? 1U : 0U;
        }
    }
    return t;
}

RulePage::Tally RulePage::tally_all() const {
    Tally t;
    for (std::size_t g = 0; g < groups_.size(); ++g) {
        const Tally gt = tally_group(g);
        t.on += gt.on;
        t.total += gt.total;
    }
    return t;
}

std::string RulePage::tri_state(Tally t) const {
    if (t.on == 0) {
        return text(Text::off, language_);
    }
    return text(t.on == t.total ? Text::on : Text::partly, language_);
}

std::string RulePage::number_text(const sim::OptionInfo& info) const {
    const std::int32_t units = sim::option_number(*options_, info);
    if (is_amount(info)) {
        return format_dm(static_cast<std::int64_t>(units) * 10, language_);
    }
    return std::to_string(units) + " %";
}

std::vector<RuleRow> RulePage::rows() const {
    std::vector<RuleRow> out;
    const auto label_of = [&](const sim::OptionInfo& info) {
        std::string label = rule_option_label(info.id, language_);
        if (label.empty()) {  // a new option without a label: show the id rather than nothing
            label = to_game_text(info.id);
        }
        return label;
    };

    RuleRow master;
    master.kind = RowKind::master;
    master.label = text(Text::fix_bugs, language_);
    master.value = tri_state(tally_all());
    master.expandable = true;
    master.expanded = master_expanded_;
    master.editable = !read_only_;
    out.push_back(std::move(master));

    if (master_expanded_) {
        for (std::size_t g = 0; g < groups_.size(); ++g) {
            if (!groups_[g].visible) {
                continue;
            }
            RuleRow row;
            row.kind = RowKind::group;
            row.label = to_game_text(language_ == Language::de ? groups_[g].de : groups_[g].en);
            row.value = tri_state(tally_group(g));
            row.indent = 1;
            row.expandable = true;
            row.expanded = group_expanded_[g];
            row.editable = !read_only_;
            row.group = g;
            out.push_back(std::move(row));
            if (!group_expanded_[g]) {
                continue;
            }
            for (const sim::OptionInfo& info : sim::option_catalogue()) {
                if (info.kind != sim::OptionKind::fix || group_of(info) != g) {
                    continue;
                }
                RuleRow o;
                o.kind = RowKind::option;
                o.label = label_of(info);
                o.value = text(sim::option_flag(*options_, info) ? Text::on : Text::off, language_);
                o.indent = 2;
                o.editable = !read_only_;
                o.group = g;
                o.info = &info;
                out.push_back(std::move(o));
            }
        }
    }

    RuleRow heading;
    heading.kind = RowKind::heading;
    heading.label = text(Text::tweaks, language_);
    out.push_back(std::move(heading));
    for (const sim::OptionInfo& info : sim::option_catalogue()) {
        if (info.kind != sim::OptionKind::tweak) {
            continue;
        }
        RuleRow r;
        r.info = &info;
        r.label = label_of(info);
        if (info.is_switch()) {
            r.kind = RowKind::option;
            r.value = text(sim::option_flag(*options_, info) ? Text::on : Text::off, language_);
            r.indent = 1;
            r.editable = !read_only_;
            out.push_back(std::move(r));
            continue;
        }
        // A number belongs to its switch and counts only while that switch is on.
        const sim::OptionInfo* parent = sim::find_option(info.parent);
        if (parent == nullptr || !sim::option_flag(*options_, *parent)) {
            continue;
        }
        r.kind = RowKind::number;
        r.indent = 2;
        r.editable = !read_only_;
        r.value = edit_ == &info ? typed_ + "_" : number_text(info);
        out.push_back(std::move(r));
    }
    return out;
}

void RulePage::toggle_expand(const RuleRow& row) {
    finish_edit();
    if (row.kind == RowKind::master) {
        master_expanded_ = !master_expanded_;
    } else if (row.kind == RowKind::group && row.group < group_expanded_.size()) {
        group_expanded_[row.group] = !group_expanded_[row.group];
    }
}

void RulePage::set_group(std::size_t group, bool on) {
    for (const sim::OptionInfo& info : sim::option_catalogue()) {
        if (info.kind == sim::OptionKind::fix && group_of(info) == group) {
            sim::set_option(*options_, info.id, on);
        }
    }
}

void RulePage::activate(const RuleRow& row) {
    finish_edit();
    if (read_only_) {
        return;
    }
    switch (row.kind) {
        case RowKind::master: {
            const Tally t = tally_all();
            const bool on = t.on != t.total;
            for (std::size_t g = 0; g < groups_.size(); ++g) {
                if (groups_[g].visible) {
                    set_group(g, on);
                }
            }
            break;
        }
        case RowKind::group: {
            const Tally t = tally_group(row.group);
            set_group(row.group, t.on != t.total);
            break;
        }
        case RowKind::option:
            if (row.info != nullptr) {
                sim::set_option(*options_, row.info->id, !sim::option_flag(*options_, *row.info));
            }
            break;
        case RowKind::number:
            edit_ = row.info;
            typed_.clear();
            break;
        case RowKind::heading:
            break;
    }
}

bool RulePage::key(char c) {
    if (edit_ == nullptr || read_only_) {
        return false;
    }
    if (c == 8) {  // backspace
        if (!typed_.empty()) {
            typed_.pop_back();
        }
    } else if (c >= '0' && c <= '9' && typed_.size() < kMaxDigits) {
        typed_.push_back(c);
    } else {
        return false;
    }
    if (!typed_.empty()) {
        std::int64_t v = 0;
        for (const char d : typed_) {
            v = v * 10 + (d - '0');
        }
        if (is_amount(*edit_)) {
            v /= 10;
        }
        v = std::clamp<std::int64_t>(v, edit_->min, edit_->max);
        std::string error;
        if (!sim::set_option_number(*options_, edit_->id, v, &error)) {
            OA4_LOG_WARN("app", "option {}: {}", edit_->id, error);
        }
    }
    return true;
}

void RulePage::finish_edit() noexcept {
    edit_ = nullptr;
    typed_.clear();
}

void RulePage::clear_all() {
    finish_edit();
    if (!read_only_) {
        *options_ = sim::RuleOptions{};
    }
}

}  // namespace oa4::app
