#include "oa4/scripting/mod_info.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "oa4/core/log.hpp"

namespace oa4::scripting {

namespace {

SettingValue default_value(const mods::Setting& s) {
    switch (s.type) {
        case mods::Setting::Type::boolean:
            return s.default_bool;
        case mods::Setting::Type::integer:
            return s.default_int;
        case mods::Setting::Type::choice:
            return s.default_choice;
    }
    return false;
}

// Empty if `value` fits the setting, else why not.
std::string check_value(const mods::Setting& s, const SettingValue& value) {
    switch (s.type) {
        case mods::Setting::Type::boolean:
            return std::holds_alternative<bool>(value) ? std::string{} : "not a boolean";
        case mods::Setting::Type::integer: {
            const auto* v = std::get_if<std::int64_t>(&value);
            if (v == nullptr) {
                return "not an integer";
            }
            if ((s.min && *v < *s.min) || (s.max && *v > *s.max)) {
                return std::format("{} outside [{}, {}]", *v, s.min.value_or(INT64_MIN), s.max.value_or(INT64_MAX));
            }
            return {};
        }
        case mods::Setting::Type::choice: {
            const auto* v = std::get_if<std::string>(&value);
            if (v == nullptr) {
                return "not a string";
            }
            return std::ranges::find(s.choices, *v) == s.choices.end() ? std::format("'{}' is not a choice", *v)
                                                                       : std::string{};
        }
    }
    return "unknown type";
}

}  // namespace

ModInfo make_mod_info(const mods::ModManifest& manifest, ScriptSource source, TextLookup text,
                      const std::vector<std::pair<std::string, SettingValue>>& overrides) {
    ModInfo info{.id = manifest.id,
                 .version = manifest.version.to_string(),
                 .api = manifest.api,
                 .settings = {},
                 .text = std::move(text),
                 .source = std::move(source)};
    for (const mods::Setting& s : manifest.settings) {
        SettingValue value = default_value(s);
        for (const auto& [id, v] : overrides) {
            if (id != s.id) {
                continue;
            }
            if (std::string why = check_value(s, v); why.empty()) {
                value = v;
            } else {
                OA4_LOG_WARN("mods", "mod '{}' setting '{}': {}; the default is used", manifest.id, s.id, why);
            }
        }
        info.settings.emplace_back(s.id, std::move(value));
    }
    return info;
}

std::uint64_t ModRng::seed_for(std::uint64_t game_seed, std::string_view mod_id) noexcept {
    std::uint64_t h = 0xCBF29CE484222325ULL;  // FNV-1a 64 of the mod id
    for (const char c : mod_id) {
        h = (h ^ static_cast<unsigned char>(c)) * 0x100000001B3ULL;
    }
    ModRng mix(game_seed ^ h);
    return mix.next();
}

std::uint64_t ModRng::next() noexcept {
    state_ += 0x9E3779B97F4A7C15ULL;
    std::uint64_t z = state_;
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31U);
}

std::int64_t ModRng::range(std::int64_t lo, std::int64_t hi) noexcept {
    const std::uint64_t span = static_cast<std::uint64_t>(hi) - static_cast<std::uint64_t>(lo) + 1U;
    if (span == 0) {  // the full 64-bit range
        return static_cast<std::int64_t>(next());
    }
    const std::uint64_t limit = UINT64_MAX - (UINT64_MAX % span);  // reject the biased tail
    std::uint64_t r = next();
    while (r >= limit) {
        r = next();
    }
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(lo) + (r % span));
}

std::string format_text(std::string_view text, const std::vector<std::string>& args) {
    std::string out;
    out.reserve(std::min(text.size(), kMaxTextBytes));
    for (std::size_t i = 0; i < text.size() && out.size() < kMaxTextBytes; ++i) {
        if (text[i] == '%' && i + 1 < text.size() && text[i + 1] >= '1' && text[i + 1] <= '9') {
            const auto k = static_cast<std::size_t>(text[i + 1] - '1');
            if (k < args.size()) {
                out.append(args[k], 0, kMaxTextBytes - out.size());
            }
            ++i;
        } else if (text[i] == '%' && i + 1 < text.size() && text[i + 1] == '%') {
            out += '%';
            ++i;
        } else {
            out += text[i];
        }
    }
    if (out.size() > kMaxTextBytes) {
        out.resize(kMaxTextBytes);
    }
    return out;
}

}  // namespace oa4::scripting
