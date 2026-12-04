#include "oa4/save/sidecar.hpp"

#include <algorithm>
#include <array>

#include "oa4/formats/error.hpp"

namespace oa4::save {

namespace {
constexpr std::array<std::string_view, 6> kKnownKeys{"format", "version", "release", "vanilla", "options", "mods"};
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
    for (std::size_t i = 0; i < unknown.keys().size(); ++i) {
        root.set(unknown.keys()[i], unknown.items()[i]);
    }
    return root.dump();
}

}  // namespace oa4::save
