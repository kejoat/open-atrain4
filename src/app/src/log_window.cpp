#include "oa4/app/log_window.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <optional>

#include "oa4/app/app_window.hpp"
#include "oa4/app/keymap.hpp"
#include "oa4/app/rule_page.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/title_flow.hpp"

namespace oa4::app {
namespace {

namespace col = ui::colour;

constexpr std::int32_t kLeft = 16;
constexpr std::int32_t kFilterY = 28;  // the filter buttons, below the title bar
constexpr std::int32_t kFilterH = 22;
constexpr std::int32_t kListY = 58;   // first list row
constexpr std::int32_t kPitch = 16;   // one ASC16L row
constexpr std::int32_t kFooter = 44;  // rule, two hint lines, the OK button and the bottom margin
constexpr std::int32_t kSpeakerX = kLeft + 8 * static_cast<std::int32_t>(kLogDateColumns + 1);
constexpr std::int32_t kTextX = kSpeakerX + 8 * static_cast<std::int32_t>(kLogSpeakerColumns + 1);
constexpr std::int32_t kScrollX = LogWindow::kWidth - kLeft - 13;
constexpr std::int32_t kRight = kScrollX - 6;
constexpr std::int32_t kButtonW = 64;
constexpr std::int32_t kButtonH = 22;
constexpr std::uint8_t kOnGreen = 0xCB;  // the toggles' "on" fill, as the tools' selected buttons
constexpr std::size_t kMinVisible = 6;
static_assert(kTextX + 8 * static_cast<std::int32_t>(kLogTextColumns) <= kRight);

struct Tr {
    std::string_view de;
    std::string_view en;
};

std::string_view tr(Language l, const Tr& t) {
    return l == Language::de ? t.de : t.en;
}

ui::HitEntry box(std::uint16_t id, const render::Rect& r, std::uint16_t flags = 0) {
    return ui::make_box(ui::kHitOffset, id, r.x, r.y, r.x + r.w - 1, r.y + r.h - 1, flags);
}

constexpr std::array<Tr, kLogKindCount> kKindLabels{
    {{"NEWS", "NEWS"}, {"BERATER", "ADVISORS"}, {"BANK", "BANK"}, {"BÖRSE", "STOCKS"}, {"BAU", "BUILD"}}};
constexpr std::array<Tr, kLogKindCount> kKindNames{
    {{"NEWS", "NEWS"}, {"BERATER", "ADVISOR"}, {"BANK", "BANK"}, {"BÖRSE", "STOCKS"}, {"BAU", "BUILD"}}};

// Short labels (<= kLogSpeakerColumns) of the speakers of PNAME.TXT: the game's German title, its English title and
// the label per UI language. Own wording; the speaker text itself comes from the player's game data.
struct Speaker {
    std::string_view title_de;
    std::string_view title_en;
    Tr label;
};

constexpr Speaker kSpeakers[]{
    {"BAULEITER", "CONSTRUCTION MANAGER", {"BAULEITER", "SITE MGR"}},
    {"VERGNÜGUNGSPARKLEITER", "AMUSEMENT PARK MANAGER", {"PARKLEITER", "PARK MGR"}},
    {"STADIONMANAGER", "STADIUM MANAGER", {"STADION", "STADIUM"}},
    {"DIREKTOR DES AQUARIUMS", "AQUARIUM DIRECTOR", {"AQUARIUM", "AQUARIUM"}},
    {"HOTELDIREKTOR", "HOTEL DIRECTOR", {"HOTEL", "HOTEL"}},
    {"PENSIONSVERWALTER", "INKEEPER", {"PENSION", "INN"}},
    {"MOTELMANAGER", "MOTEL MANAGER", {"MOTEL", "MOTEL"}},
    {"KAUFHAUSVERWALTER", "DEPARTMENT STORE ADMINISTRATOR", {"KAUFHAUS", "DEPT STORE"}},
    {"RESTAURANTDIREKTOR", "RESTARAUNT DIRECTOR", {"RESTAURANT", "RESTAURANT"}},
    {"GOLFKURSLEITER", "GOLF COURSE MANAGER", {"GOLFPLATZ", "GOLF"}},
    {"SKIORTDIREKTOR", "SKI RESORT DIRECTOR", {"SKIORT", "SKI RESORT"}},
    {"VERWALTER DES JACHTHAFENS", "MARINA ADMINISTRATOR", {"JACHTHAFEN", "MARINA"}},
    {"DENKMALPFLEGER", "LANDMARK COMPTROLLER", {"DENKMAL", "LANDMARK"}},
    {"LEITER DER MESSEHALLE", "EXHIBIT HALL SUPERVISOR", {"MESSEHALLE", "EXPO HALL"}},
    {"WOHNUNGSDIREKTOR", "APARTMENT MANAGER", {"WOHNUNGEN", "APARTMENTS"}},
    {"MIETHAUSVERWALTER", "LEASE BUILDING ADMINISTRATOR", {"MIETHAUS", "LEASE BLDG"}},
    {"WER IST DAS?", "WHO IS THIS??", {"UNBEKANNT", "UNKNOWN"}},
    {"FABRIKDIREKTOR", "FACTORY MANAGER", {"FABRIK", "FACTORY"}},
    {"WARTUNGSLEITER", "MAINTENANCE SUPERVISOR", {"WARTUNG", "MAINTENANCE"}},
    {"STATIONSLEITER", "STATION MASTER", {"STATION", "STATION"}},
    {"BUSLINIENLEITER", "BUS DISPATCHER", {"BUSLINIE", "BUS LINES"}},
    {"BANKBEAMTER", "BANK CLERK", {"BANKBEAMTER", "BANK CLERK"}},
    {"BANKDIREKTOR", "BANK SUPERVISOR", {"BANKDIREKTOR", "BANK MGR"}},
    {"WERTPAPIERMAKLER", "SECURITIES BROKER", {"MAKLER", "BROKER"}},
    {"BÖRSENMANAGER", "STOCK EXCHANGE MANAGER", {"BÖRSE", "EXCHANGE"}},
    {"BUCHHALTUNGSCHEF", "ACCOUNTING MANAGER", {"BUCHHALTUNG", "ACCOUNTING"}},
    {"WIRTSCHAFTSEXPERT", "ECONOMIC ANALYST", {"WIRTSCHAFT", "ECONOMIST"}},
    {"PRIVATSEKRETÄR", "PERSONAL ASSISTANT", {"SEKRETÄR", "SECRETARY"}},
    {"STADTPLANER", "URBAN DEVELOPMENT SPECIALIST", {"STADTPLANER", "PLANNER"}},
};

// The filter buttons: the window's width shared out, one pixel apart.
render::Rect filter_rect(std::size_t i) {
    constexpr std::int32_t total = LogWindow::kWidth - 2 * kLeft;
    constexpr auto n = static_cast<std::int32_t>(kLogKindCount);
    const auto k = static_cast<std::int32_t>(i);
    const std::int32_t x0 = total * k / n;
    const std::int32_t x1 = total * (k + 1) / n;
    return {kLeft + x0, kFilterY, x1 - x0 - 1, kFilterH};
}

}  // namespace

std::string log_date_text(const LogEntry& e) {
    return std::format("{:03}-{:02}-{:02}", e.year, e.month, e.day);
}

std::string log_caption(Language language) {
    return to_game_text(tr(language, {"NACHRICHTEN-LOG", "MESSAGE LOG"}));
}

std::string log_filter_label(LogKind kind, Language language) {
    return to_game_text(tr(language, kKindLabels.at(static_cast<std::size_t>(kind))));
}

std::string log_kind_name(LogKind kind, Language language) {
    return to_game_text(tr(language, kKindNames.at(static_cast<std::size_t>(kind))));
}

std::string log_speaker_label(std::string_view speaker, Language language) {
    std::string who{speaker};
    if (!who.empty() && who.back() == ':') {
        who.pop_back();
    }
    for (const Speaker& sp : kSpeakers) {
        if (who == to_game_text(sp.title_de) || who == to_game_text(sp.title_en)) {
            who = to_game_text(tr(language, sp.label));
            break;
        }
    }
    if (who.size() > kLogSpeakerColumns) {  // an unknown title: cut with a dot so the cut shows
        who.resize(kLogSpeakerColumns - 1);
        who += '.';
    }
    return who;
}

std::vector<std::string> log_hint(Language language) {
    const std::array<Tr, 2> lines{
        {{"EINTRAG ANKLICKEN: KARTE SPRINGT ZUM ORT. BLÄTTERN: MAUSRAD, PFEILE, BILD AUF / AB",
          "CLICK AN ENTRY: THE MAP JUMPS TO ITS PLACE. SCROLL: WHEEL, ARROWS, PAGE UP / DOWN"},
         {"SCHLIESSEN: ESC, RECHTSKLICK, L ODER OK", "CLOSE: ESC, RIGHT CLICK, L OR OK"}}};
    std::vector<std::string> out;
    for (const Tr& t : lines) {
        out.push_back(to_small_text(to_game_text(tr(language, t))));
    }
    if (key_overridden(KeyAction::message_log)) {  // the player's own key (#212) instead of "L"
        const bool de = language == Language::de;
        const std::string close = std::string{de ? "SCHLIESSEN: ESC, RECHTSKLICK, " : "CLOSE: ESC, RIGHT CLICK, "} +
                                  key_label(KeyAction::message_log, language) + (de ? " ODER OK" : " OR OK");
        out.back() = to_small_text(to_game_text(close));
    }
    return out;
}

std::vector<LogLine> log_lines(const MessageLog& log, const std::vector<std::size_t>& order) {
    std::vector<LogLine> out;
    for (const std::size_t i : order) {
        std::vector<std::string> text = wrap_text(log.entries().at(i).text, kLogTextColumns);
        if (text.empty()) {
            text.emplace_back();
        }
        if (text.size() > kLogTextLines) {
            text.resize(kLogTextLines);
        }
        for (std::size_t k = 0; k < text.size(); ++k) {
            out.push_back({.entry = i, .first = k == 0, .text = std::move(text[k])});
        }
    }
    return out;
}

void LogWindow::rebuild() {
    lines_ = log_ != nullptr ? log_lines(*log_, log_->filtered(filter_)) : std::vector<LogLine>{};
    top_ = std::min(top_, max_top());
}

bool LogWindow::open(ui::Desktop& desk, Language language, const MessageLog& log, Jump jump) {
    if (open_) {
        close(desk);
    }
    language_ = language;
    log_ = &log;
    jump_ = std::move(jump);
    filter_ = kLogAll;
    top_ = 0;
    const render::Size canvas = desk.canvas().framebuffer().size();
    const std::int32_t h = std::max(kListY + static_cast<std::int32_t>(kMinVisible) * kPitch + kFooter, canvas.h - 32);
    visible_ = static_cast<std::size_t>(std::max(1, (h - kListY - kFooter) / kPitch));
    const std::int32_t height = kListY + static_cast<std::int32_t>(visible_) * kPitch + kFooter;
    rect_ = {(canvas.w - kWidth) / 2, std::max(16, (canvas.h - height) / 2), kWidth, height};
    rebuild();
    OA4_LOG_SCOPE("LogWindow::open", "lang={} entries={} lines={} visible={} rect={},{} {}x{}", language_code(language),
                  log.size(), lines_.size(), visible_, rect_.x, rect_.y, rect_.w, rect_.h);
    {
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        if (!desk.stack().save(desk.canvas(), kSaveId, rect_.x, rect_.y, rect_.w, rect_.h)) {
            OA4_LOG_WARN("app", "message log not opened: no free background slot ({} used)", desk.stack().used());
            return false;
        }
    }
    open_ = true;
    draw(desk);
    OA4_LOG_INFO("app", "message log opened ({} entries, {} lines, {} visible)", log.size(), lines_.size(), visible_);
    return true;
}

void LogWindow::close(ui::Desktop& desk) {
    if (!open_) {
        return;
    }
    {
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        desk.stack().restore(desk.canvas(), kSaveId, rect_.x, rect_.y);
    }
    open_ = false;
    OA4_LOG_INFO("app", "message log closed");
}

void LogWindow::set_filter(ui::Desktop& desk, LogFilter filter) {
    if (!open_ || (filter & kLogAll) == filter_) {
        return;
    }
    filter_ = filter & kLogAll;
    top_ = 0;
    rebuild();
    OA4_LOG_DEBUG("app", "message log filter {:#04x}: {} lines", filter_, lines_.size());
    draw(desk);
}

const LogLine* LogWindow::line_at(std::size_t row) const noexcept {
    return top_ + row < lines_.size() ? &lines_[top_ + row] : nullptr;
}

bool LogWindow::pick(ui::Desktop& desk, std::size_t row) {
    const LogLine* line = line_at(row);
    if (!open_ || line == nullptr) {
        return false;
    }
    const LogEntry& e = log_->entries().at(line->entry);
    if (!e.site) {
        OA4_LOG_DEBUG("app", "message log entry {} has no place to jump to", line->entry);
        return false;
    }
    const LogSite site = *e.site;
    OA4_LOG_INFO("app", "message log: jump to ({}, {}) level {} (entry {}, {})", site.x, site.y, site.level,
                 line->entry, log_date_text(e));
    close(desk);
    if (jump_) {
        jump_(site);
    }
    return true;
}

void LogWindow::scroll(ui::Desktop& desk, std::ptrdiff_t lines) {
    const auto to = std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(top_) + lines, 0,
                                               static_cast<std::ptrdiff_t>(max_top()));
    if (static_cast<std::size_t>(to) == top_) {
        return;
    }
    top_ = static_cast<std::size_t>(to);
    OA4_LOG_TRACE("app", "message log scrolled to line {} of {}", top_, lines_.size());
    draw(desk);
}

