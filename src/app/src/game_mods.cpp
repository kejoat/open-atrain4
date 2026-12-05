#include "oa4/app/game_mods.hpp"

#include <algorithm>
#include <atomic>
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

// The newest SessionMods alive, for crash reports (one game runs at a time; best effort like the editor's).
std::atomic<const SessionMods*> g_crash_mods{nullptr};

std::string file_name(const std::filesystem::path& location) {
    return location.empty() ? std::string{} : log::path_str(location.filename());
}

// "%1".."%9" in a text of the game's encoding replaced by `args` (already in the game's encoding).
// One pass, so a value that contains "%1" (a mod's error message) is never expanded again.
std::string fill(std::string_view text, const std::vector<std::string>& args) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 1 < text.size() && text[i + 1] >= '1' && text[i + 1] <= '9') {
            const auto k = static_cast<std::size_t>(text[i + 1] - '1');
            if (k < args.size()) {
                out += args[k];
            }
            ++i;
            continue;
        }
        out += text[i];
    }
    return out;
}

// The files of `package` for require() and the main script (the package must outlive the source).
scripting::ScriptSource package_source(const mods::Package* package) {
    return [package](std::string_view path) -> std::optional<std::string> {
        std::vector<std::uint8_t> bytes;
        if (mods::read_package_file(*package, path, bytes)) {
            return std::nullopt;
        }
        return std::string(bytes.begin(), bytes.end());
    };
}

// The mod's own text `key` in the menu language, else English (both tables must outlive the lookup).
scripting::TextLookup mod_text_lookup(const mods::ModTexts* texts, const mods::ModTexts* fallback, std::string id) {
    return [texts, fallback, id = std::move(id)](std::string_view key) -> std::optional<std::string> {
        const mods::ModText* t = texts->mod_text(id, key);
        if (t == nullptr) {
            t = fallback->mod_text(id, key);
        }
        return t == nullptr ? std::nullopt : std::optional<std::string>(t->utf8);
    };
}

scripting::ModRecord script_record(const save::SidecarMod& m) {
    return {.mod = m.id,
            .version = m.version,
            .storage = m.storage,
            .rng = m.rng,
            .suspended = m.suspended,
            .suspended_at = m.suspended_at,
            .errors = m.errors};
}

}  // namespace

std::string mod_notice_text(const ModNotice& n, Language language) {
    std::string mod = n.id;
    if (!n.version.empty()) {
        mod += " " + n.version;
    }
    if (!n.file.empty()) {
        mod += " (" + n.file + ")";
    }
    mod = to_game_text(mod);
    // The reason comes from the mod, the package or the resolver: one line, bounded (the box shows 4 x 32 cells).
    const std::string reason = to_game_text(log::untrusted(n.reason, 200));
    switch (n.kind) {
        case ModNoticeKind::suspended: {
            const std::string hook = to_game_text(log::untrusted(n.hook, 64));
            std::string cause;
            switch (n.cause) {
                case scripting::SuspendCause::budget:
                    cause = fill(text(Text::mod_cause_budget, language), {hook});
                    break;
                case scripting::SuspendCause::memory:
                    cause = fill(text(Text::mod_cause_memory, language), {hook});
                    break;
                case scripting::SuspendCause::errors:
                case scripting::SuspendCause::saved:
                    cause = fill(text(Text::mod_cause_errors, language), {std::to_string(n.errors), hook});
                    break;
            }
            return fill(text(Text::mod_suspended, language), {mod, cause});
        }
        case ModNoticeKind::cannot_start:
            return fill(text(Text::mod_cannot_start, language), {mod, reason});
        case ModNoticeKind::not_loaded:
            return fill(text(Text::mod_not_loaded, language), {mod, reason});
    }
    return mod;
}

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

