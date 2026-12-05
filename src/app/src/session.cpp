#include "oa4/app/session.hpp"

#include <algorithm>
#include <atomic>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

#include "oa4/core/log.hpp"
#include "oa4/core/version.hpp"
#include "oa4/save/new_game.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/sim/transport/transport_world.hpp"

namespace oa4::app {

namespace fs = std::filesystem;
namespace tr = sim::transport;
using save::SaveFile;

namespace {

// The effective rules (M8.6): the vanilla RuleSet of the EXE tables (spec keys only without tables), patched by the
// hook and by the game's mods (M8.10). The EXE keys are written back into the network's tables, the spec keys go to
// `rules.params`; the result is the effective rules hash (with the options). `net` is null without tables.
std::string apply_effective_rules(const world::GameTables* tables, const RulePatchHook& patch, const SessionMods* mods,
                                  tr::Network* net, sim::RuleOptions& rules, std::optional<sim::RuleSet>& out) {
    if (tables == nullptr) {
        auto rule_set = sim::RuleSet::vanilla(nullptr, nullptr);
        if (patch) {
            patch(rule_set);
        }
        if (mods != nullptr) {
            mods->patch_rules(rule_set);
        }
        rules.params = rule_set.params();
        out = rule_set;
        return rule_set.hash(rules);
    }
    sim::city::CityTables ct;
    for (const world::DgroupWindow& w : tables->city_windows) {
        ct.load(w.ds, w.bytes);
    }
    tr::Tables tt;
    for (const world::DgroupWindow& w : tables->transport.windows) {
        tt.load(w.ds, w.bytes);
    }
    auto rule_set = sim::RuleSet::vanilla(&tt, &ct);
    if (patch) {
        patch(rule_set);
    }
    if (mods != nullptr) {
        mods->patch_rules(rule_set);
    }
    if (net != nullptr) {
        rule_set.apply_to(net->tables, ct);
    }
    rules.params = rule_set.params();
    out = rule_set;
    return rule_set.hash(rules);
}

// AV.DAT words the session reads or writes besides the codec's state (saves.md 4.2).
constexpr std::size_t kAvWindow0X = 0x3E;
constexpr std::size_t kAvWindow0Y = 0x42;
constexpr std::size_t kAvSatelliteStage0 = 0x6C;
constexpr std::size_t kAvDiagramVehicle = 0x131E;
constexpr int kDiagramVehicles = 50;  // trains 0..29, buses 30..49
constexpr std::size_t kAvCitySizeClass = 0x0E7A;
constexpr std::size_t kAvCompanyName = 0x0E3E;
constexpr std::size_t kAvPopulationHistory = 0x0E52;

// The names and the 18-year statistics live in the state for the window commands; AV.DAT keeps the bytes.
void load_names(save::AvImage& av) {
    sim::GameState& s = av.state;
    std::copy_n(av.raw.begin() + static_cast<std::ptrdiff_t>(save::av::name), s.city_name.size(), s.city_name.begin());
    std::copy_n(av.raw.begin() + static_cast<std::ptrdiff_t>(kAvCompanyName), s.company_name.size(),
                s.company_name.begin());
    for (std::size_t k = 0; k < s.population_history.size(); ++k) {
        s.population_history[k] = av.word(kAvPopulationHistory + 2 * k);
    }
}

void store_names(save::AvImage& av) {
    const sim::GameState& s = av.state;
    std::copy(s.city_name.begin(), s.city_name.end(), av.raw.begin() + static_cast<std::ptrdiff_t>(save::av::name));
    std::copy(s.company_name.begin(), s.company_name.end(),
              av.raw.begin() + static_cast<std::ptrdiff_t>(kAvCompanyName));
    for (std::size_t k = 0; k < s.population_history.size(); ++k) {
        av.set_word(kAvPopulationHistory + 2 * k, s.population_history[k]);
    }
}

std::vector<std::uint8_t> u16_le(const std::vector<std::uint16_t>& words) {
    std::vector<std::uint8_t> out(words.size() * 2);
    for (std::size_t i = 0; i < words.size(); ++i) {
        out[2 * i] = static_cast<std::uint8_t>(words[i] & 0xFFU);
        out[2 * i + 1] = static_cast<std::uint8_t>(words[i] >> 8U);
    }
    return out;
}

save::SaveSet read_set(const fs::path& folder, save::SetKind kind) {
    save::IoReport report;
    try {
        save::SaveSet set = save::SaveSet::read(folder, kind, report);
        if (report.original_failed) {
            throw SessionError(std::format("{} cannot be read: {}", folder.string(), report.summary()));
        }
        if (!report.ok()) {
            OA4_LOG_WARN("app", "{}: {}", folder.string(), report.summary());
        }
        return set;
    } catch (const SessionError&) {
        throw;
    } catch (const std::exception& e) {
        throw SessionError(std::format("{} cannot be read: {}", folder.string(), e.what()));
    }
}

constexpr std::size_t kAvSubCounter = 0x0194;
constexpr std::size_t kAvSubLast = 0x0594;
constexpr std::size_t kAvSubCell = 0x0994;
constexpr std::size_t kAvSubCount = 0x0E14;

// The subsidiary table of AV.DAT (saves.md 4.2: counters 0x0194 / 0x0594, cells 0x0994 as y, x bytes, counts per
// category 0x0E14), which the Filialen window and the monthly results work on.
void load_subsidiaries(const save::AvImage& av, sim::city::Subsidiaries& subs) {
    for (std::size_t i = 0; i < sim::city::kSubsidiaries; ++i) {
        subs.counter[i] = av.word(kAvSubCounter + 2 * i);
        subs.last[i] = av.word(kAvSubLast + 2 * i);
        subs.y[i] = av.raw[kAvSubCell + 2 * i];
        subs.x[i] = av.raw[kAvSubCell + 2 * i + 1];
    }
    for (std::size_t c = 0; c < sim::city::kCategories; ++c) {
        subs.count[c] = av.word(kAvSubCount + 2 * c);
    }
}

void store_subsidiaries(const sim::city::Subsidiaries& subs, save::AvImage& av) {
    for (std::size_t i = 0; i < sim::city::kSubsidiaries; ++i) {
        av.set_word(kAvSubCounter + 2 * i, subs.counter[i]);
        av.set_word(kAvSubLast + 2 * i, subs.last[i]);
        av.raw[kAvSubCell + 2 * i] = subs.y[i];
        av.raw[kAvSubCell + 2 * i + 1] = subs.x[i];
    }
    for (std::size_t c = 0; c < sim::city::kCategories; ++c) {
        av.set_word(kAvSubCount + 2 * c, subs.count[c]);
    }
}

}  // namespace

SlotInfo read_slot_info(const fs::path& folder) {
    SlotInfo info;
    std::ifstream in(folder / "AV.DAT", std::ios::binary);
    if (!in) {
        return info;
    }
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (bytes.size() != save::kAvSize) {
        OA4_LOG_WARN("app", "{}: AV.DAT has {} bytes, expected {}; slot shown as empty", folder.string(), bytes.size(),
                     save::kAvSize);
        return info;
    }
    try {
        const save::AvImage av = save::decode_av(bytes);
        info.scenario = av.scenario();
        info.used = info.scenario != 0;
        info.year = av.state.year;
        info.month = av.state.month;
        info.day = av.state.day;
        info.hour = av.state.hour;
        info.name = av.name();
    } catch (const std::exception& e) {
        OA4_LOG_WARN("app", "{}: AV.DAT cannot be decoded ({}); slot shown as empty", folder.string(), e.what());
        return info;
    }
    std::ifstream sidecar(folder / std::string(save::kSidecarFileName), std::ios::binary);
    if (sidecar) {
        const std::string text{std::istreambuf_iterator<char>(sidecar), std::istreambuf_iterator<char>()};
        try {
            const save::Sidecar sc = save::Sidecar::from_json_text(text);
            info.modded = !sc.mods.empty();
            info.remake_only = sc.remake_only;
        } catch (const std::exception& e) {
            OA4_LOG_DEBUG("app", "{}: OPENA4.JSON not readable for the slot list: {}", folder.string(), e.what());
        }
    }
    return info;
}

GameSession::GameSession() {
    static std::atomic<std::uint64_t> next_id{1};
    id_ = next_id.fetch_add(1);
}
GameSession::~GameSession() = default;

void GameSession::setup_transport(const world::GameTables& tables) {
    net_ = std::make_unique<tr::Network>();
    for (const world::DgroupWindow& w : tables.transport.windows) {
        net_->tables.load(w.ds, w.bytes);
    }
    if (!net_->tables.fully_loaded()) {
        throw SessionError("the executable's transport tables are incomplete (see the log)");
    }
    if (!tables.transport.train_name_template.empty()) {
        net_->tables.train_name_template = tables.transport.train_name_template;
    }
    if (!tables.transport.station_name_template.empty()) {
        net_->tables.station_name_template = tables.transport.station_name_template;
    }
    if (!tables.transport.stop_name_template.empty()) {
        net_->tables.stop_name_template = tables.transport.stop_name_template;
    }
    if (!net_->map.load_raw(set_.file(SaveFile::mb), set_.file(SaveFile::mr), set_.file(SaveFile::mh),
                            set_.file(SaveFile::ma), set_.file(SaveFile::db), set_.file(SaveFile::dr),
                            set_.file(SaveFile::dc)) ||
        !set_.read_network(*net_)) {
        throw SessionError("the map layers or transport records have the wrong size (see the log)");
    }
    world_ = std::make_unique<tr::TransportWorld>(*net_);
}

std::unique_ptr<GameSession> GameSession::new_game(const fs::path& folder, unsigned scenario,
                                                   const world::GameTables* tables, const sim::RuleOptions& rules_in,
                                                   const RulePatchHook& patch, const GameMods* mods) {
    sim::RuleOptions rules = rules_in;
    OA4_LOG_SCOPE("GameSession::new_game", "folder={} scenario={} transport={}", folder.string(), scenario,
                  tables != nullptr);
    return new_game(read_set(folder, save::SetKind::map), folder.string(), scenario, tables, rules, patch, mods);
}

std::unique_ptr<GameSession> GameSession::new_game(save::SaveSet files, const std::string& origin, unsigned scenario,
                                                   const world::GameTables* tables, const sim::RuleOptions& rules_in,
                                                   const RulePatchHook& patch, const GameMods* mods) {
    sim::RuleOptions rules = rules_in;
    const std::string& folder = origin;
    std::unique_ptr<GameSession> s(new GameSession());
    s->set_ = std::move(files);
    if (mods != nullptr) {
        s->mods_ = SessionMods::for_new_game(*mods);
    }
    if (tables != nullptr) {
        s->setup_transport(*tables);
    }
    s->rules_hash_ = apply_effective_rules(tables, patch, s->mods_.get(), s->net_.get(), rules, s->rule_set_);
    sim::World& world = s->world_ ? static_cast<sim::World&>(*s->world_) : sim::null_world();
    save::LoadHooks hooks;
    if (s->net_) {
        tr::Network* net = s->net_.get();
        hooks.rebuild_city_blocks = [net] { net->city = tr::rebuild_city_blocks(net->map, net->tables); };
    }
    save::NewGameResult result;
    try {
        result = save::start_new_game(s->set_, scenario, world, hooks, rules);
    } catch (const std::exception& e) {
        throw SessionError(std::format("new game on {} (scenario {}) failed: {}", folder, scenario, e.what()));
    }
    s->av_ = result.av;
    load_names(s->av_);
    if (s->net_) {
        s->net_->city.size_class = s->av_.word(kAvCitySizeClass);
        tr::sync_economy(*s->net_, s->av_.state);
    }
    s->sim_ = std::make_unique<sim::Simulation>(s->av_.state, world, sim::Rng{}, rules);
    s->attach_models(tables);
    s->pending_ = std::move(result.events);
    s->name_ = s->av_.name();
    s->scenario_ = scenario;
    s->start_mods();
    if (s->mods_) {
        s->mods_->game_init(s->state(), s->mod_seed());
    }
    OA4_LOG_INFO("app", "new game '{}' (scenario {}) from {}: cash {} units, {}", s->name_, scenario, folder,
                 s->state().cash, s->net_ ? "with transport" : "economy only");
    return s;
}

std::unique_ptr<GameSession> GameSession::load(const fs::path& folder, const world::GameTables* tables,
                                               const sim::RuleOptions& rules, const RulePatchHook& patch,
                                               const GameMods* mods) {
    OA4_LOG_SCOPE("GameSession::load", "folder={} transport={}", folder.string(), tables != nullptr);
    std::unique_ptr<GameSession> s(new GameSession());
    s->set_ = read_set(folder, save::SetKind::save);
    const save::Sidecar* saved = s->set_.sidecar_opt() ? &*s->set_.sidecar_opt() : nullptr;
    if (mods != nullptr) {
        s->mods_ = SessionMods::for_load(*mods, saved);
    } else if (saved != nullptr && !saved->mods.empty()) {
        OA4_LOG_WARN("app", "{}: the game uses {} mod(s), but this session runs without mods; their records are kept",
                     folder.string(), saved->mods.size());
    }
    if (const auto& sc = s->set_.sidecar_opt(); sc && sc->newer_than_supported()) {
        OA4_LOG_WARN("app", "{} was saved by a newer release ({}, save version {}); it may not work correctly",
                     folder.string(), sc->release, sc->version);
    }
    sim::RuleOptions game_rules = rules;
    if (const auto& sc = s->set_.sidecar_opt()) {
        game_rules = save::options_from_json(sc->options);
        if (game_rules != rules) {
            std::string list;
            for (const std::string& o : sim::active_options(game_rules)) {
                list += (list.empty() ? "" : ", ") + o;
            }
            OA4_LOG_INFO("app", "{}: using the rule options stored with the game: {}", folder.string(),
                         list.empty() ? std::string("none (vanilla)") : list);
        }
    }
    if (tables != nullptr) {
        s->setup_transport(*tables);
    }
    s->rules_hash_ = apply_effective_rules(tables, patch, s->mods_.get(), s->net_.get(), game_rules, s->rule_set_);
    if (s->net_) {
        s->net_->rules = game_rules;
    }
    sim::World& world = s->world_ ? static_cast<sim::World&>(*s->world_) : sim::null_world();
    save::LoadHooks hooks;
    if (s->net_) {
        tr::Network* net = s->net_.get();
        hooks.rebuild_city_blocks = [net] { net->city = tr::rebuild_city_blocks(net->map, net->tables); };
    }
    try {
        s->av_ = s->set_.av();
        s->set_.read_network(s->av_.state);
        save::apply_load_rules(s->av_, hooks, true, world, game_rules);
        load_names(s->av_);
    } catch (const std::exception& e) {
        throw SessionError(std::format("{} cannot be loaded: {}", folder.string(), e.what()));
    }
    if (const auto problem = s->av_.state.validate()) {
        throw SessionError(std::format("{} holds an invalid game state: {}", folder.string(), *problem));
    }
    if (s->net_) {
        s->net_->city.size_class = s->av_.word(kAvCitySizeClass);
        tr::sync_economy(*s->net_, s->av_.state);
    }
    sim::Rng rng;
    if (const auto& sc = s->set_.sidecar_opt()) {
        if (const save::Json* r = sc->unknown.find("rng"); r != nullptr && r->is_object()) {
            if (const save::Json* st = r->find("state")) {
                rng.set_state(static_cast<std::uint32_t>(st->as_int(1)));
            }
            if (const save::Json* ac = r->find("actions")) {
                rng.set_action_counter(static_cast<std::int16_t>(ac->as_int(0)));
            }
        }
    }
    s->sim_ = std::make_unique<sim::Simulation>(s->av_.state, world, rng, game_rules);
    s->attach_models(tables);
    s->start_mods();
    if (s->mods_) {
        s->mods_->game_load(s->state(), saved, s->mod_seed());
    }
    if (const auto& sc = s->set_.sidecar_opt(); sc && !sc->rules_hash.empty() && sc->rules_hash != s->rules_hash_) {
        OA4_LOG_WARN("app", "{}: the rules differ from those the game was saved with (hash {} now, {} then)",
                     folder.string(), s->rules_hash_, sc->rules_hash);
    }
    s->name_ = s->av_.name();
    s->scenario_ = s->av_.scenario();
    const sim::GameState& st = s->state();
    OA4_LOG_INFO("app", "loaded '{}' (scenario {}) from {}: {:03}-{:02}-{:02} {:02}:00, cash {} units", s->name_,
                 s->scenario_, folder.string(), st.year, st.month, st.day, st.hour, st.cash);
    return s;
}

void GameSession::attach_models(const world::GameTables* tables) {
    if (net_ && tables != nullptr) {
        city_ = std::make_unique<sim::city::City>(*net_);
        for (const world::DgroupWindow& w : tables->city_windows) {
            city_->tables.load(w.ds, w.bytes);
        }
        // Like the sim run: patched EXE rules into the city tables, then the news memory and building prices.
        if (rule_set_) {
            rule_set_->apply_to(net_->tables, city_->tables);
        }
        city_->init_from_tables();
        city_->rng = &sim_->rng();
        load_subsidiaries(av_, city_->state.subs);
    }
    sim_->attach(net_.get(), city_.get());
}

void GameSession::start_mods() {
    if (!mods_) {
        return;
    }
    const scripting::WorldView world{
        .net = net_.get(), .city = nullptr, .options = &sim_->rules(), .rules = rule_set_ ? &*rule_set_ : nullptr};
    if (sim::ModHooks* hooks = mods_->start_scripts(world)) {
        sim_->set_hooks(hooks);
    }
}

// The seed of the mods' generators at game.init (design 6.3): from the game's generator and the scenario, so the
// same new game gives every mod the same numbers.
std::uint64_t GameSession::mod_seed() const noexcept {
    return (std::uint64_t{sim_->rng().state()} << 32U) | av_.scenario();
}

save::ModComparison GameSession::mod_changes() const {
    return mods_ ? mods_->comparison() : save::ModComparison{};
}

std::vector<scripting::UiMessage> GameSession::take_mod_messages() {
    return mods_ ? mods_->take_messages() : std::vector<scripting::UiMessage>{};
}

std::vector<ModNotice> GameSession::take_mod_notices() {
    return mods_ ? mods_->take_notices() : std::vector<ModNotice>{};
}

void GameSession::set_view(const render::Camera& camera) {
    av_.set_word(kAvWindow0X, static_cast<std::uint16_t>(camera.cell_x));
    av_.set_word(kAvWindow0Y, static_cast<std::uint16_t>(camera.cell_y));
}

void GameSession::sync_set() {
    av_.state = sim_->state();
    store_names(av_);
    if (city_) {
        store_subsidiaries(city_->state.subs, av_);
    }
    set_.set_av(av_, save::AvWriteMode::canonical);
    if (net_) {
        set_.write_network(*net_);
        set_.file(SaveFile::mb) = net_->map.mb;
        set_.file(SaveFile::mr) = u16_le(net_->map.mr);
        set_.file(SaveFile::mh) = net_->map.mh;
        set_.file(SaveFile::ma) = net_->map.ma;
        set_.file(SaveFile::db) = net_->map.db;
        set_.file(SaveFile::dr) = net_->map.dr;
        set_.file(SaveFile::dc) = u16_le(net_->map.dc);
    } else {
        set_.write_network(sim_->state());
    }
    save::Sidecar& sc = set_.sidecar();
    sc.release = std::string{version_string()};
    const sim::RuleOptions& r = sim_->rules();
    sc.options = save::options_to_json(r);
    sc.rules_hash = rules_hash_;
    // The random generator's state (ADR 0006: kept in the sidecar because AV.DAT has no place for it).
    save::Json rng = save::Json::object();
    rng.set("state", save::Json::number(sim_->rng().state()));
    rng.set("actions", save::Json::number(sim_->rng().action_counter()));
    sc.unknown.set("rng", std::move(rng));
    sc.version = std::max(sc.version, save::kSidecarVersion);
    if (mods_) {
        mods_->write(sc, sim_->state());
    }
    // Rule-changing remake extras used in this game (transport.md 3.8.5g): "remake_extras" lists them and marks the
    // game remake-only. A loaded game keeps the list (the sidecar's unknown keys are written back).
    if (city_ && city_->state.build_over_used) {
        save::Json extras = save::Json::array();
        if (const save::Json* old = sc.unknown.find("remake_extras"); old != nullptr && old->is_array()) {
            extras = *old;
        }
        const bool listed = std::ranges::any_of(extras.items(), [](const save::Json& j) {
            return j.kind() == save::Json::Kind::string && j.as_string() == "build_over";
        });
        if (!listed) {
            extras.push_back(save::Json::string("build_over"));
        }
        sc.unknown.set("remake_extras", std::move(extras));
    }
    const save::Json* extras = sc.unknown.find("remake_extras");
    const bool extras_used = extras != nullptr && extras->is_array() && !extras->items().empty();
    if (extras_used) {
        sc.remake_only = true;
    }
    sc.vanilla = r.vanilla() && sc.mods.empty() && !extras_used;
}

save::IoReport GameSession::save(const fs::path& folder) {
    OA4_LOG_SCOPE("GameSession::save", "folder={} ticks={}", folder.string(), ticks_);
    save::IoReport report;
    sync_set();
    set_.write(folder, save::WriteKind::save_folder, report);
    if (report.ok()) {
        const sim::GameState& st = state();
        OA4_LOG_INFO("app", "saved '{}' to {}: {:03}-{:02}-{:02} {:02}:00, cash {} units", name_, folder.string(),
                     st.year, st.month, st.day, st.hour, st.cash);
    } else {
        OA4_LOG_ERROR("app", "saving to {} failed: {}", folder.string(), report.summary());
    }
    return report;
}

sim::Outcome GameSession::tick() {
    ++ticks_;
    return sim_->tick();
}

sim::Events GameSession::take_events() {
    // The windows show the results of the commands they issue directly (execute_now); the rest is only logged.
    (void)sim_->take_results();
    sim::Events out = std::move(pending_);
    pending_.clear();
    for (const sim::Event& e : sim_->take_events()) {
        out.push_back(e);
    }
    if (net_) {
        for (const sim::Event& e : net_->news) {
            out.push_back(e);
        }
        net_->news.clear();
    }
    return out;
}

world::MapData GameSession::map_data() const {
    world::MapFiles f;
    if (net_) {
        f.mb = net_->map.mb;
        f.mr = u16_le(net_->map.mr);
        f.mh = net_->map.mh;
        f.ma = net_->map.ma;
        f.db = net_->map.db;
        f.dr = net_->map.dr;
        f.dc = u16_le(net_->map.dc);
        f.at = net_->at_bytes();
    } else {
        f.mb = set_.file(SaveFile::mb);
        f.mr = set_.file(SaveFile::mr);
        f.mh = set_.file(SaveFile::mh);
        f.ma = set_.file(SaveFile::ma);
        f.db = set_.file(SaveFile::db);
        f.dr = set_.file(SaveFile::dr);
        f.dc = set_.file(SaveFile::dc);
        f.at = set_.file(SaveFile::at);
    }
    f.av = set_.file(SaveFile::av);
    return world::MapData::from_files(std::move(f), name_);
}

render::Camera GameSession::start_camera() const {
    return {.cell_x = av_.word(kAvWindow0X), .cell_y = av_.word(kAvWindow0Y)};
}

int GameSession::satellite_stage() const {
    const int stage = av_.word(kAvSatelliteStage0);
    return stage >= 1 && stage <= 3 ? stage : 3;
}

int GameSession::diagram_vehicle() const {
    const int slot = av_.word(kAvDiagramVehicle);
    if (slot >= kDiagramVehicles) {
        OA4_LOG_WARN("app", "AV 0x131E holds diagram vehicle {}, outside 0..49: train 1 is shown", slot);
        return 0;
    }
    return slot;
}

void GameSession::set_diagram_vehicle(int slot) {
    if (slot < 0 || slot >= kDiagramVehicles) {
        OA4_LOG_ERROR("app", "set_diagram_vehicle: slot {} outside 0..49, not stored", slot);
        return;
    }
    av_.set_word(kAvDiagramVehicle, static_cast<std::uint16_t>(slot));
}

}  // namespace oa4::app
