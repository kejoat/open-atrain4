#include "oa4/mods/display_preset.hpp"

#include <algorithm>
#include <cctype>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/mods/json_value.hpp"

namespace oa4::mods {
namespace {

constexpr std::size_t kMaxProblems = 20;
constexpr std::size_t kMaxNameBytes = 64;

std::string pointer_of(std::string_view key) {
    std::string out = "/";
    for (const char c : key) {
        out += c == '~' ? "~0" : (c == '/' ? "~1" : std::string(1, c));
    }
    return out;
}

bool read_percent(const JsonValue& v, std::optional<int>& out, std::string& why) {
    if (!v.is_integer()) {
        why = std::format("must be a whole number 0..100, got {}", json_excerpt(v));
        return false;
    }
    const std::int64_t n = v.as_integer();
    if (n < 0 || n > 100) {
        why = std::format("{} is outside 0..100", n);
        return false;
    }
    out = static_cast<int>(n);
    return true;
}

}  // namespace

bool is_valid_preset_id(std::string_view id) noexcept {
    if (id.empty() || id.size() > 32) {
        return false;
    }
    const auto alnum = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
    return alnum(id.front()) && std::ranges::all_of(id, [&](char c) { return alnum(c) || c == '_' || c == '-'; });
}

bool looks_like_preset_ref(std::string_view text) noexcept {
    return text.find(':') != std::string_view::npos;
}

std::optional<PresetRef> parse_preset_ref(std::string_view text) {
    const std::size_t colon = text.find(':');
    if (colon == std::string_view::npos) {
        return std::nullopt;
    }
    PresetRef ref{.mod = std::string(text.substr(0, colon)), .preset = std::string(text.substr(colon + 1))};
    if (!is_valid_mod_id(ref.mod) || !is_valid_preset_id(ref.preset)) {
        return std::nullopt;
    }
    return ref;
}

DisplayPresetResult parse_display_preset(std::string_view id, std::string_view json_text,
                                         std::span<const std::string_view> known_effects) {
    DisplayPresetResult r;
    const auto problem = [&](std::string pointer, std::string message) {
        if (r.problems.size() < kMaxProblems) {
            r.problems.push_back({.pointer = std::move(pointer), .message = std::move(message)});
        }
    };
    if (!is_valid_preset_id(id)) {
        problem("", std::format("'{}' is not a preset id (1..32 characters a-z, 0-9, _ and -)",
                                log::untrusted(std::string(id))));
        return r;
    }
    if (json_text.size() > kMaxDataFileBytes) {
        problem("", std::format("{} bytes, more than the limit of {}", json_text.size(), kMaxDataFileBytes));
        return r;
    }
    const JsonParseResult parsed = parse_json(json_text);
    if (!parsed.value) {
        problem("", std::format("not valid JSON ({})", parsed.error));
        return r;
    }
    if (!parsed.value->is_object()) {
        problem("", "must be a JSON object {\"effect\": \"...\", ...}");
        return r;
    }
    DisplayPreset p;
    p.id = std::string(id);
    bool has_effect = false;
    for (const JsonMember& m : parsed.value->members) {
        const std::string ptr = pointer_of(log::untrusted(m.key, 64));
        std::string why;
        if (m.key == "effect") {
            if (!m.value.is_string()) {
                problem(ptr, "must be a string (the name of a built-in effect)");
            } else if (std::ranges::find(known_effects, std::string_view(m.value.string)) == known_effects.end()) {
                std::string list;
                for (const std::string_view n : known_effects) {
                    list += (list.empty() ? "" : ", ");
                    list += n;
                }
                problem(ptr, std::format("unknown effect '{}' (known: {})", log::untrusted(m.value.string, 64), list));
            } else {
                p.effect = m.value.string;
                has_effect = true;
            }
        } else if (m.key == "name") {
            if (!m.value.is_object()) {
                problem(ptr, "must be an object with \"de\" and/or \"en\"");
                continue;
            }
            for (const JsonMember& t : m.value.members) {
                if (t.key != "de" && t.key != "en") {
                    problem(ptr + "/" + log::untrusted(t.key, 16), "unknown language (allowed: de, en)");
                } else if (!t.value.is_string() || t.value.string.empty() || t.value.string.size() > kMaxNameBytes) {
                    problem(ptr + "/" + t.key, std::format("must be a text of 1..{} bytes", kMaxNameBytes));
                } else {
                    p.name.texts.emplace_back(t.key, t.value.string);
                }
            }
        } else if (m.key == "strength") {
            if (!read_percent(m.value, p.strength, why)) {
                problem(ptr, why);
            }
        } else if (m.key == "scanlines") {
            if (!read_percent(m.value, p.scanlines, why)) {
                problem(ptr, why);
            }
        } else if (m.key == "mask") {
            if (!read_percent(m.value, p.mask, why)) {
                problem(ptr, why);
            }
        } else if (m.key == "curvature") {
            if (!read_percent(m.value, p.curvature, why)) {
                problem(ptr, why);
            }
        } else if (m.key == "vignette") {
            if (!read_percent(m.value, p.vignette, why)) {
                problem(ptr, why);
            }
        } else {
            problem(ptr,
                    "is an unknown property (allowed: effect, name, strength, scanlines, mask, curvature, vignette)");
        }
    }
    if (!has_effect && r.problems.empty()) {
        problem("", "has no \"effect\" (the name of a built-in effect)");
    }
    if (r.problems.empty()) {
        r.preset = std::move(p);
    }
    return r;
}

std::vector<std::string> list_display_presets(const Package& package) {
    std::vector<std::string> ids;
    for (const PackageFile& f : package.files) {
        if (f.path.starts_with(kDisplayPresetDir) && f.path.ends_with(".json")) {
            const std::string_view rest = std::string_view(f.path).substr(kDisplayPresetDir.size());
            const std::string_view id = rest.substr(0, rest.size() - 5);
            if (is_valid_preset_id(id)) {
                ids.emplace_back(id);
            }
        }
    }
    std::ranges::sort(ids);
    return ids;
}

namespace {
std::string describe(const std::vector<DisplayPresetProblem>& problems) {
    std::string out;
    for (const DisplayPresetProblem& p : problems) {
        out += (out.empty() ? "" : "; ");
        out += p.pointer.empty() ? p.message : p.pointer + " " + p.message;
    }
    return out;
}
}  // namespace

std::vector<PackageError> check_display_presets(const Package& package, std::span<const std::string_view> known_effects,
                                                const PackageLimits& limits) {
    std::vector<PackageError> out;
    for (const PackageFile& f : package.files) {
        if (!f.path.starts_with(kDisplayPresetDir)) {
            continue;
        }
        const std::string_view rest = std::string_view(f.path).substr(kDisplayPresetDir.size());
        if (!rest.ends_with(".json") || !is_valid_preset_id(rest.substr(0, rest.size() - 5))) {
            out.push_back({.file = f.path,
                           .message = "not a preset file (expected assets/display/presets/<id>.json, id = 1..32 "
                                      "characters a-z, 0-9, _ and -)"});
            continue;
        }
        std::vector<std::uint8_t> bytes;
        if (const auto error = read_package_file(package, f.path, bytes, limits)) {
            out.push_back({.file = f.path, .message = *error});
            continue;
        }
        const DisplayPresetResult r = parse_display_preset(
            rest.substr(0, rest.size() - 5),
            std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), known_effects);
        for (const DisplayPresetProblem& p : r.problems) {
            out.push_back({.file = p.pointer.empty() ? f.path : f.path + " " + p.pointer, .message = p.message});
        }
    }
    return out;
}

LoadedDisplayPreset load_display_preset(const Package& package, std::string_view id,
                                        std::span<const std::string_view> known_effects, const PackageLimits& limits) {
    LoadedDisplayPreset out;
    const std::string path = std::string(kDisplayPresetDir) + std::string(id) + ".json";
    if (!is_valid_preset_id(id) || package.find(path) == nullptr) {
        std::string have;
        for (const std::string& i : list_display_presets(package)) {
            have += (have.empty() ? "" : ", ");
            have += i;
        }
        out.error = std::format("mod has no display preset '{}' ({})", log::untrusted(std::string(id), 40),
                                have.empty() ? "it ships none" : "it ships: " + have);
        return out;
    }
    std::vector<std::uint8_t> bytes;
    if (const auto error = read_package_file(package, path, bytes, limits)) {
        out.error = *error;
        return out;
    }
    DisplayPresetResult r = parse_display_preset(
        id, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), known_effects);
    if (!r.preset) {
        out.error = std::format("{}: {}", path, describe(r.problems));
        return out;
    }
    out.preset = std::move(r.preset);
    return out;
}

}  // namespace oa4::mods
