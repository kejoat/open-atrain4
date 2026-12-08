#include "oa4/app/insight_window.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "oa4/app/app_window.hpp"
#include "oa4/app/help_window.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/title_flow.hpp"

namespace oa4::app {
namespace {

namespace col = ui::colour;

constexpr std::int32_t kLeft = 16;
constexpr std::int32_t kViewY = 30;   // first row below the title bar
constexpr std::int32_t kPitch = 16;   // one ASC16L row
constexpr std::int32_t kHeadH = 20;   // the sort buttons
constexpr std::int32_t kFooter = 44;  // rule, two hint lines, the OK button and the bottom margin
constexpr std::int32_t kScrollX = InsightWindow::kWidth - kLeft - 13;
constexpr std::int32_t kRight = kScrollX - 6;
constexpr std::int32_t kButtonW = 64;
constexpr std::int32_t kButtonH = 22;
constexpr std::size_t kMinRows = 6;
static_assert(kLeft + kHelpHintWidth <= InsightWindow::kWidth - kLeft - kButtonW - 8);

// Graph geometry (window relative).
constexpr std::int32_t kSeriesY = 32;
constexpr std::int32_t kSeriesW = 136;
constexpr std::int32_t kRangeY = 60;
constexpr std::int32_t kRangeW = 100;

struct Tr {
    std::string_view de;
    std::string_view en;
};

std::string_view tr(Language l, const Tr& t) {
    return l == Language::de ? t.de : t.en;
}

std::string game(Language l, const Tr& t) {
    return to_game_text(tr(l, t));
}

ui::HitEntry box(std::uint16_t id, const render::Rect& r, std::uint16_t flags = ui::kFlagHoverGrey) {
    return ui::make_box(ui::kHitOffset, id, r.x, r.y, r.x + r.w - 1, r.y + r.h - 1, flags);
}

struct Column {
    std::int32_t x;
    std::int32_t w;
    bool right;  // numbers
    Tr caption;
};

constexpr std::array<Column, kVehicleColumnCount> kVehicleColumns{{{16, 88, false, {"NR", "NO"}},
                                                                   {108, 56, false, {"TYP", "TYPE"}},
                                                                   {168, 72, false, {"ALTER", "AGE"}},
                                                                   {244, 96, true, {"GEWINN", "PROFIT"}},
                                                                   {344, 96, true, {"VORJAHR", "LAST YR"}},
                                                                   {444, 48, true, {"AUSL.", "LOAD"}},
                                                                   {496, 76, false, {"STATUS", "STATUS"}}}};
constexpr std::array<Column, kStationColumnCount> kStationColumns{{{16, 152, false, {"NAME", "NAME"}},
                                                                   {172, 64, false, {"ART", "TYPE"}},
                                                                   {240, 88, true, {"PASSAG.", "PASS."}},
                                                                   {332, 88, true, {"FRACHT", "FREIGHT"}},
                                                                   {424, 72, true, {"ERTRAG", "REVENUE"}},
                                                                   {500, 72, true, {"EINZUG", "DEMAND"}}}};
static_assert(kVehicleColumns.back().x + kVehicleColumns.back().w <= kRight);
static_assert(kStationColumns.back().x + kStationColumns.back().w <= kRight);

constexpr std::array<Tr, 4> kSeriesNames{
    {{"KASSE", "CASH"}, {"GEWINN", "PROFIT"}, {"EINWOHNER", "POPULATION"}, {"KURS", "SHARE PRICE"}}};
constexpr std::array<Tr, 3> kRangeNames{{{"1 JAHR", "1 YEAR"}, {"5 JAHRE", "5 YEARS"}, {"ALLES", "ALL"}}};

std::string money_cell(std::int64_t units, Language l) {
    return to_game_text(short_number(units * 10, l == Language::de));  // units of 10 DM -> DM
}

std::string age_cell(std::int32_t months, Language l) {
    return std::format("{}{} {}M", months / 12, l == Language::de ? "J" : "Y", months % 12);
}

std::string_view caption_text(InsightKind kind, Language l) {
    switch (kind) {
        case InsightKind::vehicles:
            return tr(l, {"FAHRZEUGE", "VEHICLES"});
        case InsightKind::stations:
            return tr(l, {"STATIONEN", "STATIONS"});
        case InsightKind::history:
            return tr(l, {"VERLAUF", "HISTORY"});
    }
    return {};
}

// The edition's money word in the hints (#385): the DM, dollars of the US CD, pounds of the English floppy.
std::string_view currency_word(sim::Currency c, Language l) {
    switch (c) {
        case sim::Currency::usd:
            return tr(l, {"DOLLAR", "DOLLARS"});
        case sim::Currency::gbp:
            return tr(l, {"PFUND", "POUNDS"});
        case sim::Currency::dm:
        case sim::Currency::dm_floppy:
            break;
    }
    return "DM";
}

std::string with_currency(std::string_view text, sim::Currency c, Language l) {
    std::string out(text);
    const std::string_view word = currency_word(c, l);
    for (std::size_t at = out.find(" DM"); at != std::string::npos; at = out.find(" DM", at + 1 + word.size())) {
        if (const std::size_t end = at + 3; end < out.size() && out[end] != '.' && out[end] != ',' && out[end] != ' ') {
            continue;  // part of a longer word
        }
        out.replace(at + 1, 2, word);
    }
    return out;
}

std::vector<std::string> hint_lines_impl(InsightKind kind, Language l, sim::Currency currency) {
    std::array<Tr, 2> lines;
    switch (kind) {
        case InsightKind::vehicles:
            lines = {{{"KOPFZEILE KLICKEN ODER TASTEN 1-7: SORTIEREN. ZEILE KLICKEN: ZUM FAHRZEUG.",
                       "CLICK A HEADING OR PRESS 1-7 TO SORT. CLICK A ROW TO GO TO THE VEHICLE."},
                      {"GEWINN: EINNAHMEN MINUS LAUFENDE KOSTEN IM GESCHAEFTSJAHR (AB APRIL), IN DM.",
                       "PROFIT: REVENUE LESS RUNNING COSTS OF THE FISCAL YEAR (FROM APRIL), IN DM."}}};
            break;
        case InsightKind::stations:
            lines = {{{"KOPFZEILE KLICKEN ODER TASTEN 1-6: SORTIEREN. ZEILE KLICKEN: ZUR STATION.",
                       "CLICK A HEADING OR PRESS 1-6 TO SORT. CLICK A ROW TO GO TO THE STATION."},
                      {"EINZUG: BEDARF DES STADTBLOCKS UNTER DER STATION ZUR AKTUELLEN STUNDE.",
                       "DEMAND: PASSENGER DEMAND OF THE CITY BLOCK UNDER THE STATION THIS HOUR."}}};
            break;
        case InsightKind::history:
            lines = {{{"TASTEN 1-4: KURVE, 5-7: ZEITRAUM. EIN WERT PRO SPIELMONAT, GEWINN = RUECKLAGEN.",
                       "KEYS 1-4: CURVE, 5-7: TIME RANGE. ONE VALUE PER GAME MONTH, PROFIT = RETAINED."},
                      {"GELD IN DM. DIE ZEIT IST DAS SPIELJAHR / DER SPIELMONAT.",
                       "MONEY IN DM. TIME IS THE GAME YEAR / MONTH."}}};
            break;
    }
    std::vector<std::string> out;
    for (const Tr& t : lines) {
        out.push_back(to_small_text(to_game_text(with_currency(tr(l, t), currency, l))));
    }
    return out;
}

}  // namespace

std::vector<std::string> insight_hint_lines(InsightKind kind, Language language, sim::Currency currency) {
    return hint_lines_impl(kind, language, currency);
}

KeyAction insight_key_action(InsightKind kind) noexcept {
    switch (kind) {
        case InsightKind::vehicles:
            return KeyAction::vehicle_list;
        case InsightKind::stations:
            return KeyAction::station_list;
        case InsightKind::history:
            break;
    }
    return KeyAction::history_graph;
}

std::size_t InsightWindow::row_count() const noexcept {
    switch (kind_) {
        case InsightKind::vehicles:
            return vehicles_.size();
        case InsightKind::stations:
            return stations_.size();
        case InsightKind::history:
            break;
    }
    return 0;
}

std::size_t InsightWindow::column_count() const noexcept {
    return kind_ == InsightKind::vehicles   ? kVehicleColumnCount
           : kind_ == InsightKind::stations ? kStationColumnCount
                                            : 0;
}

bool InsightWindow::open(ui::Desktop& desk, Language language, InsightKind kind, const sim::GameState& state,
                         const sim::transport::Network* net, const Insights& insights, sim::Currency currency) {
    if (open_) {
        close(desk);
    }
    language_ = language;
    currency_ = currency;
    kind_ = kind;
    vehicles_.clear();
    stations_.clear();
    samples_.clear();
    sort_column_ = 0;
    descending_ = false;
    series_ = HistorySeries::cash;
    range_ = HistoryRange::all;
    now_months_ = state.year * 12 + static_cast<std::int32_t>(state.month);
    if (kind == InsightKind::history) {
        samples_ = insights.samples();
    } else if (net != nullptr && kind == InsightKind::vehicles) {
        vehicles_ = vehicle_rows(insights, state, *net);
        sort_vehicle_rows(vehicles_, VehicleColumn::number, false);
    } else if (net != nullptr) {
        stations_ = station_rows(state, *net);
        sort_station_rows(stations_, StationColumn::name, false);
    }
    const render::Size canvas = desk.canvas().framebuffer().size();
    std::int32_t height = 0;
    if (kind == InsightKind::history) {
        height = 300 + kFooter;
        visible_ = 0;
    } else {
        const std::int32_t chrome = kViewY + kHeadH + 4 + kFooter;
        const auto want = static_cast<std::int32_t>(std::max(row_count(), kMinRows));
        const std::int32_t room = std::max<std::int32_t>(1, (canvas.h - 32 - chrome) / kPitch);
        visible_ = static_cast<std::size_t>(std::min(want, room));
        height = chrome + static_cast<std::int32_t>(visible_) * kPitch;
    }
    rect_ = {(canvas.w - kWidth) / 2, std::max(16, (canvas.h - height) / 2), kWidth, height};
    top_ = 0;
    OA4_LOG_SCOPE("InsightWindow::open", "kind={} vehicles={} stations={} samples={} visible={} rect={},{} {}x{}",
                  static_cast<int>(kind), vehicles_.size(), stations_.size(), samples_.size(), visible_, rect_.x,
                  rect_.y, rect_.w, rect_.h);
    {
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        if (!desk.stack().save(desk.canvas(), kSaveId, rect_.x, rect_.y, rect_.w, rect_.h)) {
            OA4_LOG_WARN("app", "insight window not opened: no free background slot ({} used)", desk.stack().used());
            return false;
        }
    }
    open_ = true;
    draw(desk);
    OA4_LOG_INFO("app", "insight window {} opened", static_cast<int>(kind));
    return true;
}

void InsightWindow::close(ui::Desktop& desk) {
    if (!open_) {
        return;
    }
    {
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        desk.stack().restore(desk.canvas(), kSaveId, rect_.x, rect_.y);
    }
    open_ = false;
    OA4_LOG_INFO("app", "insight window {} closed", static_cast<int>(kind_));
}

void InsightWindow::sort_by(std::size_t column) {
    if (column >= column_count()) {
        return;
    }
    descending_ = column == sort_column_ ? !descending_ : false;
    sort_column_ = column;
    if (kind_ == InsightKind::vehicles) {
        sort_vehicle_rows(vehicles_, static_cast<VehicleColumn>(column), descending_);
    } else {
        sort_station_rows(stations_, static_cast<StationColumn>(column), descending_);
    }
    top_ = 0;
    OA4_LOG_DEBUG("app", "insight list sorted by column {} {}", column, descending_ ? "descending" : "ascending");
}

void InsightWindow::scroll(ui::Desktop& desk, std::ptrdiff_t lines) {
    const auto to = std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(top_) + lines, 0,
                                               static_cast<std::ptrdiff_t>(max_top()));
    if (static_cast<std::size_t>(to) == top_) {
        return;
    }
    top_ = static_cast<std::size_t>(to);
    draw(desk);
}

