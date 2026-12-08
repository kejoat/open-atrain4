#include "oa4/app/original_texts.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <format>
#include <utility>
#include <vector>

#include "assets.hpp"    // oa4::viewer::load_fmt, load_messages
#include "data_set.hpp"  // oa4::viewer::DataSet (src/viewer, shared data-folder scan)
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/exe_layout.hpp"

namespace oa4::app {
namespace {

// The remake's own English labels for the German CD's A4.FMT (owner decision 2026-12-07, #169): only the short labels
// of the windows whose content the remake draws by code, written by the project in plain English. Long or creative
// texts (messages, dialogues, news) are never part of it. Keys: window and record index (both from 0) and the record's
// type letter in the German file.
constexpr std::array kOwnEnglish{
    // Spielinfo: the INFORMATION menu and its three pages with the name bar (ui.md 17).
    OwnLabel{5, 2, 'B', "FULL MAP"},
    OwnLabel{5, 3, 'B', "LINES"},
    OwnLabel{5, 4, 'B', "SCHEDULES"},
    OwnLabel{6, 0, 'D', "FULL MAP"},
    OwnLabel{6, 1, 'D', "SCALE"},
    OwnLabel{7, 0, 'D', "LINES"},
    OwnLabel{7, 1, 'D', "SHOW"},
    OwnLabel{7, 2, 'C', "TRAINS"},
    OwnLabel{7, 3, 'C', "BUSES"},
    OwnLabel{7, 4, 'C', "SAVE BMP"},
    OwnLabel{8, 0, 'D', "DIAGRAM"},
    OwnLabel{8, 1, 'D', "VEHICLE TYPE"},
    OwnLabel{8, 3, 'C', "SAVE BMP"},
    OwnLabel{8, 11, '5', "TIMETABLE"},
    OwnLabel{9, 0, 'D', "CITY"},
    OwnLabel{9, 2, 'D', "RAILWAY NAME"},
    // Filialen: the list (78) and the categories (79), ui.md 13.
    OwnLabel{78, 2, '0', " TOTAL"},
    OwnLabel{78, 3, '0', " SALES:"},
    OwnLabel{78, 4, '0', " YEARLY"},
    OwnLabel{78, 5, '0', " PROFIT"},
    OwnLabel{78, 6, '0', "GROWTH"},
    OwnLabel{78, 7, '0', "(%)"},
    OwnLabel{78, 8, '0', "ESTIMATED"},
    OwnLabel{78, 9, '0', "VALUE"},
    OwnLabel{78, 10, '0', "BROKER"},
    OwnLabel{78, 11, '0', "FEE"},
    OwnLabel{78, 18, 'C', "AREA"},
    OwnLabel{78, 19, 'C', "POINT"},
    OwnLabel{78, 20, 'C', "GO TO SITE"},
    OwnLabel{79, 0, 'd', " SUBSIDIARY"},
    OwnLabel{79, 1, 'C', "SELL"},
    OwnLabel{79, 2, 'C', "BUY"},
    OwnLabel{79, 3, 'd', "CASH"},
    OwnLabel{79, 36, '5', "21 TYPES"},
    // Wachstum (80), ui.md 14.
    OwnLabel{80, 0, 'D', "CITY"},
    OwnLabel{80, 2, '0', "SIZE"},
    OwnLabel{80, 4, '0', "TYPE"},
    OwnLabel{80, 6, '0', "PEOPLE"},
    OwnLabel{80, 10, '0', "BRIDGES"},
    OwnLabel{80, 12, '0', "AIRPORTS"},
    OwnLabel{80, 14, '0', "PORTS"},
    OwnLabel{80, 16, 'D', "GROWTH"},
    OwnLabel{80, 19, '5', "18 YEARS"},
    OwnLabel{80, 21, 'D', "COMPANY"},
    OwnLabel{80, 22, '0', "STATIONS"},
    OwnLabel{80, 24, '0', "TRAINS"},
    OwnLabel{80, 26, '0', "TRACK"},
    OwnLabel{80, 28, '0', "BUS STOPS"},
    OwnLabel{80, 30, '0', "BUSES"},
    OwnLabel{80, 32, '0', "SECTIONS"},
    OwnLabel{80, 34, 'D', "DISTRIBUTION"},
    OwnLabel{80, 48, '0', "RESOURCES"},
    OwnLabel{80, 50, '0', "HOUSING"},
    OwnLabel{80, 52, '0', "INDUSTRY"},
    OwnLabel{80, 54, '0', "SERVICES"},
    // Bank: the loans (83) and a new loan (84), ui.md 15.
    OwnLabel{83, 0, 'd', " LOANS"},
    OwnLabel{83, 2, 'E', "DUE ON"},
    OwnLabel{83, 3, 'E', "RATE"},
    OwnLabel{83, 4, 'E', "AMOUNT"},
    OwnLabel{83, 11, '0', "TOTAL"},
    OwnLabel{84, 0, 'd', " NEW LOAN"},
    OwnLabel{84, 1, '0', "RATE"},
    OwnLabel{84, 2, 'D', "TERM:"},
    OwnLabel{84, 3, 'C', "1 YEAR"},
    OwnLabel{84, 4, 'C', "2 YEARS"},
    OwnLabel{84, 5, 'C', "3 YEARS"},
    OwnLabel{84, 7, '5', "  =  ASSETS * 70%"},
    OwnLabel{84, 9, 'e', " AMOUNT"},
    OwnLabel{84, 10, 'e', " INTEREST"},
    OwnLabel{84, 11, 'e', " DUE"},
    OwnLabel{84, 26, 'D', "TAKE THIS LOAN?"},
};

bool is_hit_record(char type) noexcept {
    return std::string_view{"ABCbcIM"}.find(type) != std::string_view::npos;
}

// Why `text` (game encoding) cannot replace the text of `r` in `w`, or "" when it fits: a box holds width / 8
// characters (the 16-pixel font's advance), a plain text may be as long as the original's or must end inside the
// window (the small fonts are narrower than 8 px: some original texts pass the window's width at 8 px).
std::string label_problem(const formats::FmtWindow& w, const formats::FmtRecord& r, char type, std::size_t length) {
    if (r.type != type) {
        return std::format("the record is of type '{}', the table expects '{}'", r.type, type);
    }
    const bool boxed = r.kind == formats::FmtKind::button || r.kind == formats::FmtKind::title;
    if (!boxed && r.kind != formats::FmtKind::text) {
        return std::format("record type '{}' holds no text", r.type);
    }
    if (r.numbers.size() < (boxed ? 4U : 2U)) {
        return std::format("the record has {} numbers", r.numbers.size());
    }
    const auto chars = static_cast<std::int64_t>(length);
    if (boxed) {
        if (chars > r.numbers[2] / 8) {
            return std::format("{} characters, the box of {} px holds {}", chars, r.numbers[2], r.numbers[2] / 8);
        }
    } else if (length > r.text.size() && r.numbers[0] + 8 * chars > static_cast<std::int64_t>(w.width)) {
        return std::format("{} characters at x {} pass the window's width {}", chars, r.numbers[0], w.width);
    }
    return {};
}

void set_text(formats::FmtRecord& r, const std::string& text) {
    if (const std::size_t pos = r.raw.rfind(r.text); !r.text.empty() && pos != std::string::npos) {
        r.raw.replace(pos, r.text.size(), text);
    }
    r.text = text;
}

}  // namespace

std::string_view text_source_name(TextSource source) noexcept {
    return source == TextSource::edition ? "edition" : "own labels";
}

std::size_t OriginalTexts::translated_count() const noexcept {
    return static_cast<std::size_t>(std::ranges::count(windows, true));
}

bool same_window_layout(const formats::FmtWindow& data, const formats::FmtWindow& edition) {
    if (data.width != edition.width || data.height != edition.height) {
        return false;
    }
    std::string a;
    std::string b;
    for (const formats::FmtRecord& r : data.records) {
        if (is_hit_record(r.type)) {
            a.push_back(r.type);
        }
    }
    for (const formats::FmtRecord& r : edition.records) {
        if (is_hit_record(r.type)) {
            b.push_back(r.type);
        }
    }
    return a == b;
}

OriginalTexts texts_from_edition(Language language, std::string edition, const formats::A4Fmt& data_fmt,
                                 const formats::A4Fmt& edition_fmt, const formats::MessageTable& data_dial,
                                 std::optional<formats::MessageTable> edition_dial,
                                 const formats::MessageTable& data_pname,
                                 std::optional<formats::MessageTable> edition_pname) {
    OA4_LOG_SCOPE("texts_from_edition", "language={} edition={}", language_code(language), edition);
    std::vector<formats::FmtWindow> windows = data_fmt.windows();
    std::vector<bool> translated(windows.size(), false);
    const auto& theirs = edition_fmt.windows();
    std::size_t kept = 0;
    for (std::size_t i = 0; i < windows.size(); ++i) {
        if (i < theirs.size() && same_window_layout(windows[i], theirs[i])) {
            windows[i] = theirs[i];
            translated[i] = true;
        } else {
            ++kept;
            OA4_LOG_INFO("app", "A4.FMT window {} of edition {} differs in size or buttons ({}); it stays as imported",
                         i, edition,
                         i < theirs.size() ? std::format("{}x{} / {}x{}", windows[i].width, windows[i].height,
                                                         theirs[i].width, theirs[i].height)
                                           : std::string{"missing"});
        }
    }
    OriginalTexts out{.language = language,
                      .source = TextSource::edition,
                      .edition = std::move(edition),
                      .fmt = formats::A4Fmt(std::move(windows)),
                      .windows = std::move(translated)};
    const auto take = [&](const char* name, const formats::MessageTable& data,
                          std::optional<formats::MessageTable>& from) -> std::optional<formats::MessageTable> {
        if (from && from->records().size() == data.records().size() && from->record_size() == data.record_size()) {
            return std::move(from);
        }
        OA4_LOG_WARN("app", "{} of edition {}: {} records, the data's has {}; the data's is used", name, out.edition,
                     from ? from->records().size() : 0, data.records().size());
        return std::nullopt;
    };
    out.dial = take("DIALH.TXT", data_dial, edition_dial);
    out.pname = take("PNAME.TXT", data_pname, edition_pname);
    if (language == Language::en) {
        out.clock = english_clock_names();
    }
    OA4_LOG_INFO("app", "original texts in {} from edition {}: {} of {} A4.FMT windows ({} kept), messages {}",
                 language_code(language), out.edition, out.translated_count(), out.windows.size(), kept,
                 out.dial ? "yes" : "no");
    return out;
}

std::span<const OwnLabel> own_english_label_table() noexcept {
    return kOwnEnglish;
}

OriginalTexts own_english_labels(const formats::A4Fmt& german_fmt) {
    std::vector<formats::FmtWindow> windows = german_fmt.windows();
    std::vector<bool> applied(windows.size(), false);
    std::vector<bool> failed(windows.size(), false);
    for (const OwnLabel& label : kOwnEnglish) {
        const std::string text = to_game_text(label.text);
        std::string problem;
        if (label.window >= windows.size() || label.record >= windows[label.window].records.size()) {
            problem = std::format("A4.FMT has no record {} in window {}", label.record, label.window);
        } else {
            problem = label_problem(windows[label.window], windows[label.window].records[label.record], label.type,
                                    text.size());
        }
        if (!problem.empty()) {
            OA4_LOG_WARN("app", "own English label {}/{} '{}' not used: {}", label.window, label.record, label.text,
                         problem);
            if (label.window < failed.size()) {
                failed[label.window] = true;
            }
            continue;
        }
        set_text(windows[label.window].records[label.record], text);
        applied[label.window] = true;
    }
    // A window with a label that did not fit stays German as a whole: one language per window.
    std::vector<bool> translated(windows.size(), false);
    for (std::size_t i = 0; i < windows.size(); ++i) {
        if (failed[i]) {
            windows[i] = german_fmt.windows()[i];
        }
        translated[i] = applied[i] && !failed[i];
    }
    OriginalTexts out{.language = Language::en,
                      .source = TextSource::own_labels,
                      .fmt = formats::A4Fmt(std::move(windows)),
                      .clock = english_clock_names(),
                      .windows = std::move(translated)};
    OA4_LOG_INFO("app", "original texts in en from the own labels: {} A4.FMT windows", out.translated_count());
    return out;
}

ui::ClockNames english_clock_names() {
    return {.weekday = {"MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN"},
            .month = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"}};
}

std::optional<OriginalTexts> load_other_texts(const viewer::DataSet& data, Language data_language,
                                              const formats::A4Fmt& data_fmt, const formats::MessageTable& data_dial,
                                              const formats::MessageTable& data_pname) {
    const Language other = data_language == Language::de ? Language::en : Language::de;
    OA4_LOG_SCOPE("load_other_texts", "data={} other={}", language_code(data_language), language_code(other));
    const std::string_view code = language_code(other);
    // The first imported edition in the other language (the preferred edition's language is the data's).
    for (const std::string& id : data.editions()) {
        if (data.edition_language(id) != code) {
            continue;
        }
        const viewer::AssetFile* fmt = data.find("A4.FMT", id);
        if (fmt == nullptr) {
            OA4_LOG_WARN("app", "edition {} ({}) has no A4.FMT; its texts are not used", id, code);
            continue;
        }
        try {
            const auto messages = [&](const char* name) -> std::optional<formats::MessageTable> {
                const viewer::AssetFile* f = data.find(name, id);
                return f != nullptr ? std::optional{viewer::load_messages(*f)} : std::nullopt;
            };
            OriginalTexts out = texts_from_edition(other, id, data_fmt, viewer::load_fmt(*fmt), data_dial,
                                                   messages("DIALH.TXT"), data_pname, messages("PNAME.TXT"));
            // The edition's own day and month names when its build is known (issue #174).
            if (const viewer::AssetFile* exe = data.find("_.EXE", id)) {
                const formats::FileSource src(exe->path);
                const std::vector<std::uint8_t> bytes = src.read_vector(0, static_cast<std::size_t>(src.size()));
                if (formats::find_exe_layout(bytes) != nullptr) {
                    out.clock = ui::read_clock_names_from_exe(bytes);
                }
            }
            return out;
        } catch (const std::exception& e) {
            OA4_LOG_WARN("app", "the texts of edition {} ({}) cannot be read: {}", id, code, e.what());
        }
    }
    if (other == Language::en) {
        return own_english_labels(data_fmt);
    }
    OA4_LOG_INFO("app", "no imported edition in {}: the original windows stay in {}", code,
                 language_code(data_language));
    return std::nullopt;
}

}  // namespace oa4::app
