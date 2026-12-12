#include "mod_check.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/content/vfs.hpp"
#include "oa4/core/log.hpp"
#include "oa4/mods/art_check.hpp"
#include "oa4/mods/asset_check.hpp"
#include "oa4/mods/display_preset.hpp"
#include "oa4/mods/mod_maps.hpp"
#include "oa4/mods/mod_setup.hpp"
#include "oa4/mods/mod_texts.hpp"
#include "oa4/mods/resolver.hpp"
#include "oa4/mods/rule_patch.hpp"
#include "oa4/mods/vfs_layer.hpp"
#include "oa4/render/display_effects.hpp"
#include "oa4/save/av_codec.hpp"
#include "oa4/scripting/lua_hooks.hpp"
#include "oa4/scripting/lua_lint.hpp"
#include "oa4/scripting/mod_info.hpp"
#include "oa4/scripting/mods_ui.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/tables.hpp"

namespace oa4::cli {

namespace {

namespace fs = std::filesystem;
using scripting::Context;

constexpr std::int32_t kLand = 847'700;  // the synthetic start values of `sim run` (economy.md 5)
constexpr std::int32_t kStammkapital = 4 * 25'961'991;
constexpr std::uint64_t kSeed = 0x4F41345F4D4F44ULL;  // game seed of the check's new games ("OA4_MOD")

// Land worth a fixed total spread over the 128 rows (as `sim run`): no map, no game data.
class SyntheticWorld final : public sim::World {
public:
    std::int32_t land_row_value(unsigned row) override {
        const std::int32_t base = kLand / static_cast<std::int32_t>(sim::kLandRows);
        return row == 0 ? base + kLand % static_cast<std::int32_t>(sim::kLandRows) : base;
    }
};

std::string date_text(const sim::GameState& s) {
    return std::format("{:03}-{:02}-{:02} {:02}:00", s.year, s.month, s.day, s.hour);
}

std::string first_line(std::string_view text) {
    return std::string(text.substr(0, text.find('\n')));
}

class ModChecker {
public:
    ModChecker(const fs::path& path, const CheckOptions& options) : path_(path), options_(options) {}

    CheckReport run() {
        OA4_LOG_SCOPE("ModCheck", "path={} days={}", log::path_str(path_), options_.days);
        package_ = mods::read_package(path_, {.limits = {}, .originals = options_.originals});
        report_.label = package_.label();
        report_.hash = package_.hash;
        if (package_.manifest) {
            report_.id = package_.manifest->id;
            report_.version = package_.manifest->version.to_string();
        }
        if (!package_.ok()) {
            for (const mods::PackageError& e : package_.errors) {
                add(CheckSeverity::error, "package", e.file, e.message);
            }
            return std::move(report_);
        }
        report_.notes.push_back(std::format("package: {} file(s), mod.json valid, package hash {}",
                                            package_.files.size(), package_.hash.substr(0, 16)));
        vfs_.mount(std::make_shared<mods::PackageLayer>(package_));
        check_compat();
        check_art();
        check_presets();
        check_rules();
        check_texts();
        check_maps();
        const bool sim_loads = check_scripts();
        check_lint();
        if (sim_loads) {
            check_determinism();
            check_migration();
        }
        OA4_LOG_INFO("mods", "mod check {}: {} error(s), {} warning(s)", report_.label,
                     report_.count(CheckSeverity::error), report_.count(CheckSeverity::warning));
        return std::move(report_);
    }

private:
    // HD art (hd/<k>x/...): layout and PNG rules; the size and palette are checked against the player's data at load.
    void check_art() {
        for (const mods::PackageError& e : mods::check_hd_art(package_)) {
            add(CheckSeverity::error, "art", e.file, e.message);
        }
        // Fonts, sounds and music (issue #26): formats, sizes, lengths; glyphs the font leaves out are warnings.
        std::size_t fonts = 0;
        std::size_t sounds = 0;
        for (const mods::PackageFile& f : package_.files) {
            const std::string key = content::vfs_key(f.path);
            fonts += key.starts_with("FONTS/") && key.ends_with(".PNG") ? 1U : 0U;
            sounds += key.starts_with("SOUNDS/") || key.starts_with("MUSIC/") ? 1U : 0U;
        }
        std::size_t errors = 0;
        for (const mods::AssetFinding& a : mods::check_mod_assets(package_)) {
            add(a.warning ? CheckSeverity::warning : CheckSeverity::error, "assets", a.file, a.message);
            errors += a.warning ? 0 : 1;
        }
        if (fonts + sounds > 0) {
            report_.notes.push_back(
                std::format("assets: {} font(s), {} sound/music file(s), {} error(s)", fonts, sounds, errors));
        }
    }