void InsightWindow::wheel(ui::Desktop& desk, int notches) {
    if (open_) {
        scroll(desk, -notches);
    }
}

std::optional<InsightJump> InsightWindow::activate(ui::Desktop& desk, std::uint16_t id) {
    if (!open_) {
        return std::nullopt;
    }
    if (id == kOk) {
        close(desk);
        return std::nullopt;
    }
    if (id == kScrollUp || id == kScrollDown) {
        scroll(desk, id == kScrollUp ? -1 : 1);
        return std::nullopt;
    }
    if (kind_ == InsightKind::history) {
        if (id >= kSeriesFirst && id < kSeriesFirst + kHistorySeriesCount) {
            series_ = static_cast<HistorySeries>(id - kSeriesFirst);
            draw(desk);
        } else if (id >= kRangeFirst && id < kRangeFirst + 3) {
            range_ = static_cast<HistoryRange>(id - kRangeFirst);
            draw(desk);
        }
        return std::nullopt;
    }
    if (id >= kHeaderFirst && id < kHeaderFirst + column_count()) {
        sort_by(id - kHeaderFirst);
        draw(desk);
        return std::nullopt;
    }
    if (id >= kRowFirst && id < kRowFirst + visible_) {
        const std::size_t row = top_ + (id - kRowFirst);
        if (row >= row_count()) {
            return std::nullopt;
        }
        InsightJump jump;
        if (kind_ == InsightKind::vehicles) {
            const VehicleRow& v = vehicles_[row];
            jump = {.target = InsightJump::Target::vehicle, .index = v.slot, .x = v.x, .y = v.y, .level = v.level};
        } else {
            const StationRow& s = stations_[row];
            jump = {.target = s.bus ? InsightJump::Target::bus_stop : InsightJump::Target::station,
                    .index = s.index,
                    .x = s.x,
                    .y = s.y,
                    .level = s.level};
        }
        OA4_LOG_INFO("app", "insight list: jump to {} {} at ({}, {}) level {}", static_cast<int>(jump.target),
                     jump.index, jump.x, jump.y, jump.level);
        close(desk);
        return jump;
    }
    return std::nullopt;
}

