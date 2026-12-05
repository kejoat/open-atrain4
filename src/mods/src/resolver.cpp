#include "oa4/mods/resolver.hpp"

#include <algorithm>
#include <format>
#include <map>
#include <set>
#include <utility>

#include "oa4/core/log.hpp"

namespace oa4::mods {
namespace {

std::string join(const std::vector<std::string>& items, std::string_view separator) {
    std::string out;
    for (const auto& item : items) {
        if (!out.empty()) {
            out += separator;
        }
        out += item;
    }
    return out;
}

class Resolver {
public:
    Resolver(std::span<const Package* const> available, const ResolveRequest& request) : request_(request) {
        for (const Package* p : available) {
            if (p != nullptr && p->manifest) {
                installed_.emplace(p->manifest->id, p);
            }
        }
        if (request.enabled) {
            for (const auto& id : *request.enabled) {
                if (!position_.contains(id)) {
                    position_.emplace(id, position_.size());
                }
            }
        } else {
            for (const auto& [id, p] : installed_) {
                position_.emplace(id, position_.size());
            }
        }
    }

    Resolution run() {
        for (const auto& [id, p] : installed_) {
            if (!position_.contains(id)) {
                exclude(id, ExclusionReason::disabled, "installed, but not enabled");
            }
        }
        for (const auto& [id, pos] : position_) {
            if (!installed_.contains(id)) {
                exclude(id, ExclusionReason::not_installed,
                        "enabled, but no usable package with this id is in the mods folder");
            } else {
                remaining_.insert(id);
            }
        }
        check_compatibility();
        check_dependencies();
        check_conflicts();
        check_dependencies();
        sort();

        Resolution result;
        for (const auto& id : order_) {
            LoadedMod loaded{.package = installed_.at(id), .id = id, .missing_optional = {}};
            for (const auto& dep : manifest(id).dependencies) {
                if (dep.optional && !remaining_.contains(dep.id)) {
                    loaded.missing_optional.push_back(dep.id);
                    OA4_LOG_INFO("mods", "mod {}: optional dependency '{}' is not loaded", label(id), dep.id);
                }
            }
            result.load_order.push_back(std::move(loaded));
        }
        for (auto& [id, ex] : excluded_) {
            result.excluded.push_back(std::move(ex));
        }
        OA4_LOG_INFO("mods", "mod load order: [{}]; {} excluded", join(order_, ", "), result.excluded.size());
        return result;
    }

private:
    const ModManifest& manifest(const std::string& id) const { return *installed_.at(id)->manifest; }

    std::string label(const std::string& id) const {
        const auto it = installed_.find(id);
        return it != installed_.end() ? it->second->label() : std::format("'{}'", id);
    }

    void exclude(const std::string& id, ExclusionReason reason, std::string detail) {
        ExcludedMod ex{.id = id, .version = {}, .file = {}, .reason = reason, .detail = std::move(detail)};
        if (const auto it = installed_.find(id); it != installed_.end()) {
            ex.version = it->second->manifest->version.to_string();
            ex.file = it->second->location;
        }
        if (reason == ExclusionReason::disabled) {
            OA4_LOG_DEBUG("mods", "mod {} not loaded: {}", label(id), ex.to_string());
        } else {
            OA4_LOG_WARN("mods", "mod {} not loaded: {}", label(id), ex.to_string());
        }
        remaining_.erase(id);
        excluded_.insert_or_assign(id, std::move(ex));
    }

    void check_compatibility() {
        for (const auto& id : std::vector(remaining_.begin(), remaining_.end())) {
            const ModManifest& m = manifest(id);
            if (!m.game.contains(request_.game_version)) {
                exclude(id, ExclusionReason::incompatible_game,
                        std::format("needs OpenA4 {}, this is {}", m.game.text(), request_.game_version.to_string()));
            } else if (m.api && (m.api->major != request_.api.major || m.api->revision > request_.api.revision)) {
                exclude(id, ExclusionReason::incompatible_api,
                        std::format("needs Lua API {}.{}, this OpenA4 provides {}.{}", m.api->major, m.api->revision,
                                    request_.api.major, request_.api.revision));
            } else if (!request_.edition.empty() && std::ranges::find(m.editions, "any") == m.editions.end() &&
                       std::ranges::find(m.editions, request_.edition) == m.editions.end()) {
                exclude(id, ExclusionReason::wrong_edition,
                        std::format("made for edition(s) {}, the installed edition is {}", join(m.editions, ", "),
                                    request_.edition));
            }
        }
    }

