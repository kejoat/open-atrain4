#pragma once
// Texts from mods (design docs/design/mod-api.md section 7, M8.5; player docs docs/modding/assets.md): every mod layer
// of the VFS may have `texts/<lang>.json` (lang "de" or "en"):
//
//   {
//     "fmt":      { "<window>/<record>": "text" },      A4.FMT: window index and record index (both from 0)
//     "messages": { "<FILE>/<record>": "text" },        DIALH.TXT, DIALF.TXT, PNAME.TXT: record index (from 0)
//     "remake":   { "<id>": "text" }                    the remake's own texts (app/texts.hpp, ids like "bank_closed")
//     "mod":      { "<key>": "text" }                   the mod's own texts (for scripts and its settings, M8.9)
//   }
//
// Layers are merged bottom to top; a later mod wins per key (INFO). Checks (D5: each rejected entry is logged at WARN
// in module "mods" with mod, file, key and values, and the original text stays):
//  - the file is a JSON object with only these members, each an object of strings; keys have the forms above;
//  - every character exists in the game font's character set (UTF-8 -> game encoding and back gives the same text);
//  - when applied: the window/record or message record exists and holds text, and the text fits: a message record
//    holds record size - 5 bytes (2 prefix digits, NUL, CR LF); an A4.FMT text may not be longer than the original,
//    or for a button/title box than its width / 8 (the 16-pixel font's advance), whichever is more;
//  - checks that need other modules run through check(): the message box fit (ui::wrap_message) of "messages" and
//    the ids and fit rules of "remake" (app::check_text_override).
// Texts are cosmetic content (D3): they follow the player's current mod selection.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/content/vfs.hpp"
#include "oa4/formats/texts.hpp"

namespace oa4::mods {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ModText {
    std::string game_text{};  // game encoding
    std::string utf8{};
    std::string layer{};  // label of the mod that set it
    std::string file{};   // texts/<lang>.json
};

struct TextRejection {
    std::string layer{};
    std::string file{};
    std::string key{};     // "fmt/12/3", "messages/DIALH.TXT/5", "mod/greeting" or "" for the whole file
    std::string reason{};  // with the values
};
// NOLINTEND(readability-redundant-member-init)

class ModTexts {
public:
    // Reads and merges texts/<lang>.json of every mod layer of `vfs` (the base layer has none).
    [[nodiscard]] static ModTexts load(const content::Vfs& vfs, std::string_view lang);

    // Applies the "fmt" entries; returns how many were applied.
    std::size_t apply(formats::A4Fmt& fmt);
    // Applies the "messages" entries of `file` (e.g. "DIALH.TXT"); returns how many were applied.
    std::size_t apply(std::string_view file, formats::MessageTable& table);

    // A text of the mod `mod_id` ("mod" member), nullptr if it has none.
    [[nodiscard]] const ModText* mod_text(std::string_view mod_id, std::string_view key) const;
    // The "remake" entries by id (the topmost mod's text per id).
    [[nodiscard]] const std::map<std::string, ModText, std::less<>>& remake() const noexcept { return remake_; }

    // Runs `check` on every entry of "messages" (key "<FILE>/<record>") or "remake" (key = id); a returned reason
    // rejects the entry (logged, recorded, removed: the original text stays). Returns the number rejected.
    using EntryCheck = std::function<std::optional<std::string>(std::string_view key, const ModText& text)>;
    std::size_t check_messages(const EntryCheck& check);
    std::size_t check_remake(const EntryCheck& check);

    [[nodiscard]] std::size_t size() const noexcept {
        return fmt_.size() + messages_.size() + remake_.size() + mod_.size();
    }
    [[nodiscard]] const std::vector<TextRejection>& rejections() const noexcept { return rejections_; }

private:
    void reject(const ModText& where, std::string key, std::string reason);

    std::map<std::pair<std::uint32_t, std::uint32_t>, ModText> fmt_;     // (window, record)
    std::map<std::pair<std::string, std::uint32_t>, ModText> messages_;  // (FILE, record)
    std::map<std::string, ModText, std::less<>> remake_;                 // id
    std::map<std::pair<std::string, std::string>, ModText> mod_;         // (mod id, key)
    std::vector<TextRejection> rejections_;
};

}  // namespace oa4::mods