    void add(CheckSeverity severity, std::string_view stage, std::string where, std::string message,
             std::string rule = {}, std::string detail = {}) {
        OA4_LOG_DEBUG("mods", "mod check {}: {} {} {}: {}", report_.label,
                      severity == CheckSeverity::error ? "error" : "warning", stage, where, log::untrusted(message));
        report_.findings.push_back({.severity = severity,
                                    .stage = std::string(stage),
                                    .where = std::move(where),
                                    .message = std::move(message),
                                    .rule = std::move(rule),
                                    .detail = std::move(detail)});
    }

    [[nodiscard]] const mods::ModManifest& manifest() const { return *package_.manifest; }
    [[nodiscard]] const mods::ScriptPaths* scripts() const {
        return manifest().contents.scripts ? &*manifest().contents.scripts : nullptr;
    }

    // This OpenA4 and its Lua API against `game` / `api`; the mod is checked alone, so dependencies are only warned.
    void check_compat() {
        const std::vector<const mods::Package*> available{&package_};
        const mods::Resolution resolution = mods::resolve(available, {.game_version = mods::running_game_version(),
                                                                      .api = mods::kSupportedApi,
                                                                      .edition = {},
                                                                      .enabled = std::nullopt});
        for (const mods::ExcludedMod& x : resolution.excluded) {
            using R = mods::ExclusionReason;
            const bool dependency = x.reason == R::missing_dependency || x.reason == R::dependency_disabled ||
                                    x.reason == R::dependency_version || x.reason == R::dependency_excluded;
            add(dependency ? CheckSeverity::warning : CheckSeverity::error, "compat", "mod.json",
                dependency ? x.to_string() + " (checked alone; install the dependency to test them together)"
                           : x.to_string());
        }
        if (resolution.excluded.empty()) {
            report_.notes.push_back(std::format("compat: loads in OpenA4 {} (Lua API {}.{})",
                                                mods::running_game_version().to_string(), mods::kSupportedApi.major,
                                                mods::kSupportedApi.revision));
        }
    }

    // Rule files over a RuleSet with placeholder EXE tables: keys, types and ranges are checked, not your EXE's values.
    // Display-effect presets (assets/display/presets/<id>.json, #441): strict format, built-in effect names.
    void check_presets() {
        std::size_t files = 0;
        for (const mods::PackageFile& f : package_.files) {
            files += f.path.starts_with(mods::kDisplayPresetDir) ? 1U : 0U;
        }
        if (files == 0) {
            return;
        }
        std::size_t errors = 0;
        for (const mods::PackageError& e : mods::check_display_presets(package_, render::preset_names())) {
            add(CheckSeverity::error, "presets", e.file, e.message);
            ++errors;
        }
        report_.notes.push_back(std::format("presets: {} display preset file(s), {} error(s)", files, errors));
    }

    void check_rules() {
        const auto& files = manifest().contents.rules;
        if (files.empty()) {
            return;
        }
        rules_ = sim::RuleSet::vanilla(&transport_tables_, &city_tables_);
        const sim::RuleSet vanilla = *rules_;
        const std::vector<mods::LoadedMod> order{{.package = &package_, .id = manifest().id, .missing_optional = {}}};
        const mods::RulePatchReport r = mods::apply_rule_patches(*rules_, order);
        for (const mods::RulePatchProblem& p : r.problems) {
            add(CheckSeverity::error, "rules", p.pointer.empty() ? p.file : p.file + " " + p.pointer, p.message);
        }
        for (const mods::RuleConflict& c : r.conflicts) {
            add(CheckSeverity::warning, "rules", c.second_file,
                std::format("rule key {} is also set by {} ({} there, {} here; this file wins)", c.key, c.first_file,
                            c.first_value, c.second_value));
        }
        report_.notes.push_back(
            std::format("rules: {} of {} file(s) applied, {} key(s) set, {} key(s) differ from "
                        "vanilla",
                        r.files_applied, files.size(), r.keys_set, rules_->changed_keys(vanilla).size()));
        options_rules_.params = rules_->params();
    }

