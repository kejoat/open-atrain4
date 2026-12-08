#pragma once
// Community translations of the remake's own texts (#269, docs/modding/translations.md). A language pack is a UTF-8
// text file `languages/<code>.txt` in the user folder:
//
//   # comment
//   pack.pack.language = fr
//   pack.name = Francais
//   bank = BANQUE            <- key = text; the keys are the text ids of app::Text (texts.hpp)
//   quick_load_question = CHARGER?\nSUITE PERDUE      <- "\n" is a line break, "\\" a backslash
//
// A pack translates only what the remake itself adds (Optionen rows, the Patches and Spielregeln pages, notes); the
// original game's texts (menus, messages, windows of A4.FMT / DIAL) come from the player's edition in German or
// English. A key the pack lacks keeps the built-in text; letters the game's font has no glyph for are folded to the
// nearest one (accents dropped, German umlauts kept) and anything else shows as '?', which the check reports.
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/app/texts.hpp"

namespace oa4::app {

struct PackIssue {
    int line = 0;  // 1-based; 0 = the file as a whole
    std::string key;
    std::string message;
    bool error = false;  // an error drops the entry (or the whole file); a warning keeps it
};

struct LanguagePack {
    std::string code;                   // "fr": the file's `language` (else its name)
    std::string name;                   // as shown in Optionen (UTF-8 folded to the game's letters)
    std::map<Text, std::string> texts;  // accepted entries, in the game's encoding
    std::vector<PackIssue> issues;
    std::size_t entries = 0;  // key lines read
    [[nodiscard]] std::size_t errors() const noexcept;
};

struct LanguagePackInfo {
    std::string code;
    std::string name;
    friend bool operator==(const LanguagePackInfo&, const LanguagePackInfo&) = default;
};

inline constexpr std::string_view kLanguagePackFolder = "languages";

// The template for translators: header lines and every text id with its English text, in the order of the Text enum.
// Only the remake's own texts, never a text of the game's files.
[[nodiscard]] std::string language_pack_template();

// Parses `contents`; `fallback_code` (the file name's stem) is used when the file has no `pack.language` line.
[[nodiscard]] LanguagePack parse_language_pack(std::string_view contents, std::string_view fallback_code);

// UTF-8 to the game's encoding for a pack: like to_game_text, but accented Latin letters fold to their base letter
// (E for e-acute), the sharp s to SS, and what the font cannot show becomes '?' (counted in `missing` when given).
[[nodiscard]] std::string to_pack_text(std::string_view utf8, std::size_t* missing = nullptr);

// The packs in `dir` (`<code>.txt` files that parse without an error), sorted by code. A missing folder gives none.
[[nodiscard]] std::vector<LanguagePackInfo> list_language_packs(const std::filesystem::path& dir);
// Loads `<dir>/<code>.txt`; nullopt (logged) when it is missing or has an error in its header.
[[nodiscard]] std::optional<LanguagePack> load_language_pack(const std::filesystem::path& dir, std::string_view code);

// Loads the pack `code` (empty = none) from `dir` and makes it the active one (set_language_pack_texts); an unknown
// or broken pack leaves the built-in texts. Returns the pack's name, empty when none is active.
std::string apply_language_pack(const std::filesystem::path& dir, std::string_view code);

}  // namespace oa4::app
