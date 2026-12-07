#pragma once
// The original game's window texts in the menu language (issue #169, ADR 0012). With menus in another language than
// the imported data, the original windows are shown in the menu language too, each window in one language:
//  - from an imported edition of that language (a second edition next to the preferred one, e.g. the English floppy
//    or the US CD next to the German CD): its A4.FMT windows, DIALH.TXT and PNAME.TXT, read at run time; nothing is
//    shipped;
//  - else, for English menus on German data only, the remake's own short labels (own_english_labels): column heads,
//    field names, button captions of the windows whose content the remake draws (Filialen, Wachstum, Spielinfo,
//    Bank), plus the clock's day and month names. Messages, dialogues and news stay in the data's language.
// A window without a translation stays in the data's language, and so does what the remake draws into it
// (WindowContext::window_language). Classic always shows the data as imported.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/ui/clock.hpp"

namespace oa4::viewer {
class DataSet;
}

namespace oa4::app {

enum class TextSource : std::uint8_t {
    edition,     // an imported edition in that language: every original text
    own_labels,  // the remake's own short labels of a few windows (English only)
};

[[nodiscard]] std::string_view text_source_name(TextSource source) noexcept;

struct OriginalTexts {
    Language language = Language::en;
    TextSource source = TextSource::own_labels;
    std::string edition{};  // the edition the texts come from (TextSource::edition)
    formats::A4Fmt fmt{{}};
    std::optional<formats::MessageTable> dial{};   // nullopt: the data's
    std::optional<formats::MessageTable> pname{};  // nullopt: the data's
    std::optional<ui::ClockNames> clock{};         // nullopt: the data's
    std::vector<bool> windows{};                   // per A4.FMT window: shown in `language` (else in the data's)

    [[nodiscard]] bool window_translated(std::int64_t id) const noexcept {
        return id >= 0 && static_cast<std::size_t>(id) < windows.size() && windows[static_cast<std::size_t>(id)];
    }
    [[nodiscard]] std::size_t translated_count() const noexcept;
};

// True when `edition` can stand in for `data` window by window: same size and the same hit records (types A B C b c
// I M) in the same order, because the windows' code counts the hit ids and marks buttons by their order.
[[nodiscard]] bool same_window_layout(const formats::FmtWindow& data, const formats::FmtWindow& edition);

// The texts of an imported edition in `language`: its A4.FMT windows where same_window_layout holds (the others keep
// the data's and are logged), its DIALH / PNAME when they hold as many records as the data's (else the data's).
[[nodiscard]] OriginalTexts texts_from_edition(Language language, std::string edition, const formats::A4Fmt& data_fmt,
                                               const formats::A4Fmt& edition_fmt,
                                               const formats::MessageTable& data_dial,
                                               std::optional<formats::MessageTable> edition_dial,
                                               const formats::MessageTable& data_pname,
                                               std::optional<formats::MessageTable> edition_pname);

// One own label: the text of record `record` (type `type`) of window `window` in the German CD's A4.FMT.
struct OwnLabel {
    std::uint16_t window = 0;
    std::uint16_t record = 0;
    char type = 0;
    std::string_view text;  // UTF-8, upper case
};
// The remake's own English labels (project-authored, not taken from any edition).
[[nodiscard]] std::span<const OwnLabel> own_english_label_table() noexcept;

// The German A4.FMT with the own English labels. A label whose record is missing, of another type or too long for its
// field is skipped (WARN, module "app") and its window counts as not translated, so it stays German as a whole.
[[nodiscard]] OriginalTexts own_english_labels(const formats::A4Fmt& german_fmt);

// Day and month abbreviations in English (MON..SUN, JAN..DEC).
[[nodiscard]] ui::ClockNames english_clock_names();

// The original texts in the other language of `data_language` for a data folder: from the first imported edition in
// that language, else the own English labels when the data is German; nullopt when there is neither (logged).
[[nodiscard]] std::optional<OriginalTexts> load_other_texts(const viewer::DataSet& data, Language data_language,
                                                            const formats::A4Fmt& data_fmt,
                                                            const formats::MessageTable& data_dial,
                                                            const formats::MessageTable& data_pname);

}  // namespace oa4::app