    void check_texts() {
        for (const char* lang : {"en", "de"}) {
            mods::ModTexts texts = mods::ModTexts::load(vfs_, lang);
            static_cast<void>(app::check_mod_texts(texts));  // remake ids and fit, message box fit (as the game)
            for (const mods::TextRejection& t : texts.rejections()) {
                add(CheckSeverity::error, "texts", t.key.empty() ? t.file : t.file + " " + t.key, t.reason);
            }
            if (texts.size() > 0) {
                report_.notes.push_back(std::format("texts: texts/{}.json, {} text(s)", lang, texts.size()));
            }
            (std::string_view(lang) == "en" ? texts_en_ : texts_de_) = std::move(texts);
        }
    }

    void check_maps() {
        const mods::ModMapScan scan = mods::find_mod_maps(vfs_, options_.originals);
        for (const mods::MapRejection& m : scan.rejected) {
            add(CheckSeverity::error, "maps", "maps/" + m.folder, m.reason);
        }
        if (!scan.maps.empty()) {
            report_.notes.push_back(
                std::format("maps: {} map(s) with a valid map.json (the map files themselves are "
                            "checked by the game and the map editor)",
                            scan.maps.size()));
        }
    }

    scripting::ModInfo mod_info() const {
        const mods::Package* pkg = &package_;
        const mods::ModTexts* en = &texts_en_;
        const std::string id = manifest().id;
        return scripting::make_mod_info(
            manifest(),
            [pkg](std::string_view path) -> std::optional<std::string> {
                std::vector<std::uint8_t> bytes;
                if (mods::read_package_file(*pkg, path, bytes)) {
                    return std::nullopt;
                }
                return std::string(bytes.begin(), bytes.end());
            },
            [en, id](std::string_view key) -> std::optional<std::string> {
                const mods::ModText* t = en->mod_text(id, key);
                return t == nullptr ? std::nullopt : std::optional<std::string>(t->utf8);
            });
    }

    void script_failure(std::string_view main, std::string_view context, const scripting::CallResult& r) {
        add(CheckSeverity::error, "scripts", std::string(main),
            std::format("the {} script cannot start: {}: {}", context, scripting::to_string(r.outcome),
                        first_line(r.message)),
            {}, r.traceback);
    }

    // Loads the scripts in the sandbox; true when there is a sim script and it loads.
    bool check_scripts() {
        const mods::ScriptPaths* s = scripts();
        if (s == nullptr) {
            return false;
        }
        bool sim_ok = false;
        if (!s->sim.empty()) {
            scripting::LuaModHooks hooks;
            const scripting::CallResult r = hooks.add_mod(mod_info(), s->sim);
            if (r.ok()) {
                sim_ok = true;
                report_.notes.push_back(std::format("scripts: {} loads in the sim sandbox", s->sim));
            } else {
                script_failure(s->sim, "sim", r);
            }
        }
        if (!s->ui.empty()) {
            // Commands a ui main script issues while loading go nowhere: there is no game yet.
            scripting::ModsUi ui([](std::string_view, const sim::cmd::Command&) {});
            const scripting::CallResult r = ui.add_mod(mod_info(), s->ui);
            if (r.ok()) {
                report_.notes.push_back(std::format("scripts: {} loads in the ui sandbox", s->ui));
            } else {
                script_failure(s->ui, "ui", r);
            }
        }
        return sim_ok;
    }

    void check_lint() {
        const mods::ScriptPaths* s = scripts();
        std::size_t files = 0;
        for (const mods::PackageFile& f : package_.files) {
            if (!f.path.ends_with(".lua")) {
                continue;
            }
            std::vector<std::uint8_t> bytes;
            if (const auto error = mods::read_package_file(package_, f.path, bytes)) {
                add(CheckSeverity::error, "lint", f.path, "cannot read the file: " + *error);
                continue;
            }
            ++files;
            // The ui main script, and every file of a mod without a sim script, follow the ui rules.
            const bool ui = s != nullptr && (f.path == s->ui || (s->sim.empty() && !s->ui.empty()));
            const std::string text(bytes.begin(), bytes.end());
            const scripting::LintResult r = scripting::lint_lua(text, ui ? Context::ui : Context::sim);
            for (const scripting::LintFinding& l : r.findings) {
                add(l.severity == scripting::LintSeverity::error ? CheckSeverity::error : CheckSeverity::warning,
                    "lint", std::format("{}:{}", f.path, l.line), l.message, std::string(l.rule));
            }
            for (const scripting::TextKeyUse& k : r.text_keys) {
                if (texts_en_.mod_text(manifest().id, k.key) == nullptr) {
                    add(CheckSeverity::warning, "lint", std::format("{}:{}", f.path, k.line),
                        std::format("{}(\"{}\"): texts/en.json has no \"mod\" text \"{}\"{}", k.function, k.key, k.key,
                                    texts_de_.mod_text(manifest().id, k.key) != nullptr ? " (only texts/de.json)" : ""),
                        "text-key");
                }
            }
        }
        if (files > 0) {
            report_.notes.push_back(std::format("lint: {} Lua file(s)", files));
        }
    }

