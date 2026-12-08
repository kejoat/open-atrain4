#include "oa4/app/language_pack.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <fstream>
#include <iterator>
#include <sstream>

#include "oa4/core/log.hpp"
#include "oa4/ui/message.hpp"

namespace oa4::app {

namespace {

namespace fs = std::filesystem;

constexpr std::size_t kMaxFileBytes = 256U * 1024U;
// A caption longer than this many times the longest built-in text probably does not fit its button.
constexpr std::size_t kFitNumerator = 3;
constexpr std::size_t kFitDenominator = 2;

struct Fold {
    char32_t from;
    std::string_view to;
};
// Letters the 16 / 8 pixel fonts have no glyph for, folded to what they have. Upper and lower case map alike (the game
// text is upper case); Ae, Oe, Ue stay (the font composes them).
constexpr auto kFolds = std::to_array<Fold>({
    {0xC0, "A"},  {0xC1, "A"},  {0xC2, "A"},  {0xC3, "A"},   {0xC5, "A"},   {0xC6, "AE"}, {0xC7, "C"},  {0xC8, "E"},
    {0xC9, "E"},  {0xCA, "E"},  {0xCB, "E"},  {0xCC, "I"},   {0xCD, "I"},   {0xCE, "I"},  {0xCF, "I"},  {0xD1, "N"},
    {0xD2, "O"},  {0xD3, "O"},  {0xD4, "O"},  {0xD5, "O"},   {0xD8, "O"},   {0xD9, "U"},  {0xDA, "U"},  {0xDB, "U"},
    {0xDD, "Y"},  {0xE0, "A"},  {0xE1, "A"},  {0xE2, "A"},   {0xE3, "A"},   {0xE5, "A"},  {0xE6, "AE"}, {0xE7, "C"},
    {0xE8, "E"},  {0xE9, "E"},  {0xEA, "E"},  {0xEB, "E"},   {0xEC, "I"},   {0xED, "I"},  {0xEE, "I"},  {0xEF, "I"},
    {0xF1, "N"},  {0xF2, "O"},  {0xF3, "O"},  {0xF4, "O"},   {0xF5, "O"},   {0xF8, "O"},  {0xF9, "U"},  {0xFA, "U"},
    {0xFB, "U"},  {0xFD, "Y"},  {0xFF, "Y"},  {0x152, "OE"}, {0x153, "OE"}, {0x105, "A"}, {0x107, "C"}, {0x119, "E"},
    {0x142, "L"}, {0x144, "N"}, {0x15B, "S"}, {0x17A, "Z"},  {0x17C, "Z"},  {0x141, "L"},
});

// One UTF-8 character at `i` (advances i); U+FFFD for a malformed sequence.
char32_t next_code_point(std::string_view s, std::size_t& i) {
    const auto c = static_cast<unsigned char>(s[i++]);
    if (c < 0x80) {
        return c;
    }
    const int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : -1;
    if (extra < 0 || i + static_cast<std::size_t>(extra) > s.size()) {
        return 0xFFFD;
    }
    char32_t cp = c & (0x3FU >> extra);
    for (int k = 0; k < extra; ++k) {
        const auto d = static_cast<unsigned char>(s[i++]);
        if ((d & 0xC0U) != 0x80U) {
            return 0xFFFD;
        }
        cp = (cp << 6) | (d & 0x3FU);
    }
    return cp;
}

std::string trim(std::string_view s) {
    const auto space = [](unsigned char c) { return std::isspace(c) != 0; };
    while (!s.empty() && space(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && space(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return std::string{s};
}

// "\n" -> line break, "\\" -> backslash; any other backslash stays.
std::string unescape(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size() && (s[i + 1] == 'n' || s[i + 1] == '\\')) {
            out.push_back(s[i + 1] == 'n' ? '\n' : '\\');
            ++i;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::string escape(std::string_view s) {
    std::string out;
    for (const char c : s) {
        if (c == '\n') {
            out += "\\n";
        } else if (c == '\\') {
            out += "\\\\";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

bool valid_code(std::string_view code) {
    return !code.empty() && code.size() <= 16 && std::ranges::all_of(code, [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-';
    });
}

}  // namespace

std::size_t LanguagePack::errors() const noexcept {
    return static_cast<std::size_t>(std::ranges::count_if(issues, [](const PackIssue& i) { return i.error; }));
}

std::string to_pack_text(std::string_view utf8, std::size_t* missing) {
    std::string out;
    out.reserve(utf8.size());
    for (std::size_t i = 0; i < utf8.size();) {
        const char32_t cp = next_code_point(utf8, i);
        if (cp < 0x80) {
            out.push_back(static_cast<char>(std::toupper(static_cast<int>(cp))));
        } else if (cp == 0xC4 || cp == 0xE4) {
            out.push_back('f');  // Ae, Oe, Ue as in to_game_text
        } else if (cp == 0xD6 || cp == 0xF6) {
            out.push_back('g');
        } else if (cp == 0xDC || cp == 0xFC) {
            out.push_back('h');
        } else if (cp == 0xDF) {
            out += "SS";
        } else if (cp == 0x2019 || cp == 0x2018) {
            out.push_back('\'');
        } else if (cp == 0x201C || cp == 0x201D) {
            out.push_back('"');
        } else if (const auto it = std::ranges::find(kFolds, cp, &Fold::from); it != kFolds.end()) {
            out += it->to;
        } else {
            out.push_back('?');
            if (missing != nullptr) {
                ++*missing;
            }
        }
    }
    return out;
}

std::string language_pack_template() {
    std::string out =
        "# OpenA4 language pack: a translation of the remake's own texts (docs/modding/translations.md).\n"
        "# Save as <code>.txt in the \"languages\" folder of the user data folder, then choose it in\n"
        "# Optionen > LANGUAGE PACK. UTF-8. Lines: key = text. \"\\n\" is a line break. Keep the placeholders %1 .. "
        "%9.\n"
        "# Delete the keys you do not translate: they stay as built in. The text of the game itself (menus, messages)\n"
        "# is not part of this file; it comes from the game's own files in German or English.\n"
        "pack.language = xx\n"
        "pack.name = Name of the language\n"
        "\n";
    for (std::size_t i = 0; i < static_cast<std::size_t>(Text::count_); ++i) {
        const auto id = static_cast<Text>(i);
        out += std::format("{} = {}\n", text_id_name(id), escape(builtin_text(id, Language::en)));
    }
    return out;
}

LanguagePack parse_language_pack(std::string_view contents, std::string_view fallback_code) {
    LanguagePack pack;
    const auto issue = [&](int line, std::string key, std::string message, bool error) {
        pack.issues.push_back({line, std::move(key), std::move(message), error});
    };
    if (contents.size() > kMaxFileBytes) {
        issue(0, {}, std::format("the file is larger than {} KiB", kMaxFileBytes / 1024U), true);
        return pack;
    }
    if (contents.starts_with("\xEF\xBB\xBF")) {
        contents.remove_prefix(3);
    }
    std::string name_utf8;
    std::map<Text, int> seen;
    int line_no = 0;
    std::istringstream in{std::string{contents}};
    for (std::string line; std::getline(in, line);) {
        ++line_no;
        const std::string t = trim(line);
        if (t.empty() || t.front() == '#') {
            continue;
        }
        const std::size_t eq = t.find('=');
        if (eq == std::string::npos) {
            issue(line_no, {}, "no \"key = text\" (a line needs an equals sign)", true);
            continue;
        }
        const std::string key = trim(std::string_view{t}.substr(0, eq));
        const std::string value = trim(std::string_view{t}.substr(eq + 1));
        if (key == "pack.language") {
            pack.code = value;
            continue;
        }
        if (key == "pack.name") {
            name_utf8 = value;
            continue;
        }
        ++pack.entries;
        const std::optional<Text> id = parse_text_id(key);
        if (!id) {
            issue(line_no, key, "no such text id (ignored)", false);
            continue;
        }
        if (seen.contains(*id)) {
            issue(line_no, key, std::format("repeated (line {}); the later one counts", seen[*id]), false);
        }
        seen[*id] = line_no;
        pack.texts.erase(*id);
        if (value.empty()) {
            continue;  // an untranslated key: the built-in text stays
        }
        std::size_t missing = 0;
        const std::string game = to_pack_text(unescape(value), &missing);
        const std::string allowed = text_placeholders(to_game_text(builtin_text(*id, Language::en))) +
                                    text_placeholders(to_game_text(builtin_text(*id, Language::de)));
        const std::string used = text_placeholders(game);
        const auto bad = std::ranges::find_if(used, [&](char p) { return allowed.find(p) == std::string::npos; });
        if (bad != used.end()) {
            issue(line_no, key, std::format("placeholder %{} is not filled in for this text", *bad), true);
            continue;
        }
        if (is_message_text(*id) && !ui::message_text_fits(game)) {
            issue(line_no, key,
                  std::format("does not fit the message box (at most {} lines of {} characters)", ui::kMessageFitLines,
                              ui::kMessageColumns),
                  true);
            continue;
        }
        if (missing > 0) {
            issue(line_no, key,
                  std::format("{} character(s) have no glyph in the game's font and show as '?'", missing), false);
        }
        const std::size_t longest =
            std::max(builtin_text(*id, Language::de).size(), builtin_text(*id, Language::en).size());
        if (!is_message_text(*id) && game.size() * kFitDenominator > (longest + 2) * kFitNumerator) {
            issue(line_no, key,
                  std::format("{} characters against {} in the longest built-in text: it may not fit its place",
                              game.size(), longest),
                  false);
        }
        pack.texts[*id] = game;
    }
    if (pack.code.empty()) {
        pack.code = std::string{fallback_code};
    }
    if (!valid_code(pack.code)) {
        issue(0, "pack.language", "the language code must be 1..16 letters, digits or '-'", true);
    }
    pack.name = to_pack_text(name_utf8.empty() ? pack.code : name_utf8);
    if (pack.name.size() > 24) {
        pack.name.resize(24);
    }
    return pack;
}

namespace {

std::optional<std::string> read_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::string data{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return data;
}

}  // namespace

std::vector<LanguagePackInfo> list_language_packs(const fs::path& dir) {
    std::vector<LanguagePackInfo> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path& file = it->path();
        if (file.extension() != ".txt" || !it->is_regular_file(ec)) {
            continue;
        }
        const std::string stem = file.stem().string();
        if (!valid_code(stem) || stem == "template") {
            continue;
        }
        if (const auto data = read_file(file)) {
            const LanguagePack pack = parse_language_pack(*data, stem);
            // The file name is the code (Optionen stores it); a file whose `language` line differs still works by name.
            if (pack.errors() == 0 || !pack.texts.empty()) {
                out.push_back({stem, pack.name});
            }
        }
    }
    std::ranges::sort(out, {}, &LanguagePackInfo::code);
    return out;
}

std::optional<LanguagePack> load_language_pack(const fs::path& dir, std::string_view code) {
    if (!valid_code(code)) {
        OA4_LOG_WARN("app", "language pack '{}': not a valid code", code);
        return std::nullopt;
    }
    const fs::path file = dir / (std::string{code} + ".txt");
    const auto data = read_file(file);
    if (!data) {
        OA4_LOG_WARN("app", "language pack '{}': {} cannot be read", code, file.string());
        return std::nullopt;
    }
    LanguagePack pack = parse_language_pack(*data, code);
    for (const PackIssue& i : pack.issues) {
        if (i.error) {
            OA4_LOG_WARN("app", "language pack {}: line {} {}: {}", code, i.line, i.key, i.message);
        } else {
            OA4_LOG_DEBUG("app", "language pack {}: line {} {}: {}", code, i.line, i.key, i.message);
        }
    }
    return pack;
}

std::string apply_language_pack(const fs::path& dir, std::string_view code) {
    if (code.empty()) {
        set_language_pack_texts({});
        return {};
    }
    const std::optional<LanguagePack> pack = load_language_pack(dir, code);
    if (!pack) {
        set_language_pack_texts({});
        return {};
    }
    OA4_LOG_INFO("app", "language pack '{}' ({}): {} of {} entries used", code, pack->name, pack->texts.size(),
                 pack->entries);
    set_language_pack_texts(pack->texts);
    return pack->name;
}

}  // namespace oa4::app
