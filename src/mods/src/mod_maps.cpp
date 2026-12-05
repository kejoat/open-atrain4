#include "oa4/mods/mod_maps.hpp"

#include <array>
#include <cctype>
#include <format>
#include <optional>
#include <span>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/mods/json_value.hpp"

namespace oa4::mods {

namespace {

bool reserved_folder(std::string_view upper) {
    return upper.size() == 5 && upper.starts_with("MAP") && std::isdigit(static_cast<unsigned char>(upper[3])) != 0 &&
           std::isdigit(static_cast<unsigned char>(upper[4])) != 0;
}

// Reads {"de": "...", "en": "..."}; returns the problem or nullopt.
std::optional<std::string> read_texts(const JsonValue& v, std::string_view member, bool is_name,
                                      std::map<std::string, std::string>& out) {
    if (!v.is_object()) {
        return std::format("\"{}\" must be an object with \"de\" and/or \"en\"", member);
    }
    for (const JsonMember& m : v.members) {
        if (m.key != "de" && m.key != "en") {
            return std::format("\"{}/{}\": unknown language (allowed: de, en)", member, m.key);
        }
        if (!m.value.is_string() || m.value.string.empty()) {
            return std::format("\"{}/{}\" must be a non-empty string", member, m.key);
        }
        if (!is_name) {
            out[m.key] = m.value.string;
            continue;
        }
        std::string game = formats::utf8_to_game_text(m.value.string);
        if (formats::game_text_to_utf8(game) != m.value.string) {
            return std::format("\"{}/{}\": \"{}\" has characters the game font does not have", member, m.key,
                               m.value.string);
        }
        if (game.size() > kMaxMapNameLength) {
            return std::format("\"{}/{}\": \"{}\" has {} characters, at most {}", member, m.key, m.value.string,
                               game.size(), kMaxMapNameLength);
        }
        out[m.key] = std::move(game);
    }
    if (is_name && out.empty()) {
        return std::format("\"{}\" needs \"de\" or \"en\"", member);
    }
    return std::nullopt;
}

// "remake_only": {"start_cash": n, "start_date": {"year", "month", "day"}, "dosbox_ignores": true} (map-editor.md E6).
std::optional<std::string> read_remake_only(const JsonValue& v, ModMap& map) {
    if (!v.is_object()) {
        return std::string{"\"remake_only\" must be an object"};
    }
    for (const JsonMember& m : v.members) {
        if (m.key == "start_cash") {
            constexpr std::int64_t kMaxCash = 2'000'000'000;
            if (!m.value.is_integer() || m.value.as_integer() < 0 || m.value.as_integer() > kMaxCash) {
                return std::format("\"remake_only/start_cash\" is {}, expected a number 0..{}", json_excerpt(m.value),
                                   kMaxCash);
            }
            map.start_cash = static_cast<std::int32_t>(m.value.as_integer());
        } else if (m.key == "start_date") {
            std::array<unsigned, 3> date{};
            constexpr std::array<std::string_view, 3> kKeys{"year", "month", "day"};
            constexpr std::array<std::int64_t, 3> kMax{999, 12, 31};
            for (std::size_t k = 0; k < kKeys.size(); ++k) {
                const JsonValue* f = m.value.is_object() ? m.value.find(kKeys[k]) : nullptr;
                if (f == nullptr || !f->is_integer() || f->as_integer() < 1 || f->as_integer() > kMax[k]) {
                    return std::format(
                        "\"remake_only/start_date\" is {}, expected {{\"year\": 1..999, \"month\": 1..12, \"day\": "
                        "1..31}}",
                        json_excerpt(m.value));
                }
                date[k] = static_cast<unsigned>(f->as_integer());
            }
            if (m.value.members.size() != kKeys.size()) {
                return std::format("\"remake_only/start_date\" is {}: only year, month and day are allowed",
                                   json_excerpt(m.value));
            }
            map.start_date = date;
        } else if (m.key == "dosbox_ignores") {
            if (!m.value.is_bool()) {
                return std::string{"\"remake_only/dosbox_ignores\" must be true or false"};
            }
        } else {
            return std::format("\"remake_only/{}\": unknown member (allowed: start_cash, start_date, dosbox_ignores)",
                               m.key);
        }
    }
    return std::nullopt;
}

std::optional<std::string> parse_map_json(std::span<const std::uint8_t> bytes, ModMap& map) {
    if (bytes.size() > kMaxDataFileBytes) {
        return std::format("map.json: {} bytes, more than the limit of {}", bytes.size(), kMaxDataFileBytes);
    }
    const JsonParseResult parsed =
        parse_json(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    if (!parsed.value) {
        return "map.json: " + parsed.error;
    }
    if (!parsed.value->is_object()) {
        return std::string{"map.json must hold a JSON object"};
    }
    bool have_name = false;
    for (const JsonMember& m : parsed.value->members) {
        if (m.key == "name") {
            have_name = true;
            if (auto problem = read_texts(m.value, "name", true, map.name)) {
                return "map.json: " + *problem;
            }
        } else if (m.key == "description") {
            if (auto problem = read_texts(m.value, "description", false, map.description)) {
                return "map.json: " + *problem;
            }
        } else if (m.key == "scenario") {
            if (!m.value.is_integer() || m.value.as_integer() < 1 || m.value.as_integer() > 10) {
                return std::format("map.json: \"scenario\" is {}, expected a number 1..10", json_excerpt(m.value));
            }
            map.scenario = static_cast<unsigned>(m.value.as_integer());
        } else if (m.key == "remake_only") {
            if (auto problem = read_remake_only(m.value, map)) {
                return "map.json: " + *problem;
            }
        } else {
            return std::format("map.json: unknown member \"{}\" (allowed: name, description, scenario, remake_only)",
                               m.key);
        }
    }
    if (!have_name) {
        return std::string{"map.json: \"name\" is missing"};
    }
    return std::nullopt;
}

}  // namespace

std::optional<std::string> read_map_json(std::span<const std::uint8_t> bytes, ModMap& map) {
    return parse_map_json(bytes, map);
}

std::string ModMap::name_in(std::string_view lang) const {
    if (const auto it = name.find(std::string(lang)); it != name.end()) {
        return it->second;
    }
    return name.empty() ? folder : name.begin()->second;
}

ModMapScan find_mod_maps(const content::Vfs& vfs, const OriginalFiles* originals) {
    OA4_LOG_SCOPE("find_mod_maps", "layers={}", vfs.size());
    ModMapScan scan;
    for (const content::VfsFile& f : vfs.list("maps/")) {
        const std::string key = content::vfs_key(f.path);
        const std::size_t slash = key.find('/', 5);
        if (slash == std::string::npos || key.substr(slash + 1) != "MAP.JSON" || f.layer->id() == "base") {
            continue;
        }
        ModMap map;
        map.mod = f.layer->id();
        map.layer = f.layer->label();
        map.folder = f.path.substr(5, slash - 5);
        const std::string folder_key = key.substr(0, slash + 1);  // "MAPS/<F>/"
        const auto fail = [&](std::string reason) {
            OA4_LOG_WARN("mods", "{}: map maps/{} rejected: {}", map.layer, map.folder, reason);
            scan.rejected.push_back({.layer = map.layer, .folder = map.folder, .reason = std::move(reason)});
        };
        if (reserved_folder(content::vfs_key(map.folder))) {
            fail("folder names MAP01..MAP99 are reserved for the original maps; choose another name");
            continue;
        }
        std::optional<std::string> problem;
        for (const std::string& path : f.layer->files()) {
            const std::string pk = content::vfs_key(path);
            if (!pk.starts_with(folder_key) || pk.find('/', folder_key.size()) != std::string::npos) {
                continue;
            }
            std::vector<std::uint8_t> bytes;
            if (auto error = f.layer->read(path, bytes)) {
                problem = std::move(error);
                break;
            }
            const std::string name = pk.substr(folder_key.size());
            if (name == "MAP.JSON") {
                problem = parse_map_json(bytes, map);
                if (problem) {
                    break;
                }
                continue;
            }
            if (originals != nullptr) {
                if (const OriginalFiles::Match* hit = originals->find(bytes.size(), sha256_hex(bytes))) {
                    problem = std::format("{} is the original game's file {} ({}); a mod may only contain its own maps",
                                          name, hit->path, hit->edition);
                    break;
                }
            }
            map.files.emplace(name, std::move(bytes));
        }
        if (problem) {
            fail(std::move(*problem));
            continue;
        }
        OA4_LOG_INFO("mods", "{}: map maps/{} '{}' (scenario {}, {} files)", map.layer, map.folder,
                     formats::game_text_to_utf8(map.name_in("en")), map.scenario, map.files.size());
        scan.maps.push_back(std::move(map));
    }
    return scan;
}

}  // namespace oa4::mods
