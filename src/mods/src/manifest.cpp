#include "oa4/mods/manifest.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>

#include "oa4/core/log.hpp"
#include "oa4/mods/json_value.hpp"

namespace oa4::mods {
namespace {

using Type = JsonValue::Type;

constexpr std::array kReservedIds{"opena4", "vanilla", "core", "game", "mods"};
constexpr std::array kTags{"rules", "graphics", "sound", "texts", "maps", "scripts", "fixes", "cheats"};
constexpr std::array kRootKeys{
    "manifest",    "id",       "name",     "description",        "version",      "authors",   "license",
    "homepage",    "game",     "api",      "editions",           "dependencies", "conflicts", "load_after",
    "load_before", "contents", "settings", "recommends_options", "remake_only",  "tags"};
constexpr std::array kSettingKeys{"id", "type", "default", "min", "max", "choices", "name", "description"};
constexpr std::size_t kMaxNameChars = 48;
constexpr std::size_t kMaxTextChars = 2000;
constexpr std::size_t kMaxPathChars = 200;
constexpr std::size_t kMaxSettings = 64;

bool is_lower(char c) {
    return c >= 'a' && c <= 'z';
}
bool is_digit(char c) {
    return c >= '0' && c <= '9';
}
bool is_alnum(char c) {
    return is_lower(c) || is_digit(c) || (c >= 'A' && c <= 'Z');
}

// ^[a-z][a-z0-9_]*$ with a length range
bool is_identifier(std::string_view s, std::size_t min_len, std::size_t max_len) {
    return s.size() >= min_len && s.size() <= max_len && is_lower(s[0]) &&
           std::ranges::all_of(s, [](char c) { return is_lower(c) || is_digit(c) || c == '_'; });
}

// ^(any|[a-z0-9]+(-[a-z0-9]+)*)$
bool is_edition_id(std::string_view s) {
    if (s == "any") {
        return true;
    }
    bool part_start = true;
    for (const char c : s) {
        if (c == '-') {
            if (part_start) {
                return false;
            }
            part_start = true;
        } else if (is_lower(c) || is_digit(c)) {
            part_start = false;
        } else {
            return false;
        }
    }
    return !s.empty() && !part_start;
}

// ^(tweak|fix)\.[a-z0-9_.]+$
bool is_option_id(std::string_view s) {
    const auto dot = s.find('.');
    if (dot == std::string_view::npos || (s.substr(0, dot) != "tweak" && s.substr(0, dot) != "fix")) {
        return false;
    }
    const auto rest = s.substr(dot + 1);
    return !rest.empty() &&
           std::ranges::all_of(rest, [](char c) { return is_lower(c) || is_digit(c) || c == '_' || c == '.'; });
}

// Relative path inside the package: [A-Za-z0-9_][A-Za-z0-9_./-]*, no ".." segment, at most 200 characters.
bool is_package_path(std::string_view s) {
    if (s.empty() || s.size() > kMaxPathChars || !(is_alnum(s[0]) || s[0] == '_')) {
        return false;
    }
    if (!std::ranges::all_of(s, [](char c) { return is_alnum(c) || c == '_' || c == '.' || c == '/' || c == '-'; })) {
        return false;
    }
    std::size_t start = 0;
    while (start <= s.size()) {
        const auto end = std::min(s.find('/', start), s.size());
        if (s.substr(start, end - start) == "..") {
            return false;
        }
        start = end + 1;
    }
    return true;
}

// ^https?://[^\s/]+\S*$
bool is_http_url(std::string_view s) {
    const std::size_t prefix = s.starts_with("https://") ? 8U : (s.starts_with("http://") ? 7U : 0U);
    if (prefix == 0 || s.size() == prefix || s[prefix] == '/') {
        return false;
    }
    return std::ranges::none_of(s, [](char c) { return c == ' ' || (c >= '\t' && c <= '\r'); });
}

std::optional<std::uint32_t> parse_decimal(std::string_view part) {
    if (part.empty() || part.size() > 9 || !std::ranges::all_of(part, is_digit)) {
        return std::nullopt;
    }
    std::uint32_t v = 0;
    for (const char c : part) {
        v = v * 10U + static_cast<std::uint32_t>(c - '0');
    }
    return v;
}

// ^[0-9]{1,9}\.[0-9]{1,9}$
std::optional<ApiVersion> parse_api(std::string_view s) {
    const auto dot = s.find('.');
    if (dot == std::string_view::npos) {
        return std::nullopt;
    }
    const auto major = parse_decimal(s.substr(0, dot));
    const auto revision = parse_decimal(s.substr(dot + 1));
    if (!major || !revision) {
        return std::nullopt;
    }
    return ApiVersion{.major = *major, .revision = *revision};
}

std::string escape_token(std::string_view key) {
    std::string out;
    for (const char c : key) {
        if (c == '~') {
            out += "~0";
        } else if (c == '/') {
            out += "~1";
        } else {
            out += c;
        }
    }
    return out;
}

std::string child(const std::string& pointer, std::string_view key) {
    return pointer + "/" + escape_token(key);
}
std::string child(const std::string& pointer, std::size_t index) {
    return pointer + "/" + std::to_string(index);
}

JsonValue string_value(std::string text) {
    JsonValue v;
    v.type = Type::string;
    v.string = std::move(text);
    return v;
}

class Validator {
public:
    ManifestResult run(const JsonValue& root) {
        if (!root.is_object()) {
            add("", root, "is not an object (a mod.json holds one JSON object)");
            return std::move(result_);
        }
        for (const auto& [key, value] : root.members) {
            if (!key.starts_with("x-") && std::ranges::find(kRootKeys, key) == kRootKeys.end()) {
                add(child("", key), value,
                    "is an unknown property (custom keys must start with \"x-\"; check the spelling)");
            }
        }
        for (const char* key : {"manifest", "id", "name", "version", "authors", "license", "game"}) {
            if (root.find(key) == nullptr) {
                add_missing(child("", key));
            }
        }
        if (const auto* v = root.find("manifest")) {
            check_format(*v);
        }
        if (const auto* v = root.find("id")) {
            check_mod_id("/id", *v, m_.id);
        }
        if (const auto* v = root.find("name")) {
            check_localized("/name", *v, kMaxNameChars, m_.name);
        }
        if (const auto* v = root.find("description")) {
            check_localized("/description", *v, kMaxTextChars, m_.description);
        }
        if (const auto* v = root.find("version")) {
            check_version("/version", *v);
        }
        if (const auto* v = root.find("authors")) {
            check_authors("/authors", *v);
        }
        if (const auto* v = root.find("license")) {
            check_string("/license", *v, 1, 64, "a license identifier of 1 to 64 characters", m_.license);
        }
        if (const auto* v = root.find("homepage")) {
            if (check_string("/homepage", *v, 0, 0, "a string", m_.homepage) && !is_http_url(m_.homepage)) {
                add("/homepage", *v, "is not an http(s) URL");
            }
        }
        if (const auto* v = root.find("game")) {
            check_range("/game", *v, m_.game);
        }
        if (const auto* v = root.find("api")) {
            check_api("/api", *v);
        }
        if (const auto* v = root.find("editions")) {
            check_editions("/editions", *v);
        }
        if (const auto* v = root.find("dependencies")) {
            check_dependencies("/dependencies", *v);
        }
        if (const auto* v = root.find("conflicts")) {
            check_conflicts("/conflicts", *v);
        }
        if (const auto* v = root.find("load_after")) {
            check_id_list("/load_after", *v, m_.load_after);
        }
        if (const auto* v = root.find("load_before")) {
            check_id_list("/load_before", *v, m_.load_before);
        }
        if (const auto* v = root.find("contents")) {
            check_contents("/contents", *v);
        }
        if (const auto* v = root.find("settings")) {
            check_settings("/settings", *v);
        }
        if (const auto* v = root.find("recommends_options")) {
            check_options("/recommends_options", *v);
        }
        if (const auto* v = root.find("remake_only")) {
            if (v->is_bool()) {
                m_.remake_only = v->boolean;
            } else {
                add("/remake_only", *v, "is not true or false");
            }
        }
        if (const auto* v = root.find("tags")) {
            check_tags("/tags", *v);
        }
        if (m_.contents.scripts && root.find("api") == nullptr) {
            add_missing("/api", "required property is missing (needed because contents.scripts is set)");
        }
        check_semantics();
        if (result_.errors.empty()) {
            result_.manifest = std::move(m_);
        }
        return std::move(result_);
    }

private:
    void add(const std::string& pointer, const JsonValue& value, std::string message) {
        result_.errors.push_back({.pointer = pointer, .value = json_excerpt(value), .message = std::move(message)});
    }
    void add_missing(const std::string& pointer, std::string message = "required property is missing") {
        result_.errors.push_back({.pointer = pointer, .value = {}, .message = std::move(message)});
    }

