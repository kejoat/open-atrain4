#include "oa4/mapgen/params.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <exception>
#include <format>
#include <utility>

namespace oa4::mapgen {

namespace {

constexpr std::size_t kMaxName = 16;

template <class E, std::size_t N>
std::string_view enum_name(const std::array<std::string_view, N>& names, E v) noexcept {
    const auto i = static_cast<std::size_t>(v);
    return i < N ? names[i] : std::string_view{"?"};
}

constexpr std::array<std::string_view, 5> kRegions{"island", "coast", "inland", "archipelago", "river_valley"};
constexpr std::array<std::string_view, 4> kHills{"flat", "gentle", "medium", "steep"};
constexpr std::array<std::string_view, 3> kTownSizes{"small", "mixed", "large"};
constexpr std::array<std::string_view, 3> kCitySizes{"small", "medium", "large"};
constexpr std::array<std::string_view, 3> kDifficulties{"easy", "normal", "hard"};

template <class E, std::size_t N>
bool parse_enum(const std::array<std::string_view, N>& names, std::string_view text, E& out) {
    for (std::size_t i = 0; i < N; ++i) {
        if (names[i] == text) {
            out = static_cast<E>(i);
            return true;
        }
    }
    return false;
}

template <std::size_t N>
std::string allowed(const std::array<std::string_view, N>& names) {
    std::string s;
    for (const auto n : names) {
        s += s.empty() ? "" : ", ";
        s += n;
    }
    return s;
}

void check_range(std::vector<std::string>& errors, std::string_view field, unsigned v, unsigned lo, unsigned hi) {
    if (v < lo || v > hi) {
        errors.push_back(std::format("{}: {} is outside {}..{}", field, v, lo, hi));
    }
}

}  // namespace

std::string_view to_string(Region v) noexcept {
    return enum_name(kRegions, v);
}
std::string_view to_string(Hills v) noexcept {
    return enum_name(kHills, v);
}
std::string_view to_string(TownSize v) noexcept {
    return enum_name(kTownSizes, v);
}
std::string_view to_string(CitySize v) noexcept {
    return enum_name(kCitySizes, v);
}
std::string_view to_string(Difficulty v) noexcept {
    return enum_name(kDifficulties, v);
}

std::vector<std::string> validate(const Params& p) {
    std::vector<std::string> errors;
    if (p.version != kGeneratorVersion) {
        errors.push_back(std::format("version: {} was made by another generator version, this release has {}",
                                     p.version, kGeneratorVersion));
    }
    check_range(errors, "extent", p.extent, 50, 100);
    check_range(errors, "water_share", p.water_share, 0, 70);
    check_range(errors, "rivers", p.rivers, 0, 6);
    check_range(errors, "forest_share", p.forest_share, 0, 40);
    check_range(errors, "towns", p.towns, 2, 16);
    check_range(errors, "slot", p.slot, 1, 10);
    if (p.name.size() > kMaxName) {
        errors.push_back(std::format("name: {} characters, at most {}", p.name.size(), kMaxName));
    }
    for (const char c : p.name) {
        if (c < 0x20 || c > 0x7E) {
            errors.emplace_back("name: only printable ASCII characters are allowed");
            break;
        }
    }
    return errors;
}

std::string effective_name(const Params& p) {
    if (!p.name.empty()) {
        return p.name;
    }
    std::string n = p.seed ? std::format("RANDOM {}", *p.seed) : std::string{"RANDOM"};
    n.resize(std::min(n.size(), kMaxName));
    return n;
}

save::Json to_json(const Params& p) {
    save::Json j = save::Json::object();
    const auto num = [](unsigned v) { return save::Json::number(static_cast<std::int64_t>(v)); };
    j.set("version", num(p.version));
    if (p.seed) {
        j.set("seed", save::Json::string(std::to_string(*p.seed)));
    }
    j.set("region", save::Json::string(std::string(to_string(p.region))));
    j.set("extent", num(p.extent));
    j.set("water_share", num(p.water_share));
    j.set("hills", save::Json::string(std::string(to_string(p.hills))));
    j.set("rivers", num(p.rivers));
    j.set("forest_share", num(p.forest_share));
    j.set("towns", num(p.towns));
    j.set("town_size", save::Json::string(std::string(to_string(p.town_size))));
    j.set("city_size", save::Json::string(std::string(to_string(p.city_size))));
    j.set("opt_towns", save::Json::boolean(p.opt_towns));
    j.set("opt_vegetation", save::Json::boolean(p.opt_vegetation));
    j.set("opt_network", save::Json::boolean(p.opt_network));
    j.set("difficulty", save::Json::string(std::string(to_string(p.difficulty))));
    j.set("slot", num(p.slot));
    j.set("name", save::Json::string(p.name));
    return j;
}

ParseResult from_json(const save::Json& j) {
    ParseResult r;
    if (!j.is_object()) {
        r.errors.emplace_back("parameters: expected a JSON object");
        return r;
    }
    Params& p = r.params;
    const auto& keys = j.keys();
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const std::string& key = keys[i];
        const save::Json& v = j.items()[i];
        const auto bad_type = [&](std::string_view expected) {
            r.errors.push_back(std::format("{}: expected {}", key, expected));
        };
        const auto uint_field = [&](unsigned& out) {
            if (v.kind() != save::Json::Kind::number || v.as_int(-1) < 0 || v.as_int(-1) > 0xFFFFFF) {
                bad_type("a non-negative integer");
                return;
            }
            out = static_cast<unsigned>(v.as_int(0));
        };
        const auto bool_field = [&](bool& out) {
            if (v.kind() != save::Json::Kind::boolean) {
                bad_type("true or false");
                return;
            }
            out = v.as_bool(false);
        };
        const auto enum_field = [&](const auto& names, auto& out) {
            if (v.kind() != save::Json::Kind::string || !parse_enum(names, v.as_string(), out)) {
                r.errors.push_back(std::format("{}: expected one of {}", key, allowed(names)));
            }
        };
        if (key == "version") {
            uint_field(p.version);
        } else if (key == "seed") {
            // A decimal string (written by to_json) or a JSON integer.
            std::uint64_t value = 0;
            const std::string text = v.kind() == save::Json::Kind::string || v.kind() == save::Json::Kind::number
                                         ? v.as_string()
                                         : std::string{};
            const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (text.empty() || ec != std::errc{} || ptr != text.data() + text.size()) {
                bad_type("an unsigned 64-bit integer");
            } else {
                p.seed = value;
            }
        } else if (key == "region") {
            enum_field(kRegions, p.region);
        } else if (key == "extent") {
            uint_field(p.extent);
        } else if (key == "water_share") {
            uint_field(p.water_share);
        } else if (key == "hills") {
            enum_field(kHills, p.hills);
        } else if (key == "rivers") {
            uint_field(p.rivers);
        } else if (key == "forest_share") {
            uint_field(p.forest_share);
        } else if (key == "towns") {
            uint_field(p.towns);
        } else if (key == "town_size") {
            enum_field(kTownSizes, p.town_size);
        } else if (key == "city_size") {
            enum_field(kCitySizes, p.city_size);
        } else if (key == "opt_towns") {
            bool_field(p.opt_towns);
        } else if (key == "opt_vegetation") {
            bool_field(p.opt_vegetation);
        } else if (key == "opt_network") {
            bool_field(p.opt_network);
        } else if (key == "difficulty") {
            enum_field(kDifficulties, p.difficulty);
        } else if (key == "slot") {
            uint_field(p.slot);
        } else if (key == "name") {
            if (v.kind() != save::Json::Kind::string) {
                bad_type("a string");
            } else {
                p.name = v.as_string();
            }
        } else {
            r.errors.push_back(std::format("{}: unknown parameter", key));
        }
    }
    for (std::string& e : validate(p)) {
        r.errors.push_back(std::move(e));
    }
    return r;
}

ParseResult from_json_text(std::string_view text) {
    try {
        return from_json(save::Json::parse(text));
    } catch (const std::exception& e) {
        ParseResult r;
        r.errors.push_back(std::format("parameters: invalid JSON: {}", e.what()));
        return r;
    }
}

}  // namespace oa4::mapgen