    // One game of the determinism run.
    struct Lane {
        SyntheticWorld world;
        std::unique_ptr<scripting::LuaModHooks> hooks;
        std::unique_ptr<sim::Simulation> sim;
        std::vector<std::string> messages;
    };

    std::unique_ptr<scripting::LuaModHooks> start_hooks() {
        auto hooks = std::make_unique<scripting::LuaModHooks>();
        const scripting::CallResult r = hooks->add_mod(mod_info(), scripts()->sim);
        if (!r.ok()) {
            return nullptr;  // it loaded in check_scripts: only a non-deterministic main script gets here
        }
        hooks->attach(
            {.net = nullptr, .city = nullptr, .options = &options_rules_, .rules = rules_ ? &*rules_ : &spec_rules_});
        return hooks;
    }

    std::unique_ptr<Lane> new_game() {
        auto lane = std::make_unique<Lane>();
        sim::GameState state;
        state.land_sum = kLand;
        sim::Events events;
        sim::economy::start_new_game(state, lane->world, events, {.stammkapital = kStammkapital}, options_rules_);
        lane->hooks = start_hooks();
        if (!lane->hooks) {
            return nullptr;
        }
        lane->hooks->game_init(state, kSeed);
        lane->sim = std::make_unique<sim::Simulation>(state, lane->world, sim::Rng{}, options_rules_);
        lane->sim->set_hooks(lane->hooks.get());
        return lane;
    }

    // Save and load as the game does: the records and pending events go through the save, the Lua state is new.
    bool reload(Lane& lane) {
        const sim::GameState state = lane.sim->state();
        const sim::Rng rng = lane.sim->rng();
        const std::vector<scripting::ModRecord> records = lane.hooks->game_save(state);
        const std::vector<sim::HookEvent> pending = lane.hooks->queued();
        lane.sim.reset();
        lane.hooks = start_hooks();
        if (!lane.hooks) {
            return false;
        }
        lane.sim = std::make_unique<sim::Simulation>(state, lane.world, rng, options_rules_);
        lane.sim->set_hooks(lane.hooks.get());
        lane.hooks->game_load(state, records, kSeed);
        for (const sim::HookEvent& e : pending) {
            lane.hooks->queue(e);
        }
        return true;
    }

    [[nodiscard]] std::vector<std::uint8_t> av_bytes(const sim::GameState& state) const {
        save::AvImage av = av_template_;
        av.state = state;
        return save::encode_av(av, save::AvWriteMode::canonical);
    }

    // The first difference between two lanes now, or nullopt.
    std::optional<std::string> compare(Lane& a, Lane& b) const {
        const std::string& id = manifest().id;
        if (a.sim->outcome() != b.sim->outcome()) {
            return std::format("the game outcome differs ({} vs {})", static_cast<int>(a.sim->outcome()),
                               static_cast<int>(b.sim->outcome()));
        }
        if (const std::string sa = a.hooks->storage(id), sb = b.hooks->storage(id); sa != sb) {
            return std::format("oa4.storage differs: {} vs {}", log::untrusted(sa, 300), log::untrusted(sb, 300));
        }
        if (a.messages != b.messages) {
            return std::format("the messages differ ({} vs {} so far; last: \"{}\" vs \"{}\")", a.messages.size(),
                               b.messages.size(), a.messages.empty() ? "" : log::untrusted(a.messages.back(), 120),
                               b.messages.empty() ? "" : log::untrusted(b.messages.back(), 120));
        }
        const sim::GameState& sa = a.sim->state();
        const sim::GameState& sb = b.sim->state();
        if (sa.cash != sb.cash) {
            return std::format("cash differs: {} vs {} (units of 10 DM)", sa.cash, sb.cash);
        }
        const std::vector<std::uint8_t> ba = av_bytes(sa);
        const std::vector<std::uint8_t> bb = av_bytes(sb);
        if (ba != bb) {
            const auto [ia, ib] = std::ranges::mismatch(ba, bb);
            return std::format("the game state differs (AV.DAT byte {:#06x}: {:#04x} vs {:#04x})", ia - ba.begin(), *ia,
                               *ib);
        }
        return std::nullopt;
    }