    void check_format(const JsonValue& v) {
        const bool numeric = v.type == Type::integer || v.type == Type::number;
        const double n = v.type == Type::integer ? static_cast<double>(v.integer) : v.number;
        if (numeric && n == static_cast<double>(kManifestFormat)) {
            m_.manifest = kManifestFormat;
        } else if (numeric && n > static_cast<double>(kManifestFormat)) {
            add("/manifest", v, "is a newer manifest format; this OpenA4 reads format 1 (needs a newer OpenA4)");
        } else {
            add("/manifest", v, "must be the number 1 (manifest format version)");
        }
    }

    // `min_len` 0 = only the type is checked.
    bool check_string(const std::string& pointer, const JsonValue& v, std::size_t min_len, std::size_t max_len,
                      std::string_view what, std::string& out) {
        if (!v.is_string()) {
            add(pointer, v, std::format("is not {}", what));
            return false;
        }
        if (min_len != 0) {
            const auto len = utf8_length(v.string);
            if (len < min_len || len > max_len) {
                add(pointer, v, std::format("is not {} (has {} characters)", what, len));
                return false;
            }
        }
        out = v.string;
        return true;
    }

    bool check_mod_id(const std::string& pointer, const JsonValue& v, std::string& out) {
        if (!v.is_string()) {
            add(pointer, v, "is not a mod id (a string)");
        } else if (!is_identifier(v.string, 2, 48)) {
            add(pointer, v, "is not a valid mod id (2 to 48 characters: a-z, 0-9 and _, starting with a letter)");
        } else if (std::ranges::find(kReservedIds, v.string) != kReservedIds.end()) {
            add(pointer, v, "is a reserved name and cannot be a mod id");
        } else {
            out = v.string;
            return true;
        }
        return false;
    }