    // Returns the reason why `dep` keeps `id` from loading, or nothing.
    std::optional<std::pair<ExclusionReason, std::string>> dependency_problem(const Dependency& dep) const {
        const auto it = installed_.find(dep.id);
        const std::string needs = std::format("needs '{}' {}", dep.id, dep.range.text());
        if (it != installed_.end() && !dep.range.contains(it->second->manifest->version)) {
            if (dep.optional && !remaining_.contains(dep.id)) {
                return std::nullopt;  // optional and not loaded anyway
            }
            return std::pair{ExclusionReason::dependency_version,
                             std::format("{}{}, but {} is installed", needs, dep.optional ? " (optional)" : "",
                                         it->second->manifest->version.to_string())};
        }
        if (remaining_.contains(dep.id) || dep.optional) {
            return std::nullopt;
        }
        if (it == installed_.end()) {
            return std::pair{ExclusionReason::missing_dependency, std::format("{}, which is not installed", needs)};
        }
        const ExcludedMod& other = excluded_.at(dep.id);
        if (other.reason == ExclusionReason::disabled) {
            return std::pair{ExclusionReason::dependency_disabled,
                             std::format("{}, which is installed but not enabled", needs)};
        }
        return std::pair{ExclusionReason::dependency_excluded,
                         std::format("{}, which is not loaded ({})", needs, other.to_string())};
    }

    void check_dependencies() {
        for (bool changed = true; changed;) {
            changed = false;
            for (const auto& id : std::vector(remaining_.begin(), remaining_.end())) {
                for (const auto& dep : manifest(id).dependencies) {
                    if (auto problem = dependency_problem(dep)) {
                        exclude(id, problem->first, std::move(problem->second));
                        changed = true;
                        break;
                    }
                }
            }
        }
    }

    void check_conflicts() {
        std::vector<std::pair<std::string, std::string>> found;  // all found on the same set, then applied
        for (const auto& id : remaining_) {
            for (const auto& c : manifest(id).conflicts) {
                if (remaining_.contains(c.id) && c.range.contains(manifest(c.id).version)) {
                    found.emplace_back(id, std::format("declares a conflict with '{}' {} (conflict range {})", c.id,
                                                       manifest(c.id).version.to_string(), c.range.text()));
                    break;
                }
            }
        }
        for (auto& [id, detail] : found) {
            exclude(id, ExclusionReason::conflict, std::move(detail));
        }
    }

    // Edges "a before b" among the remaining mods.
    std::map<std::string, std::set<std::string>> edges() const {
        std::map<std::string, std::set<std::string>> out;
        for (const auto& id : remaining_) {
            out[id];
            const ModManifest& m = manifest(id);
            for (const auto& dep : m.dependencies) {
                if (remaining_.contains(dep.id)) {
                    out[dep.id].insert(id);
                }
            }
            for (const auto& a : m.load_after) {
                if (remaining_.contains(a)) {
                    out[a].insert(id);
                }
            }
            for (const auto& b : m.load_before) {
                if (remaining_.contains(b)) {
                    out[id].insert(b);
                }
            }
        }
        return out;
    }

    void sort() {
        for (;;) {
            const auto graph = edges();
            std::map<std::string, std::size_t> indegree;
            for (const auto& [from, tos] : graph) {
                indegree.try_emplace(from, 0);
                for (const auto& to : tos) {
                    ++indegree[to];
                }
            }
            // Ready set ordered by (player position, id).
            using Key = std::pair<std::size_t, std::string>;
            std::set<Key> ready;
            for (const auto& [id, n] : indegree) {
                if (n == 0) {
                    ready.emplace(position_.at(id), id);
                }
            }
            order_.clear();
            while (!ready.empty()) {
                const std::string id = ready.begin()->second;
                ready.erase(ready.begin());
                order_.push_back(id);
                for (const auto& to : graph.at(id)) {
                    if (--indegree[to] == 0) {
                        ready.emplace(position_.at(to), to);
                    }
                }
            }
            if (order_.size() == remaining_.size()) {
                return;
            }
            exclude_cycles(graph, indegree);
            check_dependencies();
        }
    }