    // The sim script on a synthetic economy for `days` days: lane A, lane B (the same again) and lane C (saved and
    // loaded at noon of the middle day) in lock step, compared at the start of every game hour.
    void check_determinism() {
        if (options_.days == 0) {
            report_.notes.push_back("determinism: skipped (--days 0)");
            return;
        }
        av_template_ = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
        std::array<std::unique_ptr<Lane>, 3> lanes{new_game(), new_game(), new_game()};
        if (!lanes[0] || !lanes[1] || !lanes[2]) {
            add(CheckSeverity::error, "determinism", scripts()->sim,
                "the sim script loaded once but not again: its main script does not run the same way twice");
            return;
        }
        const std::uint32_t reload_day = std::max<std::uint32_t>(1, options_.days / 2);
        std::uint32_t days = 0;
        bool reloaded = false;
        std::string reload_date;
        const std::string& id = manifest().id;
        while (days < options_.days && lanes[0]->sim->outcome() == sim::Outcome::running) {
            for (auto& lane : lanes) {
                const std::uint16_t day = lane->sim->state().day;
                (void)lane->sim->tick();
                for (scripting::UiMessage& m : lane->hooks->take_ui_messages()) {
                    lane->messages.push_back(std::move(m.text));
                }
                if (&lane == &lanes[0] && lane->sim->state().day != day) {
                    ++days;
                }
            }
            const sim::GameState& now = lanes[0]->sim->state();
            if (now.sub_tick != 0) {
                continue;
            }
            for (const std::size_t other : {std::size_t{1}, std::size_t{2}}) {
                if (const auto difference = compare(*lanes[0], *lanes[other])) {
                    add(CheckSeverity::error, "determinism", scripts()->sim,
                        std::format("{} differs from the first run at {}: {}",
                                    other == 1 ? "the second run" : "the run saved and loaded at " + reload_date,
                                    date_text(now), *difference),
                        {},
                        other == 1 ? "the script depends on something outside the game: addresses (tostring of a "
                                     "table), pairs() over tables used as keys, ..."
                                   : "the script keeps game state outside oa4.storage (locals, globals, upvalues), "
                                     "changes oa4.storage in game.save or depends on the order pairs() visits "
                                     "oa4.storage; see determinism.md");
                    return;
                }
            }
            if (!reloaded && days == reload_day && now.hour == 12) {
                reload_date = date_text(now);
                if (!reload(*lanes[2])) {
                    add(CheckSeverity::error, "determinism", scripts()->sim,
                        "the sim script cannot start again after the save/load at " + reload_date);
                    return;
                }
                reloaded = true;
            }
        }
        const scripting::Sandbox* box = lanes[0]->hooks->sandbox(id);
        if (box != nullptr && (box->error_count() > 0 || box->suspended())) {
            add(CheckSeverity::error, "determinism", scripts()->sim,
                std::format("the sim script raised {} error(s) during the run{}", box->error_count(),
                            box->suspended() ? "; suspended: " + box->suspend_reason() : std::string{}),
                {}, std::format("the log (module mods.{}) has every error with its traceback", id));
        }
        if (const std::uint64_t refused = lanes[0]->hooks->refused_transactions(); refused > 0) {
            add(CheckSeverity::warning, "determinism", scripts()->sim,
                std::format("{} effect transaction(s) refused during the run (invalid effects; see the log)", refused));
        }
        const sim::GameState& end = lanes[0]->sim->state();
        report_.notes.push_back(std::format(
            "determinism: {} day(s) to {} on a synthetic economy, twice and with a save/load at {}: identical "
            "({} message(s), cash {} units, storage {})",
            days, date_text(end), reload_date.empty() ? "-" : reload_date, lanes[0]->messages.size(), end.cash,
            log::untrusted(lanes[0]->hooks->storage(id), 200)));
    }