    void check_localized(const std::string& pointer, const JsonValue& v, std::size_t max_chars, LocalizedText& out) {
        const std::string what = std::format("a text of 1 to {} characters", max_chars);
        if (v.is_string()) {
            std::string text;
            if (check_string(pointer, v, 1, max_chars, what, text)) {
                out.texts.emplace_back("", std::move(text));
            }
        } else if (v.is_object()) {
            if (v.members.empty()) {
                add(pointer, v, "has no language (give at least one text, e.g. {\"en\": \"...\"})");
            }
            for (const auto& [lang, text] : v.members) {
                const auto ptr = child(pointer, lang);
                const bool lang_ok = lang.size() == 2 && is_lower(lang[0]) && is_lower(lang[1]);
                if (!lang_ok) {
                    add(ptr, string_value(lang),
                        "is not a language code (two lower-case letters such as \"de\" or \"en\")");
                }
                std::string t;
                if (check_string(ptr, text, 1, max_chars, what, t) && lang_ok) {
                    out.texts.emplace_back(lang, std::move(t));
                }
            }
        } else {
            add(pointer, v, "is not a text or an object of texts per language");
        }
    }

    void check_version(const std::string& pointer, const JsonValue& v) {
        if (!v.is_string()) {
            add(pointer, v, "is not a version string");
        } else if (auto s = parse_semver(v.string)) {
            m_.version = std::move(*s);
        } else {
            add(pointer, v, "is not a semantic version (MAJOR.MINOR.PATCH with an optional -prerelease, e.g. 1.2.0)");
        }
    }

    void check_authors(const std::string& pointer, const JsonValue& v) {
        if (!v.is_array()) {
            add(pointer, v, "is not a list of author names");
            return;
        }
        if (v.items.empty()) {
            add(pointer, v, "has no author (at least one is required)");
        }
        for (std::size_t i = 0; i < v.items.size(); ++i) {
            std::string name;
            if (check_string(child(pointer, i), v.items[i], 1, 64, "an author name of 1 to 64 characters", name)) {
                m_.authors.push_back(std::move(name));
            }
        }
    }