std::vector<ModNotice> GameMods::load_problems() const {
    std::vector<ModNotice> out;
    if (!loaded_) {
        return out;
    }
    for (const mods::CatalogEntry& e : loaded_->catalog().entries) {
        if (e.status != mods::PackageStatus::rejected) {
            continue;
        }
        const mods::Package& p = e.package;
        out.push_back({.kind = ModNoticeKind::not_loaded,
                       .id = p.manifest ? p.manifest->id : std::string{"?"},
                       .version = p.manifest ? p.manifest->version.to_string() : std::string{},
                       .file = file_name(p.location),
                       .cause = scripting::SuspendCause::errors,
                       .hook = {},
                       .reason = p.errors.empty() ? e.reason : p.errors.front().to_string(),
                       .errors = 0});
    }
    for (const mods::ExcludedMod& x : loaded_->resolution().excluded) {
        if (x.reason == mods::ExclusionReason::disabled) {
            continue;  // the player's choice, not a problem
        }
        out.push_back({.kind = ModNoticeKind::not_loaded,
                       .id = x.id,
                       .version = x.version,
                       .file = file_name(x.file),
                       .cause = scripting::SuspendCause::errors,
                       .hook = {},
                       .reason = x.to_string(),
                       .errors = 0});
    }
    return out;
}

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

std::vector<mods::Package> GameMods::with_ui_scripts() const {
    std::vector<mods::Package> out;
    if (!loaded_) {
        return out;
    }
    for (const mods::LoadedMod& m : loaded_->resolution().load_order) {
        if (m.package != nullptr && m.package->manifest && m.package->manifest->contents.scripts &&
            !m.package->manifest->contents.scripts->ui.empty()) {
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

SessionMods::SessionMods() {
    g_crash_mods.store(this);
}

SessionMods::~SessionMods() {
    const SessionMods* self = this;
    g_crash_mods.compare_exchange_strong(self, nullptr);
}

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
        record.errors = saved->errors;
        record.unknown = saved->unknown;
    }
    active_.push_back({.package = std::move(package), .info = std::move(info), .record = std::move(record)});
}

std::unique_ptr<SessionMods> SessionMods::for_new_game(const GameMods& mods) {
    std::unique_ptr<SessionMods> s(new SessionMods());
    s->language_ = mods.language();
    s->ui_packages_ = mods.with_ui_scripts();
    s->choices_ = mods.choices();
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
    s->ui_packages_ = mods.with_ui_scripts();
    s->choices_ = mods.choices();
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
        info.source = package_source(&a.package);
        info.text = mod_text_lookup(&texts_, &texts_en_, manifest.id);
        const scripting::CallResult r = lua_->add_mod(std::move(info), manifest.contents.scripts->sim);
        if (!r.ok()) {
            OA4_LOG_ERROR("mods", "mod '{}' {} ({}): its sim script cannot start: {}: {}", manifest.id, a.info.version,
                          log::path_str(a.package.location), scripting::to_string(r.outcome), r.message);
            notices_.push_back({.kind = ModNoticeKind::cannot_start,
                                .id = manifest.id,
                                .version = a.info.version,
                                .file = file_name(a.package.location),
                                .cause = scripting::SuspendCause::errors,
                                .hook = {},
                                .reason = r.message,
                                .errors = 0});
        }
    }
    if (lua_->mod_count() == 0) {
        lua_.reset();
        return nullptr;
    }
    lua_->attach(world);
    return lua_.get();
}

void SessionMods::start_ui(scripting::CommandSink sink, const scripting::WorldView& world) {
    if (ui_packages_.empty() || ui_) {
        return;
    }
    content::Vfs vfs;
    for (const mods::Package& p : ui_packages_) {
        vfs.mount(std::make_shared<mods::PackageLayer>(p));
    }
    ui_texts_ = mods::ModTexts::load(vfs, language_);
    if (language_ != "en") {
        ui_texts_en_ = mods::ModTexts::load(vfs, "en");
    }
    ui_world_ = world;
    ui_ = std::make_unique<scripting::ModsUi>(std::move(sink));
    for (const mods::Package& p : ui_packages_) {
        const mods::ModManifest& manifest = *p.manifest;
        std::vector<std::pair<std::string, scripting::SettingValue>> overrides;
        if (const auto it = choices_.defaults.find(manifest.id); it != choices_.defaults.end()) {
            overrides.assign(it->second.begin(), it->second.end());
        }
        scripting::ModInfo info = scripting::make_mod_info(
            manifest, package_source(&p), mod_text_lookup(&ui_texts_, &ui_texts_en_, manifest.id), overrides);
        const std::string version = info.version;
        const scripting::CallResult r = ui_->add_mod(std::move(info), manifest.contents.scripts->ui);
        if (!r.ok()) {
            OA4_LOG_ERROR("mods", "mod '{}' {} ({}): its ui script cannot start: {}: {}", manifest.id, version,
                          log::path_str(p.location), scripting::to_string(r.outcome), r.message);
            notices_.push_back({.kind = ModNoticeKind::cannot_start,
                                .id = manifest.id,
                                .version = version,
                                .file = file_name(p.location),
                                .cause = scripting::SuspendCause::errors,
                                .hook = {},
                                .reason = r.message,
                                .errors = 0});
        }
    }
    OA4_LOG_INFO("mods", "ui scripts: {} of {} started", ui_->mod_count(), ui_packages_.size());
}