    // `--migrate-from <version>`: plays a few days, saves, pretends the save was written by that version of the mod and
    // loads it, so game.migrate(ctx, from_version, storage) runs; then plays on. Reports storage before and after.
    void check_migration() {
        const std::string& from = options_.migrate_from;
        if (from.empty()) {
            return;
        }
        av_template_ = save::decode_av(std::vector<std::uint8_t>(save::kAvSize, 0));
        const std::unique_ptr<Lane> lane = new_game();
        if (!lane) {
            add(CheckSeverity::error, "migrate", scripts()->sim, "the sim script cannot start for the migration run");
            return;
        }
        const std::string& id = manifest().id;
        const auto play = [&lane](std::uint32_t days) {
            for (std::uint32_t done = 0; done < days && lane->sim->outcome() == sim::Outcome::running;) {
                const std::uint16_t day = lane->sim->state().day;
                (void)lane->sim->tick();
                static_cast<void>(lane->hooks->take_ui_messages());
                done += lane->sim->state().day != day ? 1U : 0U;
            }
        };
        play(kMigrateDays);
        const sim::GameState state = lane->sim->state();
        const sim::Rng rng = lane->sim->rng();
        std::vector<scripting::ModRecord> records = lane->hooks->game_save(state);
        const std::string before = lane->hooks->storage(id);
        for (scripting::ModRecord& r : records) {
            r.version = from;
        }
        lane->sim.reset();
        lane->hooks = start_hooks();
        if (!lane->hooks) {
            add(CheckSeverity::error, "migrate", scripts()->sim, "the sim script cannot start again for the migration");
            return;
        }
        lane->sim = std::make_unique<sim::Simulation>(state, lane->world, rng, options_rules_);
        lane->sim->set_hooks(lane->hooks.get());
        lane->hooks->game_load(state, records, kSeed);
        const std::string after = lane->hooks->storage(id);
        play(kMigrateDays);
        const scripting::Sandbox* box = lane->hooks->sandbox(id);
        if (box != nullptr && (box->error_count() > 0 || box->suspended())) {
            add(CheckSeverity::error, "migrate", scripts()->sim,
                std::format("game.migrate or the days after it raised {} error(s){}", box->error_count(),
                            box->suspended() ? "; suspended: " + box->suspend_reason() : std::string{}),
                {}, std::format("the log (module mods.{}) has every error with its traceback", id));
            return;
        }
        report_.notes.push_back(std::format(
            "migrate: save of version '{}' loaded as {} after {} day(s): storage {} -> {}{}", from,
            manifest().version.to_string(), kMigrateDays, log::untrusted(before, 200), log::untrusted(after, 200),
            before == after ? " (unchanged: no game.migrate, or it changed nothing)" : ""));
    }

    static constexpr std::uint32_t kMigrateDays = 5;

    fs::path path_;
    CheckOptions options_;
    CheckReport report_;
    mods::Package package_;
    content::Vfs vfs_;
    mods::ModTexts texts_en_;
    mods::ModTexts texts_de_;
    sim::transport::Tables transport_tables_;
    sim::city::CityTables city_tables_;
    std::optional<sim::RuleSet> rules_;
    sim::RuleSet spec_rules_ = sim::RuleSet::vanilla(nullptr, nullptr);
    sim::RuleOptions options_rules_;
    save::AvImage av_template_{};
};

}  // namespace

std::string CheckFinding::to_string() const {
    std::string out = std::format("{:<8}{:<13}{}{}{}", severity == CheckSeverity::error ? "error" : "warning", stage,
                                  where, where.empty() ? "" : ": ", message);
    if (!rule.empty()) {
        out += std::format(" [{}]", rule);
    }
    std::size_t start = 0;
    while (start < detail.size()) {
        const std::size_t end = std::min(detail.find('\n', start), detail.size());
        out += "\n                     " + detail.substr(start, end - start);
        start = end + 1;
    }
    return out;
}

std::size_t CheckReport::count(CheckSeverity severity) const noexcept {
    return static_cast<std::size_t>(
        std::ranges::count(findings, severity, [](const CheckFinding& f) { return f.severity; }));
}

CheckReport check_mod(const fs::path& path, const CheckOptions& options) {
    return ModChecker(path, options).run();
}

}  // namespace oa4::cli