    bool check_range(const std::string& pointer, const JsonValue& v, VersionRange& out) {
        if (v.is_string()) {
            if (auto r = VersionRange::parse(v.string)) {
                out = std::move(*r);
                return true;
            }
        }
        add(pointer, v,
            "is not a version range (use \"*\", \"1.2.3\", \"^1.2.3\", \"~1.2.3\" or comparators like "
            "\">=1.2.0 <2.0.0\")");
        return false;
    }

    void check_api(const std::string& pointer, const JsonValue& v) {
        if (v.is_string()) {
            if (const auto api = parse_api(v.string)) {
                m_.api = *api;
                return;
            }
        }
        add(pointer, v, "is not an API version (\"MAJOR.REVISION\", e.g. \"1.0\")");
    }

    void check_editions(const std::string& pointer, const JsonValue& v) {
        if (!v.is_array()) {
            add(pointer, v, "is not a list of edition ids");
            return;
        }
        m_.editions.clear();
        for (std::size_t i = 0; i < v.items.size(); ++i) {
            const auto& item = v.items[i];
            if (item.is_string() && is_edition_id(item.string)) {
                m_.editions.push_back(item.string);
            } else {
                add(child(pointer, i), item, "is not an edition id (\"any\" or lower-case words joined by \"-\")");
            }
        }
    }

    // A mod id used as an object key (dependencies, conflicts).
    bool check_id_key(const std::string& pointer, const std::string& id) {
        std::string unused;
        return check_mod_id(pointer, string_value(id), unused);
    }

    void check_dependencies(const std::string& pointer, const JsonValue& v) {
        if (!v.is_object()) {
            add(pointer, v, "is not an object of mod ids and version ranges");
            return;
        }
        for (const auto& [id, value] : v.members) {
            const auto ptr = child(pointer, id);
            Dependency dep;
            dep.id = id;
            bool ok = check_id_key(ptr, id);
            if (value.is_string()) {
                ok = check_range(ptr, value, dep.range) && ok;
            } else if (value.is_object()) {
                for (const auto& [key, member] : value.members) {
                    if (key != "version" && key != "optional") {
                        add(child(ptr, key), member, "is an unknown property (only \"version\" and \"optional\")");
                        ok = false;
                    }
                }
                if (const auto* version = value.find("version")) {
                    ok = check_range(child(ptr, "version"), *version, dep.range) && ok;
                } else {
                    add_missing(child(ptr, "version"));
                    ok = false;
                }
                if (const auto* optional = value.find("optional")) {
                    if (optional->is_bool()) {
                        dep.optional = optional->boolean;
                    } else {
                        add(child(ptr, "optional"), *optional, "is not true or false");
                        ok = false;
                    }
                }
            } else {
                add(ptr, value, "is not a version range or an object {\"version\": ..., \"optional\": ...}");
                ok = false;
            }
            if (ok) {
                m_.dependencies.push_back(std::move(dep));
            }
        }
    }

    void check_conflicts(const std::string& pointer, const JsonValue& v) {
        if (!v.is_object()) {
            add(pointer, v, "is not an object of mod ids and version ranges");
            return;
        }
        for (const auto& [id, value] : v.members) {
            const auto ptr = child(pointer, id);
            Conflict conflict;
            conflict.id = id;
            const bool key_ok = check_id_key(ptr, id);
            if (check_range(ptr, value, conflict.range) && key_ok) {
                m_.conflicts.push_back(std::move(conflict));
            }
        }
    }

    void check_id_list(const std::string& pointer, const JsonValue& v, std::vector<std::string>& out) {
        if (!v.is_array()) {
            add(pointer, v, "is not a list of mod ids");
            return;
        }
        std::set<std::string> seen;
        for (std::size_t i = 0; i < v.items.size(); ++i) {
            std::string id;
            if (!check_mod_id(child(pointer, i), v.items[i], id)) {
                continue;
            }
            if (seen.insert(id).second) {
                out.push_back(std::move(id));
            } else {
                add(child(pointer, i), v.items[i], "is listed twice");
            }
        }
    }

    bool check_path(const std::string& pointer, const JsonValue& v, std::string& out) {
        if (v.is_string() && is_package_path(v.string)) {
            out = v.string;
            return true;
        }
        add(pointer, v,
            std::format("is not a package path (relative, at most {} characters of A-Z a-z 0-9 _ . / -, no \"..\")",
                        kMaxPathChars));
        return false;
    }