std::optional<InsightJump> InsightWindow::update(ui::Desktop& desk) {
    if (!open_) {
        return std::nullopt;
    }
    ui::InputRouter& in = desk.input();
    const auto page = static_cast<std::ptrdiff_t>(std::max<std::size_t>(1, visible_ > 1 ? visible_ - 1 : 1));
    while (const std::optional<ui::KeyInput> k = in.take_key()) {
        const bool plain = !k->shift_left && !k->shift_right && !k->ctrl && !k->alt;
        if (key_matches(insight_key_action(kind_), *k) ||
            (plain && (k->key == ui::Key::escape || k->key == ui::Key::del))) {
            close(desk);
            in.clear_presses();
            return std::nullopt;
        }
        if (plain && k->key == ui::Key::character && k->ch >= '1' && k->ch <= '9') {
            const auto n = static_cast<std::uint16_t>(k->ch - '1');
            if (kind_ == InsightKind::history) {
                if (n < kHistorySeriesCount) {
                    static_cast<void>(activate(desk, static_cast<std::uint16_t>(kSeriesFirst + n)));
                } else if (n < kHistorySeriesCount + 3) {
                    static_cast<void>(
                        activate(desk, static_cast<std::uint16_t>(kRangeFirst + n - kHistorySeriesCount)));
                }
            } else if (n < column_count()) {
                static_cast<void>(activate(desk, static_cast<std::uint16_t>(kHeaderFirst + n)));
            }
            continue;
        }
        switch (k->key) {
            case ui::Key::up:
                scroll(desk, -1);
                break;
            case ui::Key::down:
                scroll(desk, 1);
                break;
            case ui::Key::page_up:
                scroll(desk, -page);
                break;
            case ui::Key::page_down:
                scroll(desk, page);
                break;
            case ui::Key::home:
                scroll(desk, -static_cast<std::ptrdiff_t>(row_count()));
                break;
            case ui::Key::end:
                scroll(desk, static_cast<std::ptrdiff_t>(row_count()));
                break;
            default:
                break;
        }
    }
    if (kind_ != InsightKind::history && scrolls()) {  // the thumb and the track with the mouse (#345)
        if (const auto to = drag_.follow(desk.input(), {rect_.x, rect_.y}, column_, top_, visible_, row_count())) {
            scroll(desk, static_cast<std::ptrdiff_t>(*to) - static_cast<std::ptrdiff_t>(top_));
        }
        drag_.refresh(desk, {rect_.x, rect_.y}, column_, top_, visible_, row_count());
    }
    const std::array<const ui::HitTable*, 1> tables{&hits_};
    const ui::PollResult r = desk.poll({.dx = rect_.x, .dy = rect_.y, .tables = tables});
    if (r.code == ui::event::escape) {  // a right click
        close(desk);
        return std::nullopt;
    }
    if (r.code != 0) {
        return activate(desk, static_cast<std::uint16_t>(r.code));
    }
    return std::nullopt;
}

