#include "oa4/mods/rule_patch.hpp"

#include <format>

#include "oa4/core/log.hpp"
#include "oa4/mods/json_value.hpp"
#include "oa4/mods/package.hpp"

namespace oa4::mods {
namespace {

// RFC 6901: "~" -> "~0", "/" -> "~1".
std::string escape_pointer(std::string_view token) {
    std::string out;
    for (const char c : token) {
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

struct Assignment {
    const sim::RuleDef* def = nullptr;
    std::int64_t value = 0;
};

}  // namespace

constexpr std::size_t kMaxProblemsPerFile = 50;
constexpr std::size_t kMaxKeyInMessage = 128;

std::string RulePatchProblem::to_string() const {
    return std::format("mod {}: {}{}: {}", mod, file, pointer.empty() ? std::string() : " " + pointer, message);
}

std::string RuleConflict::to_string() const {
    return std::format("rule key {} is set by mod {} ({}) to {} and by mod {} ({}) to {}; the later one wins", key,
                       first_mod, first_file, first_value, second_mod, second_file, second_value);
}

void RulePatcher::reject(std::string_view mod, std::string_view file, std::string message) {
    RulePatchProblem p{
        .mod = std::string(mod), .file = std::string(file), .pointer = "", .message = std::move(message)};
    OA4_LOG_WARN("mods", "rule patch rejected: {}", p.to_string());
    report_.problems.push_back(std::move(p));
    report_.rejected_files.push_back(std::format("{}: {}", mod, file));
}

bool RulePatcher::apply_file(std::string_view mod, std::string_view file, std::string_view json_text) {
    std::vector<RulePatchProblem> problems;
    std::size_t suppressed = 0;  // problems beyond kMaxProblemsPerFile: counted, not listed (no log flood)
    const auto problem = [&](std::string pointer, std::string message) {
        if (problems.size() >= kMaxProblemsPerFile) {
            ++suppressed;
            return;
        }
        problems.push_back({.mod = std::string(mod),
                            .file = std::string(file),
                            .pointer = std::move(pointer),
                            .message = std::move(message)});
    };
    std::vector<Assignment> assignments;

    const JsonParseResult parsed = json_text.size() > kMaxDataFileBytes ? JsonParseResult{} : parse_json(json_text);
    if (json_text.size() > kMaxDataFileBytes) {
        problem("", std::format("{} bytes, more than the limit of {}", json_text.size(), kMaxDataFileBytes));
    } else if (!parsed.value) {
        problem("", std::format("not valid JSON ({})", parsed.error));
    } else if (!parsed.value->is_object()) {
        problem("", "must be a JSON object {\"set\": {...}}");
    } else {
        const JsonValue& root = *parsed.value;
        const JsonValue* set = root.find("set");
        for (const JsonMember& m : root.members) {
            if (m.key != "set") {
                problem("/" + log::untrusted(escape_pointer(m.key), kMaxKeyInMessage),
                        "is an unknown property (only \"set\" is allowed)");
            }
        }
        if (set == nullptr) {
            problem("", "has no \"set\" object");
        } else if (!set->is_object()) {
            problem("/set", "must be an object of rule key: integer");
        } else {
            for (const JsonMember& m : set->members) {
                // Keys are mod text: escaped and cut before they reach the log and the mod check report.
                const std::string pointer = "/set/" + log::untrusted(escape_pointer(m.key), kMaxKeyInMessage);
                const sim::RuleDef* def = sim::RuleSet::find(m.key);
                if (def == nullptr) {
                    problem(pointer, std::format("unknown rule key '{}' (value {})",
                                                 log::untrusted(m.key, kMaxKeyInMessage), json_excerpt(m.value)));
                    continue;
                }
                if (!m.value.is_integer()) {
                    problem(pointer, std::format("{} must be an integer, not {}", m.key, json_excerpt(m.value)));
                    continue;
                }
                const std::int64_t value = m.value.as_integer();
                if (value < def->min || value > def->max) {
                    problem(pointer, std::format("{} = {} is outside {}..{} ({})", m.key, value, def->min, def->max,
                                                 sim::to_string(def->type)));
                    continue;
                }
                if (def->source != sim::RuleSource::spec && !set_->exe_loaded()) {
                    problem(pointer, std::format("{} = {} cannot be applied: the key is a field of the game's EXE, "
                                                 "which is not loaded here",
                                                 m.key, value));
                    continue;
                }
                assignments.push_back({.def = def, .value = value});
            }
        }
    }

    if (suppressed != 0) {
        problems.push_back({.mod = std::string(mod),
                            .file = std::string(file),
                            .pointer = "",
                            .message = std::format("and {} more problems", suppressed)});
    }
    if (!problems.empty()) {
        for (const RulePatchProblem& p : problems) {
            OA4_LOG_WARN("mods", "rule patch rejected: {}", p.to_string());
            report_.problems.push_back(p);
        }
        report_.rejected_files.push_back(std::format("{}: {}", mod, file));
        return false;
    }

    for (const Assignment& a : assignments) {
        std::string error;
        if (!set_->set(a.def->key, a.value, &error)) {  // cannot happen after the checks above; kept as a guard
            OA4_LOG_ERROR("mods", "mod {}: {}: {} could not be set: {}", mod, file, a.def->key, error);
            continue;
        }
        const auto it = owners_.find(a.def->key);
        if (it != owners_.end() && it->second.value != a.value) {
            RuleConflict c{.key = a.def->key,
                           .first_mod = it->second.mod,
                           .first_file = it->second.file,
                           .first_value = it->second.value,
                           .second_mod = std::string(mod),
                           .second_file = std::string(file),
                           .second_value = a.value};
            OA4_LOG_WARN("mods", "rule patch conflict: {}", c.to_string());
            report_.conflicts.push_back(std::move(c));
        }
        owners_[a.def->key] = {.mod = std::string(mod), .file = std::string(file), .value = a.value};
        ++report_.keys_set;
    }
    ++report_.files_applied;
    OA4_LOG_INFO("mods", "rule patch applied: mod {} {} ({} keys)", mod, file, assignments.size());
    return true;
}

RulePatchReport apply_rule_patches(sim::RuleSet& set, std::span<const LoadedMod> load_order,
                                   const PackageLimits& limits) {
    RulePatcher patcher(set);
    for (const LoadedMod& loaded : load_order) {
        if (loaded.package == nullptr || !loaded.package->manifest) {
            continue;
        }
        const ModManifest& manifest = *loaded.package->manifest;
        const std::string label = std::format("{} {}", manifest.id, manifest.version.to_string());
        for (const std::string& path : manifest.contents.rules) {
            std::vector<std::uint8_t> bytes;
            if (const auto reason = read_package_file(*loaded.package, path, bytes, limits)) {
                patcher.reject(label, path, "cannot be read: " + *reason);
                continue;
            }
            patcher.apply_file(label, path,
                               std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
        }
    }
    return patcher.report();
}

}  // namespace oa4::mods