    void check_path_list(const std::string& pointer, const JsonValue& v, std::vector<std::string>& out) {
        if (!v.is_array()) {
            add(pointer, v, "is not a list of package paths");
            return;
        }
        for (std::size_t i = 0; i < v.items.size(); ++i) {
            std::string path;
            if (check_path(child(pointer, i), v.items[i], path)) {
                out.push_back(std::move(path));
            }
        }
    }

    void check_contents(const std::string& pointer, const JsonValue& v) {
        if (!v.is_object()) {
            add(pointer, v, "is not an object");
            return;
        }
        for (const auto& [key, value] : v.members) {
            const auto ptr = child(pointer, key);
            if (key == "rules") {
                check_path_list(ptr, value, m_.contents.rules);
            } else if (key == "maps") {
                check_path_list(ptr, value, m_.contents.maps);
            } else if (key == "texts") {
                check_path(ptr, value, m_.contents.texts);
            } else if (key == "assets") {
                check_path(ptr, value, m_.contents.assets);
            } else if (key == "scripts") {
                check_scripts(ptr, value);
            } else {
                add(ptr, value, "is an unknown property (rules, texts, assets, maps, scripts)");
            }
        }
    }

    void check_scripts(const std::string& pointer, const JsonValue& v) {
        if (!v.is_object()) {
            add(pointer, v, "is not an object with \"sim\" and/or \"ui\"");
            return;
        }
        ScriptPaths scripts;
        for (const auto& [key, value] : v.members) {
            const auto ptr = child(pointer, key);
            if (key == "sim") {
                check_path(ptr, value, scripts.sim);
            } else if (key == "ui") {
                check_path(ptr, value, scripts.ui);
            } else {
                add(ptr, value, "is an unknown property (only \"sim\" and \"ui\")");
            }
        }
        m_.contents.scripts = std::move(scripts);
    }

    void check_options(const std::string& pointer, const JsonValue& v) {
        if (!v.is_array()) {
            add(pointer, v, "is not a list of option names");
            return;
        }
        for (std::size_t i = 0; i < v.items.size(); ++i) {
            const auto& item = v.items[i];
            if (item.is_string() && is_option_id(item.string)) {
                m_.recommends_options.push_back(item.string);
            } else {
                add(child(pointer, i), item, "is not an option name (\"tweak.<name>\" or \"fix.<name>\")");
            }
        }
    }

    void check_tags(const std::string& pointer, const JsonValue& v) {
        if (!v.is_array()) {
            add(pointer, v, "is not a list of tags");
            return;
        }
        for (std::size_t i = 0; i < v.items.size(); ++i) {
            const auto& item = v.items[i];
            if (item.is_string() && std::ranges::find(kTags, item.string) != kTags.end()) {
                m_.tags.push_back(item.string);
            } else {
                add(child(pointer, i), item,
                    "is not a known tag (rules, graphics, sound, texts, maps, scripts, fixes, cheats)");
            }
        }
    }

    void check_settings(const std::string& pointer, const JsonValue& v) {
        if (!v.is_array()) {
            add(pointer, v, "is not a list of settings");
            return;
        }
        if (v.items.size() > kMaxSettings) {
            add(pointer, v, std::format("has {} entries (at most {})", v.items.size(), kMaxSettings));
        }
        std::set<std::string> ids;
        for (std::size_t i = 0; i < v.items.size(); ++i) {
            const auto ptr = child(pointer, i);
            const auto before = result_.errors.size();
            Setting s;
            check_setting(ptr, v.items[i], s);
            if (result_.errors.size() != before) {
                continue;
            }
            if (ids.insert(s.id).second) {
                m_.settings.push_back(std::move(s));
            } else {
                add(child(ptr, "id"), *v.items[i].find("id"), "is used by another setting of this mod");
            }
        }
    }