void InsightWindow::draw(ui::Desktop& desk) {
    const ui::CursorPause pause(desk);
    desk.hover().clear(desk.canvas());
    ui::Canvas& c = desk.canvas();
    const ui::FmtFonts& fonts = desk.resources().fonts;
    const render::Point at{rect_.x, rect_.y};
    draw_window_frame(c, fonts, rect_, to_game_text(caption_text(kind_, language_)));
    hits_.clear();
    if (kind_ == InsightKind::history) {
        draw_graph(desk);
    } else {
        draw_table(desk);
    }
    // Footer: a rule, the hint in the small font, OK.
    const std::int32_t foot = rect_.h - kFooter + 3;
    c.box(at.x + kLeft, at.y + foot, at.x + rect_.w - kLeft - 1, at.y + foot, col::grey);
    if (fonts.asc08s != nullptr) {
        std::int32_t y = foot + 8;
        for (const std::string& hint : insight_hint_lines(kind_, language_, currency_)) {
            ui::draw_text8(c, *fonts.asc08s, hint, at.x + kLeft, at.y + y, col::black);
            y += 11;
        }
    }
    const render::Rect ok{rect_.w - kLeft - kButtonW, foot + 9, kButtonW, kButtonH};
    draw_button(c, fonts, {at.x + ok.x, at.y + ok.y, ok.w, ok.h}, text(Text::ok, language_));
    hits_.push_back(box(kOk, ok));
    hits_.push_back(ui::HitEntry{});
    if (kind_ != InsightKind::history && scrolls()) {
        const std::int32_t view_h = static_cast<std::int32_t>(visible_) * kPitch;
        const std::int32_t top_y = kViewY + kHeadH + 4;
        const std::int32_t down_y = top_y + view_h - 21;
        const ui::ScrollColumn column{.up = {kScrollX, top_y, 13, 21},
                                      .down = {kScrollX, down_y, 13, 21},
                                      .track = {kScrollX, top_y + 21, 13, down_y - top_y - 21}};
        ui::add_scroll_column_hits(hits_, column, kScrollUp, kScrollDown);
        column_ = column;
        ui::draw_scroll_column(desk, at, column, top_, visible_, row_count(), drag_.thumb_held());
    }
}

