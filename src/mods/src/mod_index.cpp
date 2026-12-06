#include "oa4/mods/mod_index.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <utility>

#include "oa4/content/json.hpp"
#include "oa4/mods/json_value.hpp"
#include "oa4/mods/zip_reader.hpp"

namespace oa4::mods {

namespace {

constexpr std::size_t kMaxErrors = 50;
constexpr std::size_t kMaxIndexNameChars = 64;
constexpr std::size_t kMaxModNameChars = 48;  // as in mod.json
constexpr std::size_t kMaxDescriptionChars = 2000;
constexpr std::size_t kMaxAuthors = 64;

constexpr std::array kRootKeys{"format", "name", "sequence", "generated", "expires", "mods"};
constexpr std::array kModKeys{"id", "name", "description", "authors", "license", "homepage", "versions"};
constexpr std::array kVersionKeys{"version", "url", "sha256", "size", "game", "package_hash"};

bool is_hex64(std::string_view s) {
    return s.size() == 64 &&
           std::ranges::all_of(s, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

bool has_space_or_control(std::string_view s) {
    return std::ranges::any_of(s, [](char c) {
        const auto u = static_cast<unsigned char>(c);
        return u <= 0x20 || u == 0x7F;
    });
}

bool is_http_url(std::string_view s) {
    const std::size_t prefix = s.starts_with("https://") ? 8U : (s.starts_with("http://") ? 7U : 0U);
    return prefix != 0 && s.size() > prefix && s[prefix] != '/' && !has_space_or_control(s);
}

// Relative package URL: package path rules plus a plain character set (no %, #, ?, so it needs no decoding).
bool is_plain_relative(std::string_view s) {
    const bool chars = std::ranges::all_of(s, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ||
               c == '_' || c == '/';
    });
    return chars && !check_package_path(s).has_value();
}

std::string escape_pointer(std::string_view key) {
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

class Validator {
public:
    std::vector<std::string> errors;

    void add(const std::string& pointer, const JsonValue* value, std::string_view message) {
        if (errors.size() < kMaxErrors) {
            errors.push_back(value == nullptr ? std::format("{}: {}", pointer.empty() ? "/" : pointer, message)
                                              : std::format("{}: {} {}", pointer.empty() ? "/" : pointer,
                                                            json_excerpt(*value), message));
        } else if (errors.size() == kMaxErrors) {
            errors.emplace_back("... more problems not listed");
        }
    }

    template <std::size_t N>
    bool object(const std::string& pointer, const JsonValue& v, const std::array<const char*, N>& keys) {
        if (!v.is_object()) {
            add(pointer, &v, "is not an object");
            return false;
        }
        for (const auto& m : v.members) {
            if (std::ranges::none_of(keys, [&](const char* k) { return m.key == k; })) {
                add(pointer + "/" + escape_pointer(m.key), nullptr, "unknown property (typo?)");
            }
        }
        return true;
    }

    const JsonValue* required(const std::string& pointer, const JsonValue& obj, const char* key) {
        const JsonValue* v = obj.find(key);
        if (v == nullptr) {
            add(pointer + "/" + key, nullptr, "required property is missing");
        }
        return v;
    }

    bool text(const std::string& pointer, const JsonValue& v, std::size_t min, std::size_t max, std::string& out) {
        if (!v.is_string()) {
            add(pointer, &v, "is not a string");
            return false;
        }
        const std::size_t n = utf8_length(v.string);
        if (n < min || n > max) {
            add(pointer, &v, std::format("must have {} to {} characters", min, max));
            return false;
        }
        out = v.string;
        return true;
    }

    bool integer(const std::string& pointer, const JsonValue& v, std::int64_t min, std::int64_t max,
                 std::int64_t& out) {
        if (!v.is_integer() || v.as_integer() < min || v.as_integer() > max) {
            add(pointer, &v, std::format("is not an integer from {} to {}", min, max));
            return false;
        }
        out = v.as_integer();
        return true;
    }

    void localized(const std::string& pointer, const JsonValue& v, std::size_t max, LocalizedText& out) {
        if (v.is_string()) {
            std::string t;
            if (text(pointer, v, 1, max, t)) {
                out.texts.emplace_back("", std::move(t));
            }
            return;
        }
        if (!v.is_object() || v.members.empty()) {
            add(pointer, &v, "is not a text or an object of texts per language");
            return;
        }
        for (const auto& [lang, value] : v.members) {
            const std::string ptr = pointer + "/" + escape_pointer(lang);
            if (lang.size() != 2 || lang[0] < 'a' || lang[0] > 'z' || lang[1] < 'a' || lang[1] > 'z') {
                add(ptr, nullptr, "is not a language code (two lower-case letters such as \"de\" or \"en\")");
                continue;
            }
            std::string t;
            if (text(ptr, value, 1, max, t)) {
                out.texts.emplace_back(lang, std::move(t));
            }
        }
    }

    std::optional<ModIndex> root(const JsonValue& v) {
        if (!object("", v, kRootKeys)) {
            return std::nullopt;
        }
        ModIndex index;
        if (const auto* f = required("", v, "format")) {
            std::int64_t format = 0;
            if (f->is_integer() && f->as_integer() > kIndexFormat) {
                add("/format", f, std::format("is newer than this game understands (format {})", kIndexFormat));
            } else if (integer("/format", *f, kIndexFormat, kIndexFormat, format)) {
                index.format = static_cast<int>(format);
            }
        }
        if (const auto* n = required("", v, "name")) {
            text("/name", *n, 1, kMaxIndexNameChars, index.name);
        }
        if (const auto* s = required("", v, "sequence")) {
            integer("/sequence", *s, 1, kMaxIndexInteger, index.sequence);
        }
        if (const auto* g = required("", v, "generated")) {
            integer("/generated", *g, 0, kMaxIndexInteger, index.generated);
        }
        // Required (freeze protection): an index without an end date could be replayed by a mirror forever.
        if (const auto* e = required("", v, "expires")) {
            std::int64_t expires = 0;
            if (integer("/expires", *e, 0, kMaxIndexInteger, expires)) {
                if (expires <= index.generated) {
                    add("/expires", e, "must be later than \"generated\"");
                } else if (expires - index.generated > kMaxIndexLifetimeSeconds) {
                    add("/expires", e,
                        std::format("is more than {} days after \"generated\"", kMaxIndexLifetimeSeconds / 86'400));
                }
                index.expires = expires;
            }
        }
        if (const auto* mods = required("", v, "mods")) {
            if (!mods->is_array()) {
                add("/mods", mods, "is not a list");
            } else if (mods->items.size() > kMaxIndexMods) {
                add("/mods", nullptr, std::format("has more than {} entries", kMaxIndexMods));
            } else {
                std::set<std::string, std::less<>> ids;
                for (std::size_t i = 0; i < mods->items.size(); ++i) {
                    auto mod = entry(std::format("/mods/{}", i), mods->items[i]);
                    if (!mod) {
                        continue;
                    }
                    if (!ids.insert(mod->id).second) {
                        add(std::format("/mods/{}/id", i), nullptr, std::format("'{}' is listed twice", mod->id));
                        continue;
                    }
                    index.mods.push_back(std::move(*mod));
                }
            }
        }
        if (!errors.empty()) {
            return std::nullopt;
        }
        return index;
    }

private:
    std::optional<IndexMod> entry(const std::string& ptr, const JsonValue& v) {
        const std::size_t before = errors.size();
        if (!object(ptr, v, kModKeys)) {
            return std::nullopt;
        }
        IndexMod mod;
        if (const auto* id = required(ptr, v, "id")) {
            if (!id->is_string() || !is_valid_mod_id(id->string)) {
                add(ptr + "/id", id,
                    "is not a valid mod id (2 to 48 characters: a-z, 0-9 and _, starting with a letter, not reserved)");
            } else {
                mod.id = id->string;
            }
        }
        if (const auto* n = required(ptr, v, "name")) {
            localized(ptr + "/name", *n, kMaxModNameChars, mod.name);
        }
        if (const auto* d = v.find("description")) {
            localized(ptr + "/description", *d, kMaxDescriptionChars, mod.description);
        }
        if (const auto* a = required(ptr, v, "authors")) {
            if (!a->is_array() || a->items.empty() || a->items.size() > kMaxAuthors) {
                add(ptr + "/authors", a, std::format("is not a list of 1 to {} author names", kMaxAuthors));
            } else {
                for (std::size_t i = 0; i < a->items.size(); ++i) {
                    std::string name;
                    if (text(std::format("{}/authors/{}", ptr, i), a->items[i], 1, 64, name)) {
                        mod.authors.push_back(std::move(name));
                    }
                }
            }
        }
        if (const auto* l = required(ptr, v, "license")) {
            text(ptr + "/license", *l, 1, 64, mod.license);
        }
        if (const auto* h = v.find("homepage")) {
            if (!h->is_string() || h->string.size() > kMaxIndexUrlChars || !is_http_url(h->string)) {
                add(ptr + "/homepage", h, "is not an http(s) URL");
            } else {
                mod.homepage = h->string;
            }
        }
        if (const auto* vs = required(ptr, v, "versions")) {
            if (!vs->is_array() || vs->items.empty() || vs->items.size() > kMaxIndexVersions) {
                add(ptr + "/versions", vs, std::format("is not a list of 1 to {} versions", kMaxIndexVersions));
            } else {
                for (std::size_t i = 0; i < vs->items.size(); ++i) {
                    auto ver = version(std::format("{}/versions/{}", ptr, i), vs->items[i]);
                    if (!ver) {
                        continue;
                    }
                    const bool dup = std::ranges::any_of(
                        mod.versions, [&](const IndexVersion& o) { return o.version == ver->version; });
                    if (dup) {
                        add(std::format("{}/versions/{}/version", ptr, i), nullptr,
                            std::format("{} is listed twice", ver->version.to_string()));
                        continue;
                    }
                    mod.versions.push_back(std::move(*ver));
                }
            }
        }
        if (errors.size() != before) {
            return std::nullopt;
        }
        std::ranges::sort(mod.versions, [](const IndexVersion& a, const IndexVersion& b) {
            return compare_versions(a.version, b.version) == std::strong_ordering::greater;
        });
        return mod;
    }

    std::optional<IndexVersion> version(const std::string& ptr, const JsonValue& v) {
        const std::size_t before = errors.size();
        if (!object(ptr, v, kVersionKeys)) {
            return std::nullopt;
        }
        IndexVersion out;
        if (const auto* s = required(ptr, v, "version")) {
            if (auto parsed = s->is_string() ? parse_semver(s->string) : std::nullopt) {
                out.version = std::move(*parsed);
            } else {
                add(ptr + "/version", s, "is not a semantic version (MAJOR.MINOR.PATCH[-prerelease])");
            }
        }
        if (const auto* u = required(ptr, v, "url")) {
            const bool ok =
                u->is_string() && !u->string.empty() && u->string.size() <= kMaxIndexUrlChars &&
                !has_space_or_control(u->string) &&
                (u->string.starts_with("https://") || u->string.starts_with("file://") || is_plain_relative(u->string));
            if (ok) {
                out.url = u->string;
            } else {
                add(ptr + "/url", u,
                    "is not a package URL (a relative path such as \"mod-1.0.0.zip\" without \"..\", or https://)");
            }
        }
        if (const auto* h = required(ptr, v, "sha256")) {
            if (h->is_string() && is_hex64(h->string)) {
                out.sha256 = h->string;
            } else {
                add(ptr + "/sha256", h, "is not a SHA-256 (64 lower-case hex digits)");
            }
        }
        if (const auto* s = required(ptr, v, "size")) {
            std::int64_t size = 0;
            if (integer(ptr + "/size", *s, 1, static_cast<std::int64_t>(kMaxIndexPackageBytes), size)) {
                out.size = static_cast<std::uint64_t>(size);
            }
        }
        if (const auto* g = required(ptr, v, "game")) {
            if (auto range = g->is_string() ? VersionRange::parse(g->string) : std::nullopt) {
                out.game = std::move(*range);
            } else {
                add(ptr + "/game", g, "is not a version range");
            }
        }
        if (const auto* p = v.find("package_hash")) {
            if (p->is_string() && is_hex64(p->string)) {
                out.package_hash = p->string;
            } else {
                add(ptr + "/package_hash", p, "is not a package hash (64 lower-case hex digits)");
            }
        }
        if (errors.size() != before) {
            return std::nullopt;
        }
        return out;
    }
};

void write_localized(content::JsonWriter& w, const LocalizedText& t) {
    if (t.texts.size() == 1 && t.texts.front().first.empty()) {
        w.value(t.texts.front().second);
        return;
    }
    w.begin_object();
    for (const auto& [lang, text] : t.texts) {
        if (!lang.empty()) {
            w.key(lang).value(text);
        }
    }
    w.end_object();
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

}  // namespace

const IndexMod* ModIndex::find(std::string_view id) const noexcept {
    const auto it = std::ranges::find(mods, id, &IndexMod::id);
    return it == mods.end() ? nullptr : &*it;
}

IndexParseResult parse_mod_index(std::string_view text) {
    IndexParseResult result;
    if (text.size() > kMaxIndexBytes) {
        result.errors.push_back(std::format("index is {} bytes; at most {} are allowed", text.size(), kMaxIndexBytes));
        return result;
    }
    auto parsed = parse_json(text);
    if (!parsed.value) {
        result.errors.push_back("not valid JSON: " + parsed.error);
        return result;
    }
    Validator v;
    result.index = v.root(*parsed.value);
    result.errors = std::move(v.errors);
    if (!result.errors.empty()) {
        result.index.reset();
    }
    return result;
}

std::string write_mod_index(const ModIndex& index) {
    content::JsonWriter w(true);
    w.begin_object();
    w.key("format").value(index.format);
    w.key("name").value(index.name);
    w.key("sequence").value(index.sequence);
    w.key("generated").value(index.generated);
    w.key("expires").value(index.expires);
    w.key("mods").begin_array();
    for (const IndexMod& m : index.mods) {
        w.begin_object();
        w.key("id").value(m.id);
        w.key("name");
        write_localized(w, m.name);
        if (!m.description.empty()) {
            w.key("description");
            write_localized(w, m.description);
        }
        w.key("authors").begin_array();
        for (const auto& a : m.authors) {
            w.value(a);
        }
        w.end_array();
        w.key("license").value(m.license);
        if (!m.homepage.empty()) {
            w.key("homepage").value(m.homepage);
        }
        w.key("versions").begin_array();
        for (const IndexVersion& v : m.versions) {
            w.begin_object();
            w.key("version").value(v.version.to_string());
            w.key("url").value(v.url);
            w.key("sha256").value(v.sha256);
            w.key("size").value(v.size);
            w.key("game").value(v.game.text());
            if (!v.package_hash.empty()) {
                w.key("package_hash").value(v.package_hash);
            }
            w.end_object();
        }
        w.end_array();
        w.end_object();
    }
    w.end_array();
    w.end_object();
    return w.str() + "\n";
}

const IndexVersion* newest_compatible(const IndexMod& mod, const Semver& game_version) noexcept {
    const IndexVersion* best = nullptr;
    for (const IndexVersion& v : mod.versions) {
        if (v.game.contains(game_version) &&
            (best == nullptr || compare_versions(v.version, best->version) == std::strong_ordering::greater)) {
            best = &v;
        }
    }
    return best;
}

std::optional<std::string> resolve_package_url(std::string_view index_url, std::string_view url, std::string& error) {
    const bool index_is_file = index_url.starts_with("file://");
    if (!index_is_file && !index_url.starts_with("https://")) {
        error = "the index URL must start with https:// or file://";
        return std::nullopt;
    }
    if (url.empty() || url.size() > kMaxIndexUrlChars || has_space_or_control(url)) {
        error = "empty or invalid package URL";
        return std::nullopt;
    }
    if (url.starts_with("https://")) {
        if (url.size() == 8 || url[8] == '/') {
            error = "https:// URL without a host";
            return std::nullopt;
        }
        return std::string{url};
    }
    if (url.starts_with("file://")) {
        if (!index_is_file) {
            error = "a file:// package URL is only allowed in an index loaded from file://";
            return std::nullopt;
        }
        return std::string{url};
    }
    if (!is_plain_relative(url)) {
        error = "a relative package URL may use only a-z A-Z 0-9 . - _ / and no \"..\" or \".\" parts";
        return std::nullopt;
    }
    const auto slash = index_url.rfind('/');
    return std::string{index_url.substr(0, slash + 1)} + std::string{url};
}

std::optional<std::filesystem::path> file_url_to_path(std::string_view url, std::string& error) {
    if (!url.starts_with("file://")) {
        error = "not a file:// URL";
        return std::nullopt;
    }
    std::string_view rest = url.substr(7);
    if (rest.starts_with("localhost/")) {
        rest.remove_prefix(9);
    }
    if (!rest.starts_with("/")) {
        error = "a file:// URL needs an absolute path (file:///C:/folder/index.json or file:///home/me/index.json)";
        return std::nullopt;
    }
    std::string decoded;
    for (std::size_t i = 0; i < rest.size(); ++i) {
        char c = rest[i];
        if (c == '%') {
            const int hi = i + 2 < rest.size() ? hex_value(rest[i + 1]) : -1;
            const int lo = i + 2 < rest.size() ? hex_value(rest[i + 2]) : -1;
            if (hi < 0 || lo < 0) {
                error = "bad percent escape in the file:// URL";
                return std::nullopt;
            }
            c = static_cast<char>((hi << 4) | lo);
            i += 2;
        }
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7F) {
            error = "control character in the file:// URL";
            return std::nullopt;
        }
        if (c == '?' || c == '#') {
            error = "query or fragment in the file:// URL";
            return std::nullopt;
        }
        decoded += c;
    }
#ifdef _WIN32
    // "/C:/x" -> "C:/x"
    if (decoded.size() >= 3 && decoded[0] == '/' && decoded[2] == ':') {
        decoded.erase(0, 1);
    } else {
        error = "a file:// URL on Windows needs a drive letter (file:///C:/folder/index.json)";
        return std::nullopt;
    }
#endif
    return std::filesystem::path(std::u8string(decoded.begin(), decoded.end()));
}

std::string path_to_file_url(const std::filesystem::path& path) {
    const std::u8string generic = std::filesystem::absolute(path).generic_u8string();
    std::string out = "file://";
#ifdef _WIN32
    out += '/';
#endif
    for (const char8_t ch : generic) {
        const auto c = static_cast<unsigned char>(ch);
        const bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                          c == '.' || c == '_' || c == '~' || c == '/' || c == ':';
        if (keep) {
            out += static_cast<char>(c);
        } else {
            out += std::format("%{:02X}", c);
        }
    }
    return out;
}

std::string url_file_name(std::string_view url) {
    const auto slash = url.rfind('/');
    return std::string{slash == std::string_view::npos ? url : url.substr(slash + 1)};
}

}  // namespace oa4::mods