    // Excludes every mod on a cycle among the mods the sort could not place.
    void exclude_cycles(const std::map<std::string, std::set<std::string>>& graph,
                        const std::map<std::string, std::size_t>& indegree) {
        std::set<std::string> stuck;
        for (const auto& [id, n] : indegree) {
            if (n > 0) {
                stuck.insert(id);
            }
        }
        // A stuck mod is on a cycle when it can reach itself through stuck mods.
        std::vector<std::pair<std::string, std::vector<std::string>>> cycles;
        for (const auto& start : stuck) {
            if (auto path = find_path(graph, stuck, start, start)) {
                cycles.emplace_back(start, std::move(*path));
            }
        }
        if (cycles.empty()) {
            // Cannot happen (a stalled sort always has a cycle); excluding the stuck mods guarantees progress.
            for (const auto& id : stuck) {
                cycles.emplace_back(id, std::vector<std::string>{id, "?"});
            }
        }
        for (auto& [id, path] : cycles) {
            exclude(id, ExclusionReason::cycle,
                    std::format("load-order cycle {} (each must load before the next: dependencies, load_after, "
                                "load_before)",
                                join(path, " -> ")));
        }
    }

    // Shortest path from `from` to `to` (at least one edge) through `allowed`, as the list of ids; BFS in id order.
    static std::optional<std::vector<std::string>> find_path(const std::map<std::string, std::set<std::string>>& graph,
                                                             const std::set<std::string>& allowed,
                                                             const std::string& from, const std::string& to) {
        std::map<std::string, std::string> parent;
        std::vector<std::string> queue{from};
        for (std::size_t i = 0; i < queue.size(); ++i) {
            const std::string current = queue[i];
            for (const auto& next : graph.at(current)) {
                if (!allowed.contains(next)) {
                    continue;
                }
                if (next == to) {
                    std::vector<std::string> path{to};
                    for (std::string at = current; at != from; at = parent.at(at)) {
                        path.push_back(at);
                    }
                    path.push_back(from);
                    std::ranges::reverse(path);
                    return path;
                }
                if (next != from && parent.emplace(next, current).second) {
                    queue.push_back(next);
                }
            }
        }
        return std::nullopt;
    }

    const ResolveRequest& request_;
    std::map<std::string, const Package*, std::less<>> installed_;
    std::map<std::string, std::size_t, std::less<>> position_;
    std::set<std::string, std::less<>> remaining_;
    std::map<std::string, ExcludedMod, std::less<>> excluded_;
    std::vector<std::string> order_;
};

}  // namespace

std::string_view to_string(ExclusionReason reason) noexcept {
    switch (reason) {
        case ExclusionReason::disabled:
            return "disabled";
        case ExclusionReason::not_installed:
            return "not installed";
        case ExclusionReason::incompatible_game:
            return "incompatible game version";
        case ExclusionReason::incompatible_api:
            return "incompatible Lua API";
        case ExclusionReason::wrong_edition:
            return "wrong edition";
        case ExclusionReason::missing_dependency:
            return "missing dependency";
        case ExclusionReason::dependency_disabled:
            return "dependency disabled";
        case ExclusionReason::dependency_version:
            return "dependency version";
        case ExclusionReason::dependency_excluded:
            return "dependency not loaded";
        case ExclusionReason::conflict:
            return "conflict";
        case ExclusionReason::cycle:
            return "cycle";
    }
    return "?";
}

std::string ExcludedMod::to_string() const {
    return std::format("{}: {}", mods::to_string(reason), detail);
}

const ExcludedMod* Resolution::find_excluded(std::string_view id) const noexcept {
    const auto it = std::ranges::find(excluded, id, &ExcludedMod::id);
    return it != excluded.end() ? &*it : nullptr;
}

std::vector<std::string> Resolution::load_order_ids() const {
    std::vector<std::string> ids;
    ids.reserve(load_order.size());
    for (const auto& m : load_order) {
        ids.push_back(m.id);
    }
    return ids;
}

Resolution resolve(std::span<const Package* const> available, const ResolveRequest& request) {
    OA4_LOG_SCOPE("resolve_mods", "available={} game={} edition={}", available.size(), request.game_version.to_string(),
                  request.edition);
    return Resolver(available, request).run();
}

}  // namespace oa4::mods