void InsightWindow::draw_table(ui::Desktop& desk) {
    ui::Canvas& c = desk.canvas();
    const ui::FmtFonts& fonts = desk.resources().fonts;
    const render::Point at{rect_.x, rect_.y};
    const bool vehicles = kind_ == InsightKind::vehicles;
    const std::size_t cols = column_count();
    for (std::size_t i = 0; i < cols; ++i) {
        const Column& col_def = vehicles ? kVehicleColumns[i] : kStationColumns[i];
        const render::Rect r{col_def.x, kViewY, col_def.w, kHeadH};
        const render::Rect abs{at.x + r.x, at.y + r.y, r.w, r.h};
        const std::string label = game(language_, col_def.caption);
        if (i == sort_column_) {
            draw_value_box(c, abs);  // the sorted column: white
            draw_label(c, fonts, {abs.x + 4, abs.y + 2}, label);
            // The direction: a small triangle at the right edge, pointing up for ascending.
            const std::int32_t cx = abs.x + abs.w - 9;
            const std::int32_t cy = abs.y + 10;
            for (std::int32_t k = 0; k < 4; ++k) {
                const std::int32_t row = descending_ ? cy - 2 + k : cy + 1 - k;
                c.line(cx - (descending_ ? 3 - k : k), row, cx + (descending_ ? 3 - k : k), row, col::black);
            }
        } else {
            draw_button(c, fonts, abs, label);
        }
        hits_.push_back(box(static_cast<std::uint16_t>(kHeaderFirst + i), r));
    }
    const std::int32_t rows_y = kViewY + kHeadH + 4;
    if (row_count() == 0) {
        const std::string empty =
            game(language_, vehicles ? Tr{"KEINE FAHRZEUGE", "NO VEHICLES"} : Tr{"KEINE STATIONEN", "NO STATIONS"});
        draw_label(c, fonts, {at.x + kLeft, at.y + rows_y + 2}, empty);
        return;
    }
    const bool de = language_ == Language::de;
    for (std::size_t i = 0; i < visible_ && top_ + i < row_count(); ++i) {
        const std::int32_t y = at.y + rows_y + static_cast<std::int32_t>(i) * kPitch;
        std::array<std::string, kVehicleColumnCount> cells;
        if (vehicles) {
            const VehicleRow& v = vehicles_[top_ + i];
            cells[0] = v.name.empty() ? std::format("{}", v.slot + 1) : v.name;
            cells[1] = game(language_, v.bus ? Tr{"BUS", "BUS"} : Tr{"ZUG", "TRAIN"});
            cells[2] = age_cell(v.age_months, language_);
            cells[3] = money_cell(v.profit_year, language_);
            cells[4] = money_cell(v.profit_last, language_);
            cells[5] = v.load_permille < 0 ? "-" : std::format("{}%", v.load_permille / 10);
            cells[6] = std::string{vehicle_status_text(v, de)};
        } else {
            const StationRow& s = stations_[top_ + i];
            cells[0] = s.name;
            cells[1] = game(language_, s.bus ? Tr{"HALTE", "STOP"} : Tr{"BAHNHOF", "STATION"});
            cells[2] = to_game_text(short_number(s.passengers, de));
            cells[3] = s.bus ? "-" : to_game_text(short_number(s.freight, de));
            cells[4] = money_cell(s.revenue, language_);
            cells[5] = to_game_text(short_number(s.catchment, de));
        }
        for (std::size_t k = 0; k < cols; ++k) {
            const Column& col_def = vehicles ? kVehicleColumns[k] : kStationColumns[k];
            const std::size_t room = static_cast<std::size_t>(col_def.w / 8);
            const std::string cell = cells[k].size() > room ? cells[k].substr(0, room) : cells[k];
            if (col_def.right) {
                draw_label_right(c, fonts, at.x + col_def.x + col_def.w, y + 1, cell);
            } else {
                draw_label(c, fonts, {at.x + col_def.x, y + 1}, cell);
            }
        }
        hits_.push_back(box(static_cast<std::uint16_t>(kRowFirst + i),
                            {kLeft, rows_y + static_cast<std::int32_t>(i) * kPitch, kRight - kLeft, kPitch}));
    }
}