void LogWindow::wheel(ui::Desktop& desk, int notches) {
    if (open_) {
        scroll(desk, -notches);
    }
}

void LogWindow::update(ui::Desktop& desk) {
    if (!open_) {
        return;
    }
    ui::InputRouter& in = desk.input();
    const auto page = static_cast<std::ptrdiff_t>(std::max<std::size_t>(1, visible_ - 1));
    while (const std::optional<ui::KeyInput> k = in.take_key()) {
        const bool plain = !k->shift_left && !k->shift_right && !k->ctrl && !k->alt;
        if (key_matches(KeyAction::message_log, *k) ||
            (plain && (k->key == ui::Key::escape || k->key == ui::Key::del))) {
            close(desk);
            in.clear_presses();
            return;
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
                scroll(desk, -static_cast<std::ptrdiff_t>(lines_.size()));
                break;
            case ui::Key::end:
                scroll(desk, static_cast<std::ptrdiff_t>(lines_.size()));
                break;
            default:
                break;
        }
    }
    if (scrolls()) {  // the thumb and the track with the mouse (#345)
        if (const auto to = drag_.follow(desk.input(), {rect_.x, rect_.y}, column_, top_, visible_, lines_.size())) {
            scroll(desk, static_cast<std::ptrdiff_t>(*to) - static_cast<std::ptrdiff_t>(top_));
        }
        drag_.refresh(desk, {rect_.x, rect_.y}, column_, top_, visible_, lines_.size());
    }
    const std::array<const ui::HitTable*, 1> tables{&hits_};
    const ui::PollResult r = desk.poll({.dx = rect_.x, .dy = rect_.y, .tables = tables});
    if (r.code == ui::event::escape || r.code == kOk) {  // a right click, or OK
        close(desk);
    } else if (r.code == kScrollUp) {
        scroll(desk, -1);
    } else if (r.code == kScrollDown) {
        scroll(desk, 1);
    } else if (r.code >= kFilterFirst && r.code < kFilterFirst + kLogKindCount) {
        set_filter(desk, static_cast<LogFilter>(filter_ ^ (1U << (r.code - kFilterFirst))));
    } else if (r.code >= kRowFirst && r.code < kRowFirst + visible_) {
        static_cast<void>(pick(desk, r.code - kRowFirst));
    }
}

