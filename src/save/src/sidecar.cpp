#include "oa4/save/sidecar.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::save {

namespace {
constexpr std::array<std::string_view, 7> kKnownKeys{"format",  "version", "release",   "vanilla",
                                                     "options", "mods",    "rules_hash"};
}

Sidecar Sidecar::from_json_text(std::string_view text) {
    const Json root = Json::parse(text);
    if (!root.is_object()) {
        throw formats::FormatError("OPENA4.JSON: the top level must be an object");
    }
    Sidecar s;
    if (const Json* v = root.find("version")) {
        s.version = static_cast<std::uint32_t>(std::max<std::int64_t>(0, v->as_int(kSidecarVersion)));
    }
    if (const Json* v = root.find("release")) {
        s.release = v->as_string();
    }
    if (const Json* v = root.find("vanilla")) {
        s.vanilla = v->as_bool(true);
    }
    if (const Json* v = root.find("options"); v != nullptr && v->is_object()) {
        s.options = *v;
    }
    if (const Json* v = root.find("mods"); v != nullptr && v->is_array()) {
        s.mods = *v;
    }
    if (const Json* v = root.find("rules_hash"); v != nullptr && v->kind() == Json::Kind::string) {
        s.rules_hash = v->as_string();
    }
    for (std::size_t i = 0; i < root.keys().size(); ++i) {
        const std::string& key = root.keys()[i];
        if (std::ranges::find(kKnownKeys, key) == kKnownKeys.end()) {
            s.unknown.set(key, root.items()[i]);
        }
    }
    return s;
}

std::string Sidecar::to_json_text() const {
    Json root = Json::object();
    root.set("format", Json::string("openA4-save"));
    root.set("version", Json::number(version));
    root.set("release", Json::string(release));
    root.set("vanilla", Json::boolean(vanilla));
    root.set("options", options);
    root.set("mods", mods);
    if (!rules_hash.empty()) {
        root.set("rules_hash", Json::string(rules_hash));
    }
    for (std::size_t i = 0; i < unknown.keys().size(); ++i) {
        root.set(unknown.keys()[i], unknown.items()[i]);
    }
    return root.dump();
}

Json options_to_json(const sim::RuleOptions& options) {
    Json out = Json::object();
    for (const std::string& entry : sim::active_options(options)) {
        const auto eq = entry.find('=');
        if (eq == std::string::npos) {
            out.set(entry, Json::boolean(true));
        } else {
            const sim::OptionInfo* info = sim::find_option(std::string_view(entry).substr(0, eq));
            out.set(entry.substr(0, eq), Json::number(info != nullptr ? sim::option_number(options, *info) : 0));
        }
    }
    return out;
}

sim::RuleOptions options_from_json(const Json& json, std::vector<std::string>* problems) {
    sim::RuleOptions options;
    const auto problem = [problems](std::string text) {
        OA4_LOG_WARN("save", "OPENA4.JSON options: {}", text);
        if (problems != nullptr) {
            problems->push_back(std::move(text));
        }
    };
    if (!json.is_object()) {
        if (json.kind() != Json::Kind::null) {
            problem("\"options\" is not an object; no rule options are used");
        }
        return options;
    }
    for (std::size_t i = 0; i < json.keys().size(); ++i) {
        std::string id = json.keys()[i];
        const Json& value = json.items()[i];
        if (id == "bank_always_open" || id == "no_tax") {
            id = "tweak." + id;  // version-1 names
        }
        const sim::OptionInfo* info = sim::find_option(id);
        if (info == nullptr) {
            problem(std::format("unknown rule option '{}' (written by a newer release?) is ignored", id));
            continue;
        }
        std::string error;
        if (info->is_switch()) {
            if (value.kind() != Json::Kind::boolean) {
                problem(std::format("rule option '{}' must be true or false; ignored", id));
            } else if (!sim::set_option(options, id, value.as_bool(), &error)) {
                problem(error);
            }
        } else if (value.kind() != Json::Kind::number) {
            problem(std::format("rule option '{}' must be a number; ignored", id));
        } else if (!sim::set_option_number(options, id, value.as_int(info->min - 1LL), &error)) {
            problem(error);
        }
    }
    return options;
}

}  // namespace oa4::save