void InsightWindow::draw_graph(ui::Desktop& desk) {
    ui::Canvas& c = desk.canvas();
    const ui::FmtFonts& fonts = desk.resources().fonts;
    const render::Point at{rect_.x, rect_.y};
    const bool de = language_ == Language::de;
    for (std::size_t i = 0; i < kHistorySeriesCount; ++i) {
        const render::Rect r{kLeft + static_cast<std::int32_t>(i) * (kSeriesW + 8), kSeriesY, kSeriesW, kHeadH};
        const render::Rect abs{at.x + r.x, at.y + r.y, r.w, r.h};
        const std::string label = game(language_, kSeriesNames[i]);
        if (static_cast<std::size_t>(series_) == i) {
            draw_value_box(c, abs);
            draw_label(c, fonts, {abs.x + (abs.w - 8 * static_cast<std::int32_t>(label.size())) / 2, abs.y + 2}, label);
        } else {
            draw_button(c, fonts, abs, label);
        }
        hits_.push_back(box(static_cast<std::uint16_t>(kSeriesFirst + i), r));
    }
    for (std::size_t i = 0; i < 3; ++i) {
        const render::Rect r{kLeft + static_cast<std::int32_t>(i) * (kRangeW + 8), kRangeY, kRangeW, kHeadH};
        const render::Rect abs{at.x + r.x, at.y + r.y, r.w, r.h};
        const std::string label = game(language_, kRangeNames[i]);
        if (static_cast<std::size_t>(range_) == i) {
            draw_value_box(c, abs);
            draw_label(c, fonts, {abs.x + (abs.w - 8 * static_cast<std::int32_t>(label.size())) / 2, abs.y + 2}, label);
        } else {
            draw_button(c, fonts, abs, label);
        }
        hits_.push_back(box(static_cast<std::uint16_t>(kRangeFirst + i), r));
    }
    // The plot: a white field with a line per sample.
    const render::Rect plot{at.x + 88, at.y + 92, kWidth - 88 - kLeft - 8, 176};
    draw_value_box(c, plot);
    const std::span<const HistorySample> window = history_window(samples_, range_);
    if (window.empty()) {
        draw_label(c, fonts, {plot.x + 12, plot.y + 80}, game(language_, {"NOCH KEINE MESSWERTE", "NO SAMPLES YET"}));
        return;
    }
    std::int64_t lo = history_value(window.front(), series_);
    std::int64_t hi = lo;
    for (const HistorySample& s : window) {
        lo = std::min(lo, history_value(s, series_));
        hi = std::max(hi, history_value(s, series_));
    }
    const bool money = series_ == HistorySeries::cash || series_ == HistorySeries::profit;
    const std::int64_t unit = money ? 10 : 1;  // money is in units of 10 DM
    const std::int32_t inner_w = plot.w - 8;
    const std::int32_t inner_h = plot.h - 8;
    const auto y_of = [&](std::int64_t v) {
        if (hi == lo) {
            return plot.y + 4 + inner_h / 2;
        }
        return plot.y + 4 + inner_h - 1 - static_cast<std::int32_t>((v - lo) * (inner_h - 1) / (hi - lo));
    };
    for (std::int32_t g = 1; g <= 3; ++g) {  // quarter lines
        c.line(plot.x + 4, plot.y + 4 + (inner_h - 1) * g / 4, plot.x + plot.w - 5, plot.y + 4 + (inner_h - 1) * g / 4,
               col::grey);
    }
    if (lo < 0 && hi > 0) {
        c.line(plot.x + 4, y_of(0), plot.x + plot.w - 5, y_of(0), col::dark);  // the zero line
    }
    const auto x_of = [&](std::size_t i) {
        return window.size() == 1
                   ? plot.x + 4 + inner_w / 2
                   : plot.x + 4 +
                         static_cast<std::int32_t>(i) * (inner_w - 1) / static_cast<std::int32_t>(window.size() - 1);
    };
    for (std::size_t i = 0; i < window.size(); ++i) {
        const std::int32_t x = x_of(i);
        const std::int32_t y = y_of(history_value(window[i], series_));
        if (i > 0) {
            const std::int32_t px = x_of(i - 1);
            const std::int32_t py = y_of(history_value(window[i - 1], series_));
            c.line(px, py, x, y, col::black);
            c.line(px, py + 1, x, y + 1, col::black);  // two pixels thick
        } else {
            c.box(x - 1, y - 1, x + 1, y + 1, col::black);
        }
    }
    // Axis labels (small font): top, middle and bottom value, and the dates of the first and the last sample.
    if (fonts.asc08s != nullptr) {
        const auto label = [&](std::int64_t v, std::int32_t y) {
            const std::string t = to_small_text(to_game_text(short_number(v * unit, de)));
            ui::draw_text8(c, *fonts.asc08s, t, at.x + 84 - small_text_width(t), y, col::black);
        };
        label(hi, plot.y);
        label(lo + (hi - lo) / 2, plot.y + plot.h / 2 - 4);
        label(lo, plot.y + plot.h - 8);
        const auto date = [&](const HistorySample& s) {
            return to_small_text(to_game_text(std::format("{}{}/{:02}", de ? "J" : "Y", s.year, s.month)));
        };
        ui::draw_text8(c, *fonts.asc08s, date(window.front()), plot.x, plot.y + plot.h + 4, col::black);
        const std::string last = date(window.back());
        ui::draw_text8(c, *fonts.asc08s, last, plot.x + plot.w - small_text_width(last), plot.y + plot.h + 4,
                       col::black);
    }
}

}  // namespace oa4::app
