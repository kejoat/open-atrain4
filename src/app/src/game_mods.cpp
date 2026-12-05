#include "oa4/app/game_mods.hpp"

#include <algorithm>
#include <exception>
#include <format>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <variant>

#include "oa4/content/vfs.hpp"
#include "oa4/core/log.hpp"
#include "oa4/mods/rule_patch.hpp"
#include "oa4/mods/vfs_layer.hpp"
#include "oa4/scripting/lua_hooks.hpp"

namespace oa4::app {

namespace {

save::Json setting_json(const scripting::SettingValue& value) {
    if (const bool* b = std::get_if<bool>(&value)) {
        return save::Json::boolean(*b);
    }
    if (const std::int64_t* i = std::get_if<std::int64_t>(&value)) {
        return save::Json::number(*i);
    }
    return save::Json::string(std::get<std::string>(value));
}

// The saved settings as overrides for make_mod_info (which checks type and range against the manifest).
std::vector<std::pair<std::string, scripting::SettingValue>> setting_overrides(const save::Json& settings) {
    std::vector<std::pair<std::string, scripting::SettingValue>> out;
    for (std::size_t i = 0; i < settings.keys().size(); ++i) {
        const save::Json& v = settings.items()[i];
        switch (v.kind()) {
            case save::Json::Kind::boolean:
                out.emplace_back(settings.keys()[i], v.as_bool());
                break;
            case save::Json::Kind::number:
                out.emplace_back(settings.keys()[i], v.as_int());
                break;
            case save::Json::Kind::string:
                out.emplace_back(settings.keys()[i], v.as_string());
                break;
            default:
                OA4_LOG_WARN("mods", "saved setting '{}' = {} is not a boolean, integer or string; ignored",
                             settings.keys()[i], v.dump(false));
                break;
        }
    }
    return out;
}

std::string join(const std::vector<std::string>& ids) {
    std::string out;
    for (const std::string& id : ids) {
        out += (out.empty() ? "" : ", ") + id;
    }
    return out;
}

scripting::ModRecord script_record(const save::SidecarMod& m) {
    return {.mod = m.id,
            .version = m.version,
            .storage = m.storage,
            .rng = m.rng,
            .suspended = m.suspended,
            .suspended_at = m.suspended_at};
}

}  // namespace

bool is_game_affecting(const mods::ModManifest& manifest) noexcept {
    const mods::Contents& c = manifest.contents;
    return !c.rules.empty() || !c.maps.empty() || (c.scripts && !c.scripts->sim.empty());
}

GameMods::GameMods(const std::filesystem::path& mods_dir, std::string language, ModChoices choices)
    : choices_(std::move(choices)), language_(std::move(language)) {
    try {
        loaded_ = std::make_unique<mods::LoadedMods>(mods_dir,
                                                     mods::ModLoadOptions{.edition = {}, .enabled = choices_.enabled});
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("mods", "mods in {} cannot be loaded: {}", mods_dir.string(), e.what());
    }
}

GameMods::~GameMods() = default;

std::vector<mods::Package> GameMods::game_affecting() const {
    std::vector<mods::Package> out;
    if (!loaded_) {
        return out;
    }
    for (const mods::LoadedMod& m : loaded_->resolution().load_order) {
        if (m.package != nullptr && m.package->manifest && is_game_affecting(*m.package->manifest)) {
            out.push_back(*m.package);
        }
    }
    return out;
}

save::SidecarMod mod_record(const mods::Package& package, const scripting::ModInfo& info) {
    save::SidecarMod r;
    r.id = info.id;
    r.version = info.version;
    r.package = package.hash.empty() ? std::string{} : "sha256:" + package.hash;  // as the rules hash
    if (package.manifest && package.manifest->api) {
        r.api = std::format("{}.{}", package.manifest->api->major, package.manifest->api->revision);
    }
    r.remake_only = package.manifest && package.manifest->remake_only;
    for (const auto& [id, value] : info.settings) {
        r.settings.set(id, setting_json(value));
    }
    return r;
}

SessionMods::SessionMods() = default;
SessionMods::~SessionMods() = default;

void SessionMods::add(mods::Package package, const save::SidecarMod* saved, const ModChoices* choices) {
    const mods::ModManifest& manifest = *package.manifest;
    std::vector<std::pair<std::string, scripting::SettingValue>> overrides;
    if (saved != nullptr) {
        overrides = setting_overrides(saved->settings);
    } else if (choices != nullptr) {
        if (const auto it = choices->defaults.find(manifest.id); it != choices->defaults.end()) {
            overrides.assign(it->second.begin(), it->second.end());
        }
    }
    scripting::ModInfo info = scripting::make_mod_info(manifest, {}, {}, overrides);
    save::SidecarMod record = mod_record(package, info);
    if (saved != nullptr) {
        record.storage = saved->storage;
        record.rng = saved->rng;
        record.suspended = saved->suspended;
        record.suspended_at = saved->suspended_at;
        record.unknown = saved->unknown;
    }
    active_.push_back({.package = std::move(package), .info = std::move(info), .record = std::move(record)});
}

std::unique_ptr<SessionMods> SessionMods::for_new_game(const GameMods& mods) {
    std::unique_ptr<SessionMods> s(new SessionMods());
    s->language_ = mods.language();
    for (mods::Package& p : mods.game_affecting()) {
        s->add(std::move(p), nullptr, &mods.choices());
    }
    if (!s->active_.empty()) {
        OA4_LOG_INFO("mods", "new game with mods: {}", join(s->active_ids()));
    }
    return s;
}

std::unique_ptr<SessionMods> SessionMods::for_load(const GameMods& mods, const save::Sidecar* sidecar) {
    std::unique_ptr<SessionMods> s(new SessionMods());
    s->language_ = mods.language();
    const std::span<const save::SidecarMod> saved =
        sidecar != nullptr ? std::span<const save::SidecarMod>(sidecar->mods) : std::span<const save::SidecarMod>{};
    std::vector<mods::Package> installed = mods.game_affecting();
    std::vector<save::SidecarMod> installed_records;
    for (const mods::Package& p : installed) {
        installed_records.push_back(mod_record(p, scripting::make_mod_info(*p.manifest, {}, {})));
    }
    s->comparison_ = save::compare_mods(saved, installed_records);
    for (mods::Package& p : installed) {
        const auto it = std::ranges::find(saved, p.manifest->id, &save::SidecarMod::id);
        if (it != saved.end()) {
            s->add(std::move(p), &*it);
        }
    }
    for (const save::SidecarMod& m : saved) {
        if (std::ranges::find(installed_records, m.id, &save::SidecarMod::id) == installed_records.end()) {
            s->kept_.push_back(m);
        }
    }
    for (const save::ModDifference& d : s->comparison_.differences) {
        OA4_LOG_WARN("mods", "loaded game: {}", d.to_string());
    }
    for (const std::string& id : s->comparison_.not_in_save) {
        OA4_LOG_INFO("mods",
                     "mod '{}' is installed but not part of this game; it stays off (game content is fixed "
                     "per game)",
                     id);
    }
    return s;
}

void SessionMods::patch_rules(sim::RuleSet& set) const {
    if (active_.empty()) {
        return;
    }
    std::vector<mods::LoadedMod> order;
    for (const Active& a : active_) {
        order.push_back({.package = &a.package, .id = a.info.id, .missing_optional = {}});
    }
    const mods::RulePatchReport report = mods::apply_rule_patches(set, order);
    OA4_LOG_INFO("mods", "rule patches: {} file(s), {} key(s) set, {} rejected, {} conflict(s)", report.files_applied,
                 report.keys_set, report.rejected_files.size(), report.conflicts.size());
}

sim::ModHooks* SessionMods::start_scripts(const scripting::WorldView& world) {
    const bool any_script = std::ranges::any_of(active_, [](const Active& a) {
        const auto& scripts = a.package.manifest->contents.scripts;
        return scripts && !scripts->sim.empty();
    });
    if (!any_script) {
        return nullptr;
    }
    content::Vfs vfs;
    for (const Active& a : active_) {
        if (a.package.ok()) {
            vfs.mount(std::make_shared<mods::PackageLayer>(a.package));
        }
    }
    texts_ = mods::ModTexts::load(vfs, language_);
    if (language_ != "en") {
        texts_en_ = mods::ModTexts::load(vfs, "en");
    }
    lua_ = std::make_unique<scripting::LuaModHooks>();
    for (Active& a : active_) {
        const mods::ModManifest& manifest = *a.package.manifest;
        if (!manifest.contents.scripts || manifest.contents.scripts->sim.empty()) {
            continue;
        }
        scripting::ModInfo info = a.info;
        const mods::Package* pkg = &a.package;
        info.source = [pkg](std::string_view path) -> std::optional<std::string> {
            std::vector<std::uint8_t> bytes;
            if (mods::read_package_file(*pkg, path, bytes)) {
                return std::nullopt;
            }
            return std::string(bytes.begin(), bytes.end());
        };
        const mods::ModTexts* texts = &texts_;
        const mods::ModTexts* fallback = &texts_en_;
        const std::string id = manifest.id;
        info.text = [texts, fallback, id](std::string_view key) -> std::optional<std::string> {
            const mods::ModText* t = texts->mod_text(id, key);
            if (t == nullptr) {
                t = fallback->mod_text(id, key);
            }
            return t == nullptr ? std::nullopt : std::optional<std::string>(t->utf8);
        };
        const scripting::CallResult r = lua_->add_mod(std::move(info), manifest.contents.scripts->sim);
        if (!r.ok()) {
            OA4_LOG_ERROR("mods", "mod '{}' {} ({}): its sim script cannot start: {}", manifest.id, a.info.version,
                          a.package.location.string(), r.message);
        }
    }
    if (lua_->mod_count() == 0) {
        lua_.reset();
        return nullptr;
    }
    lua_->attach(world);
    return lua_.get();
}

void SessionMods::game_init(const sim::GameState& state, std::uint64_t seed) {
    if (lua_) {
        lua_->game_init(state, seed);
    }
}

void SessionMods::game_load(const sim::GameState& state, const save::Sidecar* sidecar, std::uint64_t seed) {
    if (lua_) {
        std::vector<scripting::ModRecord> records;
        for (const Active& a : active_) {
            records.push_back(script_record(a.record));
        }
        lua_->game_load(state, records, seed);
    }
    if (sidecar == nullptr || sidecar->pending_events.empty()) {
        return;
    }
    if (!lua_) {
        OA4_LOG_WARN("mods", "{} pending mod event(s) of the save dropped: no mod script runs",
                     sidecar->pending_events.size());
        return;
    }
    for (const sim::HookEvent& e : sidecar->pending_events) {
        lua_->queue(e);
    }
}

void SessionMods::write(save::Sidecar& sidecar, const sim::GameState& state) {
    if (lua_) {
        for (scripting::ModRecord& r : lua_->game_save(state)) {
            const auto it =
                std::ranges::find(active_, r.mod, [](const Active& a) -> const std::string& { return a.info.id; });
            if (it == active_.end()) {
                continue;
            }
            it->record.storage = std::move(r.storage);
            it->record.rng = r.rng;
            it->record.suspended = std::move(r.suspended);
            it->record.suspended_at = std::move(r.suspended_at);
        }
    }
    sidecar.mods.clear();
    for (const Active& a : active_) {
        sidecar.mods.push_back(a.record);
    }
    for (const save::SidecarMod& m : kept_) {
        sidecar.mods.push_back(m);
    }
    sidecar.pending_events = lua_ ? lua_->queued() : std::vector<sim::HookEvent>{};
    sidecar.remake_only = remake_only();
}

std::vector<std::string> SessionMods::active_ids() const {
    std::vector<std::string> out;
    for (const Active& a : active_) {
        out.push_back(a.info.id);
    }
    return out;
}

bool SessionMods::remake_only() const noexcept {
    return std::ranges::any_of(active_, [](const Active& a) { return a.record.remake_only; }) ||
           std::ranges::any_of(kept_, &save::SidecarMod::remake_only);
}

std::vector<scripting::UiMessage> SessionMods::take_messages() {
    return lua_ ? lua_->take_ui_messages() : std::vector<scripting::UiMessage>{};
}

}  // namespace oa4::app