    void check_setting(const std::string& ptr, const JsonValue& v, Setting& s) {
        if (!v.is_object()) {
            add(ptr, v, "is not a setting object");
            return;
        }
        for (const auto& [key, value] : v.members) {
            if (std::ranges::find(kSettingKeys, key) == kSettingKeys.end()) {
                add(child(ptr, key), value, "is an unknown property of a setting");
            }
        }
        for (const char* key : {"id", "type", "default", "name"}) {
            if (v.find(key) == nullptr) {
                add_missing(child(ptr, key));
            }
        }
        if (const auto* id = v.find("id")) {
            if (id->is_string() && is_identifier(id->string, 1, 32)) {
                s.id = id->string;
            } else {
                add(child(ptr, "id"), *id,
                    "is not a setting id (1 to 32 characters: a-z, 0-9 and _, starting with a letter)");
            }
        }
        bool type_ok = false;
        if (const auto* type = v.find("type")) {
            const std::string_view t = type->is_string() ? std::string_view{type->string} : std::string_view{};
            if (t == "bool" || t == "int" || t == "choice") {
                s.type = t == "bool" ? Setting::Type::boolean
                                     : (t == "int" ? Setting::Type::integer : Setting::Type::choice);
                type_ok = true;
            } else {
                add(child(ptr, "type"), *type, "is not a setting type (bool, int or choice)");
            }
        }
        const auto* def = v.find("default");
        bool default_ok = false;
        if (def != nullptr) {
            default_ok = def->is_bool() || def->is_string() || def->is_integer();
            if (!default_ok) {
                add(child(ptr, "default"), *def, "is not a boolean, an integer or a string");
            }
        }
        const auto int_member = [&](const char* key, std::optional<std::int64_t>& out) {
            if (const auto* m = v.find(key)) {
                if (m->is_integer()) {
                    out = m->as_integer();
                } else {
                    add(child(ptr, key), *m, "is not an integer");
                }
            }
        };
        int_member("min", s.min);
        int_member("max", s.max);
        const auto* choices = v.find("choices");
        if (choices != nullptr) {
            check_choices(child(ptr, "choices"), *choices, s.choices);
        }
        if (const auto* n = v.find("name")) {
            check_localized(child(ptr, "name"), *n, kMaxTextChars, s.name);
        }
        if (const auto* d = v.find("description")) {
            check_localized(child(ptr, "description"), *d, kMaxTextChars, s.description);
        }
        if (type_ok && default_ok) {
            check_setting_semantics(ptr, v, s, *def);
        }
    }

    void check_choices(const std::string& pointer, const JsonValue& v, std::vector<std::string>& out) {
        if (!v.is_array()) {
            add(pointer, v, "is not a list of choices");
            return;
        }
        if (v.items.size() < 2) {
            add(pointer, v, "has fewer than 2 choices");
        }
        for (std::size_t i = 0; i < v.items.size(); ++i) {
            if (v.items[i].is_string()) {
                out.push_back(v.items[i].string);
            } else {
                add(child(pointer, i), v.items[i], "is not a string");
            }
        }
    }

    // Semantic rules the schema cannot express: the default matches the type, the limits and the choices.
    void check_setting_semantics(const std::string& ptr, const JsonValue& v, Setting& s, const JsonValue& def) {
        const auto dptr = child(ptr, "default");
        const auto* choices = v.find("choices");
        switch (s.type) {
            case Setting::Type::boolean:
                if (def.is_bool()) {
                    s.default_bool = def.boolean;
                } else {
                    add(dptr, def, "is not true or false (the setting type is \"bool\")");
                }
                break;
            case Setting::Type::integer:
                if (def.is_integer()) {
                    s.default_int = def.as_integer();
                    if ((s.min && s.default_int < *s.min) || (s.max && s.default_int > *s.max)) {
                        add(dptr, def, "is outside the min/max range of the setting");
                    }
                } else {
                    add(dptr, def, "is not an integer (the setting type is \"int\")");
                }
                if (s.min && s.max && *s.min > *s.max) {
                    add(child(ptr, "min"), *v.find("min"), "is larger than \"max\"");
                }
                break;
            case Setting::Type::choice:
                if (choices == nullptr) {
                    add_missing(child(ptr, "choices"), "required property is missing (the setting type is \"choice\")");
                } else if (def.is_string()) {
                    s.default_choice = def.string;
                    if (std::ranges::find(s.choices, s.default_choice) == s.choices.end()) {
                        add(dptr, def, "is not one of the choices");
                    }
                } else {
                    add(dptr, def, "is not a string (the setting type is \"choice\")");
                }
                if (std::set<std::string>(s.choices.begin(), s.choices.end()).size() != s.choices.size()) {
                    add(child(ptr, "choices"), *choices, "lists a choice twice");
                }
                break;
        }
        if (s.type != Setting::Type::integer) {
            for (const char* key : {"min", "max"}) {
                if (const auto* m = v.find(key)) {
                    add(child(ptr, key), *m, "is only allowed for settings of type \"int\"");
                }
            }
        }
        if (s.type != Setting::Type::choice && choices != nullptr) {
            add(child(ptr, "choices"), *choices, "is only allowed for settings of type \"choice\"");
        }
    }