void LogWindow::draw(ui::Desktop& desk) {
    const ui::CursorPause pause(desk);
    desk.hover().clear(desk.canvas());
    ui::Canvas& c = desk.canvas();
    const ui::FmtFonts& fonts = desk.resources().fonts;
    const render::Point at{rect_.x, rect_.y};
    draw_window_frame(c, fonts, rect_, log_caption(language_));
    hits_.clear();
    // The filter toggles: green = the kind is listed.
    for (std::size_t i = 0; i < kLogKindCount; ++i) {
        const render::Rect r = filter_rect(i);
        const render::Rect abs{at.x + r.x, at.y + r.y, r.w, r.h};
        draw_button(c, fonts, abs, log_filter_label(static_cast<LogKind>(i), language_));
        if ((filter_ & (1U << i)) != 0) {
            c.box(abs.x + 1, abs.y + 1, abs.x + abs.w - 2, abs.y + abs.h - 2, kOnGreen);
            draw_label(c, fonts,
                       {abs.x +
                            ui::FmtRenderer::centred_text_offset(
                                abs.w, log_filter_label(static_cast<LogKind>(i), language_).size()) +
                            1,
                        abs.y + 4},
                       log_filter_label(static_cast<LogKind>(i), language_));
        }
        hits_.push_back(box(static_cast<std::uint16_t>(kFilterFirst + i), r, ui::kFlagHoverGrey));
    }
    if (lines_.empty()) {
        draw_label(c, fonts, {at.x + kLeft, at.y + kListY + 1},
                   to_game_text(tr(language_, {"KEINE NACHRICHTEN", "NO MESSAGES"})));
    }
    for (std::size_t i = 0; i < visible_ && top_ + i < lines_.size(); ++i) {
        const LogLine& line = lines_[top_ + i];
        const LogEntry& e = log_->entries().at(line.entry);
        const std::int32_t y = at.y + kListY + static_cast<std::int32_t>(i) * kPitch;
        if (line.first) {
            if (i != 0) {
                c.box(at.x + kLeft, y - 1, at.x + kRight, y - 1, col::grey);
            }
            draw_label(c, fonts, {at.x + kLeft, y + 1}, to_game_text(log_date_text(e)));
            const std::string who =
                e.speaker.empty() ? log_kind_name(e.kind, language_) : log_speaker_label(e.speaker, language_);
            draw_label(c, fonts, {at.x + kSpeakerX, y + 1}, who);
        }
        draw_label(c, fonts, {at.x + kTextX, y + 1}, line.text);
        if (e.site) {
            hits_.push_back(
                box(static_cast<std::uint16_t>(kRowFirst + i), {kLeft, y - rect_.y + 0, kRight - kLeft, kPitch}));
        }
    }
    // Footer: a rule, the hint in the small font, OK.
    const std::int32_t foot = kListY + static_cast<std::int32_t>(visible_) * kPitch + 3;
    c.box(at.x + kLeft, at.y + foot, at.x + rect_.w - kLeft - 1, at.y + foot, col::grey);
    if (fonts.asc08s != nullptr) {
        std::int32_t y = foot + 8;
        for (const std::string& hint : log_hint(language_)) {
            ui::draw_text8(c, *fonts.asc08s, hint, at.x + kLeft, at.y + y, col::black);
            y += 11;
        }
    }
    const render::Rect ok{rect_.w - kLeft - kButtonW, foot + 9, kButtonW, kButtonH};
    draw_button(c, fonts, {at.x + ok.x, at.y + ok.y, ok.w, ok.h}, text(Text::ok, language_));
    hits_.push_back(box(kOk, ok, ui::kFlagHoverGrey));
    if (scrolls()) {
        const std::int32_t view_h = static_cast<std::int32_t>(visible_) * kPitch;
        const std::int32_t down_y = kListY + view_h - 21;
        const ui::ScrollColumn column{.up = {kScrollX, kListY, 13, 21},
                                      .down = {kScrollX, down_y, 13, 21},
                                      .track = {kScrollX, kListY + 21, 13, down_y - kListY - 21}};
        ui::add_scroll_column_hits(hits_, column, kScrollUp, kScrollDown);
        column_ = column;
        ui::draw_scroll_column(desk, at, column, top_, visible_, lines_.size(), drag_.thumb_held());
    }
    hits_.push_back(ui::HitEntry{});
}

}  // namespace oa4::app