void SessionMods::notify_ui(scripting::UiEvent event, std::string_view name, const sim::GameState& state) {
    if (!ui_ || ui_->mod_count() == 0) {
        return;
    }
    ui_->refresh(state, ui_world_);
    ui_->notify(event, name);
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
            it->record.errors = r.errors;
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
    std::vector<scripting::UiMessage> out = lua_ ? lua_->take_ui_messages() : std::vector<scripting::UiMessage>{};
    if (ui_) {
        for (scripting::UiMessage& m : ui_->take_messages()) {
            out.push_back(std::move(m));
        }
    }
    return out;
}

std::vector<scripting::UiDialog> SessionMods::take_dialogs() {
    return ui_ ? ui_->take_dialogs() : std::vector<scripting::UiDialog>{};
}

std::vector<ModNotice> SessionMods::take_notices() {
    std::vector<ModNotice> out = std::exchange(notices_, {});
    const auto add = [&out](scripting::ModSuspension& s, const std::filesystem::path& location) {
        out.push_back({.kind = ModNoticeKind::suspended,
                       .id = s.mod,
                       .version = s.version,
                       .file = file_name(location),
                       .cause = s.cause,
                       .hook = std::move(s.hook),
                       .reason = std::move(s.message),
                       .errors = s.errors});
    };
    if (lua_) {
        for (scripting::ModSuspension& s : lua_->take_suspensions()) {
            const auto it =
                std::ranges::find(active_, s.mod, [](const Active& a) -> const std::string& { return a.info.id; });
            add(s, it != active_.end() ? it->package.location : std::filesystem::path{});
        }
    }
    if (ui_) {
        // A ui suspension lasts for the session only (mods_ui.hpp); the box tells the player all the same (D5).
        for (scripting::ModSuspension& s : ui_->take_suspensions()) {
            const auto it = std::ranges::find(
                ui_packages_, s.mod, [](const mods::Package& p) -> const std::string& { return p.manifest->id; });
            add(s, it != ui_packages_.end() ? it->location : std::filesystem::path{});
        }
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> SessionMods::crash_info() const {
    std::vector<std::pair<std::string, std::string>> out;
    std::size_t n = 0;
    for (const Active& a : active_) {
        const scripting::Sandbox* box = lua_ ? lua_->sandbox(a.info.id) : nullptr;
        std::string state = "data only";
        if (box != nullptr) {
            state = box->suspended() ? "suspended: " + box->suspend_reason()
                                     : std::format("running, {} script error(s)", box->error_count());
        }
        out.emplace_back(std::format("mods.active[{}]", ++n),
                         std::format("{} {} {} ({})", a.info.id, a.info.version,
                                     a.record.package.empty() ? "-" : a.record.package, state));
    }
    for (const save::SidecarMod& m : kept_) {
        out.emplace_back(
            std::format("mods.active[{}]", ++n),
            std::format("{} {} {} (missing: record kept)", m.id, m.version, m.package.empty() ? "-" : m.package));
    }
    if (out.empty()) {
        out.emplace_back("mods.active", "(none)");
    }
    if (ui_) {
        std::size_t k = 0;
        for (const mods::Package& p : ui_packages_) {
            const scripting::Sandbox* box = ui_->sandbox(p.manifest->id);
            const std::string state = box == nullptr ? std::string{"not started"}
                                      : box->suspended()
                                          ? "suspended: " + box->suspend_reason()
                                          : std::format("running, {} script error(s)", box->error_count());
            out.emplace_back(std::format("mods.ui[{}]", ++k),
                             std::format("{} {} ({})", p.manifest->id, p.manifest->version.to_string(), state));
        }
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> mods_crash_info() {
    const SessionMods* mods = g_crash_mods.load();
    return mods != nullptr ? mods->crash_info() : std::vector<std::pair<std::string, std::string>>{};
}

}  // namespace oa4::app