    // Rules across fields (not in the JSON schema).
    void check_semantics() {
        if (m_.id.empty()) {
            return;
        }
        const auto self = [&](const std::string& pointer, const std::string& id) {
            if (id == m_.id) {
                add(pointer, string_value(id), "refers to the mod itself");
            }
        };
        for (const auto& d : m_.dependencies) {
            self(child("/dependencies", d.id), d.id);
        }
        for (const auto& c : m_.conflicts) {
            self(child("/conflicts", c.id), c.id);
        }
        for (std::size_t i = 0; i < m_.load_after.size(); ++i) {
            self(child("/load_after", i), m_.load_after[i]);
        }
        for (std::size_t i = 0; i < m_.load_before.size(); ++i) {
            self(child("/load_before", i), m_.load_before[i]);
        }
        for (const auto& c : m_.conflicts) {
            const auto required = [&](const Dependency& d) { return d.id == c.id && !d.optional; };
            if (std::ranges::any_of(m_.dependencies, required)) {
                add(child("/conflicts", c.id), string_value(c.id), "is also a required dependency");
            }
        }
    }

    ModManifest m_;
    ManifestResult result_;
};

}  // namespace

std::string_view LocalizedText::get(std::string_view language) const noexcept {
    const std::array<std::string_view, 3> order{language, "en", ""};
    for (const auto wanted : order) {
        for (const auto& [lang, text] : texts) {
            if (lang == wanted) {
                return text;
            }
        }
    }
    return texts.empty() ? std::string_view{} : std::string_view{texts.front().second};
}

std::string ManifestError::to_string() const {
    const std::string where = pointer.empty() ? "(document)" : pointer;
    return value.empty() ? std::format("{}: {}", where, message) : std::format("{}: {} {}", where, value, message);
}

bool is_valid_mod_id(std::string_view id) noexcept {
    return is_identifier(id, 2, 48) && std::ranges::find(kReservedIds, id) == kReservedIds.end();
}

ManifestResult parse_manifest(std::string_view text) {
    OA4_LOG_SCOPE("parse_manifest", "bytes={}", text.size());
    ManifestResult failed;
    if (text.size() > kMaxManifestBytes) {
        failed.errors.push_back({.pointer = {},
                                 .value = std::format("{} bytes", text.size()),
                                 .message = std::format("is larger than the limit of {} bytes", kMaxManifestBytes)});
        return failed;
    }
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.remove_prefix(3);  // UTF-8 byte order mark written by some editors
    }
    const auto parsed = parse_json(text);
    if (!parsed.value) {
        failed.errors.push_back({.pointer = {}, .value = {}, .message = "invalid JSON, " + parsed.error});
        return failed;
    }
    return Validator{}.run(*parsed.value);
}

ManifestResult load_manifest_file(const std::filesystem::path& path) {
    std::error_code ec;
    auto file = path;
    if (std::filesystem::is_directory(path, ec)) {
        file /= "mod.json";
    }
    OA4_LOG_SCOPE("load_manifest_file", "file={}", log::path_str(file));
    ManifestResult result;
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        result.errors.push_back({.pointer = {}, .value = {}, .message = "cannot open the manifest file"});
    } else {
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        result = parse_manifest(text);
    }
    for (const auto& e : result.errors) {
        OA4_LOG_WARN("mods", "{}: {}", log::path_str(file), e.to_string());
    }
    if (result.ok()) {
        OA4_LOG_DEBUG("mods", "{}: manifest of '{}' {} is valid", log::path_str(file), result.manifest->id,
                      result.manifest->version.to_string());
    }
    return result;
}

}  // namespace oa4::mods
