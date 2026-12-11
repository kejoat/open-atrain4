#include "oa4/app/session.hpp"

#include <algorithm>
#include <atomic>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/app/news_notices.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/core/version.hpp"
#include "oa4/save/catalogue_ext.hpp"
#include "oa4/save/new_game.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/city_world.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/city/subsidiaries.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/sim/rule_set.hpp"
#include "oa4/sim/transport/construction.hpp"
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
    // Classic follows the imported edition: its money scale and rules come with its EXE (#274).
    const sim::Currency currency = sim::currency_of_layout(tables->layout_id);
    auto rule_set = sim::RuleSet::vanilla(&tt, &ct, currency);
    OA4_LOG_INFO("app", "rules of the {} build: money in {}", tables->layout_id, sim::to_string(currency));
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
constexpr std::size_t kAvZoom0 = 0x54;
constexpr std::size_t kAvLevel0 = 0x5C;
constexpr std::size_t kAvSplit = 0x66;
constexpr std::size_t kAvDual = 0x6A;
constexpr std::size_t kAvLastStage0 = 0x70;
constexpr std::size_t kAvSatScroll0 = 0x7C;
constexpr std::size_t kAvEndCodeWord = 0x34;
constexpr std::size_t kAvTowerGroup = 0x00C8;    // DS:0x0FDC
constexpr std::size_t kAvToolVariants = 0x0106;  // DS:0x103C + 2k for k = 10..19
constexpr std::size_t kAvDiagramVehicle = 0x131E;
constexpr int kDiagramVehicles = 50;  // trains 0..29, buses 30..49
constexpr std::size_t kAvCitySizeClass = 0x0E7A;
constexpr std::size_t kAvCompanyName = 0x0E3E;

// The names live in the state for the window commands; AV.DAT keeps the bytes (the 18-year statistics are part of
// the codec's state).
void load_names(save::AvImage& av) {
    sim::GameState& s = av.state;
    std::copy_n(av.raw.begin() + static_cast<std::ptrdiff_t>(save::av::name), s.city_name.size(), s.city_name.begin());
    std::copy_n(av.raw.begin() + static_cast<std::ptrdiff_t>(kAvCompanyName), s.company_name.size(),
                s.company_name.begin());
}

void store_names(save::AvImage& av) {
    const sim::GameState& s = av.state;
    std::copy(s.city_name.begin(), s.city_name.end(), av.raw.begin() + static_cast<std::ptrdiff_t>(save::av::name));
    std::copy(s.company_name.begin(), s.company_name.end(),
              av.raw.begin() + static_cast<std::ptrdiff_t>(kAvCompanyName));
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
constexpr std::size_t kAvScanIndex = 0x0060;
constexpr std::size_t kAvStageIndex = 0x00B0;
constexpr std::size_t kAvFactoryPhase = 0x0126;
constexpr std::size_t kAvAirport = 0x0E82;
constexpr std::size_t kAvPorts = 0x0E84;
constexpr std::size_t kAvMarketTrend = 0x0EA4;
constexpr std::size_t kAvMarketRefIndex = 0x0EA6;
constexpr std::uint16_t kYearOverflowBit = 1U;  // bit 0 of AV 0x0014 belongs to GameState::year_overflow

// The city and market variables of AV.DAT outside the codec's GameState (saves.md 4.2, city-and-market.md 4.1), as
// the sim run reads them: the subsidiary table (counters 0x0194 / 0x0594, cells 0x0994 as y, x bytes, counts per
// category 0x0E14), the scan indexes, the factory phase, airport and ports, the market trend and reference index, the
// outside A-IV holder and the majority flags. The weekly volumes are not saved (they start at 0).
void load_city_av(const save::AvImage& av, sim::city::City& city) {
    sim::city::CityState& c = city.state;
    sim::city::Subsidiaries& subs = c.subs;
    for (std::size_t i = 0; i < sim::city::kSubsidiaries; ++i) {
        subs.counter[i] = av.word(kAvSubCounter + 2 * i);
        subs.last[i] = av.word(kAvSubLast + 2 * i);
        subs.y[i] = av.raw[kAvSubCell + 2 * i];
        subs.x[i] = av.raw[kAvSubCell + 2 * i + 1];
    }
    for (std::size_t k = 0; k < sim::city::kCategories; ++k) {
        subs.count[k] = av.word(kAvSubCount + 2 * k);
    }
    c.scenario = av.scenario();
    c.scan_index = av.word(kAvScanIndex);
    c.stage_index = av.word(kAvStageIndex);
    c.factory_phase = av.word(kAvFactoryPhase);
    c.stats.airport = av.word(kAvAirport);
    if (c.stats.airport != 0) {
        // #363: every further airport has a pair of plane records (AV.DAT keeps the flag at 1).
        c.stats.airport =
            static_cast<std::uint16_t>(c.stats.airport + (av.state.planes.records.size() - sim::kPlaneRecords) / 2);
    }
    c.stats.ports = av.word(kAvPorts);
    c.market.trend = av.word(kAvMarketTrend);
    c.market.ref_index = static_cast<std::int16_t>(av.word(kAvMarketRefIndex));
    c.market.outside_holder = av.word(save::av::outside_holder);
    c.market.majority_a = static_cast<std::uint16_t>(av.word(save::av::flags_a) & ~kYearOverflowBit);
    c.market.majority_b = av.word(save::av::flags_b);
}

void store_city_av(const sim::city::City& city, save::AvImage& av) {
    const sim::city::CityState& c = city.state;
    const sim::city::Subsidiaries& subs = c.subs;
    for (std::size_t i = 0; i < sim::city::kSubsidiaries; ++i) {
        av.set_word(kAvSubCounter + 2 * i, subs.counter[i]);
        av.set_word(kAvSubLast + 2 * i, subs.last[i]);
        av.raw[kAvSubCell + 2 * i] = subs.y[i];
        av.raw[kAvSubCell + 2 * i + 1] = subs.x[i];
    }
    for (std::size_t k = 0; k < sim::city::kCategories; ++k) {
        av.set_word(kAvSubCount + 2 * k, subs.count[k]);
    }
    av.set_word(kAvScanIndex, c.scan_index);
    av.set_word(kAvStageIndex, c.stage_index);
    av.set_word(kAvFactoryPhase, c.factory_phase);
    av.set_word(kAvAirport, std::min<std::uint16_t>(c.stats.airport, 1));  // the original's flag; #363 count: planes
    av.set_word(kAvPorts, c.stats.ports);
    av.set_word(kAvMarketTrend, c.market.trend);
    av.set_word(kAvMarketRefIndex, static_cast<std::uint16_t>(c.market.ref_index));
    av.set_word(save::av::outside_holder, c.market.outside_holder);
    // Bit 0 is written by the codec from GameState::year_overflow.
    av.set_word(save::av::flags_a, static_cast<std::uint16_t>((c.market.majority_a & ~kYearOverflowBit) |
                                                              (av.word(save::av::flags_a) & kYearOverflowBit)));
    av.set_word(save::av::flags_b, c.market.majority_b);
}

// The news memory of a save (saves.md 10): events_reset clears it at the start of every load (countdowns, CJ bit 7,
// pool cooldowns, group counters, flags; the phase and A-IV price it sets are overwritten by AV.DAT), then CI, CE and
// CJ (byte k = event k + 1, CJ including its bits 0..6) overwrite their tables. The pool cooldowns, group counters and
// flags are not saved and stay cleared (quirk: a news bank closure or loan surcharge ends with a save and load). The
// transport model's mirror of news 3 (shown mark = CJ[3] bit 7, its countdown = CE[3]) follows.
void load_news_tables(const save::SaveSet& set, sim::city::City& city, tr::Network* net) {
    sim::GameState scratch;
    sim::city::news_reset(city, scratch);
    sim::city::News& nw = city.state.news;
    const std::vector<std::uint8_t>& ci = set.file(SaveFile::ci);
    const std::vector<std::uint8_t>& ce = set.file(SaveFile::ce);
    const std::vector<std::uint8_t>& cj = set.file(SaveFile::cj);
    const std::size_t n_max = std::min({ci.size(), ce.size(), cj.size(), std::size_t{sim::city::kNewsIds}});
    for (unsigned n = 1; n <= n_max; ++n) {
        nw.ci(n) = ci[n - 1];
        nw.ce(n) = ce[n - 1];
        nw.cj(n) = cj[n - 1];
    }
    if (net != nullptr) {
        net->news3_shown = (nw.cj(3) & 0x80U) != 0;
        net->news3_countdown = nw.ce(3);
    }
    unsigned running = 0;
    for (unsigned n = 1; n <= sim::city::kNewsIds; ++n) {
        running += nw.ci(n) != 0 || nw.ce(n) != 0 ? 1U : 0U;
    }
    OA4_LOG_DEBUG("app", "news memory restored: {} event(s) with a running countdown", running);
}

// The news memory into the save's CI, CE and CJ buffers (saves.md 10).
void store_news_tables(sim::city::City& city, save::SaveSet& set) {
    sim::city::News& nw = city.state.news;
    std::vector<std::uint8_t>& ci = set.file(SaveFile::ci);
    std::vector<std::uint8_t>& ce = set.file(SaveFile::ce);
    std::vector<std::uint8_t>& cj = set.file(SaveFile::cj);
    const std::size_t n_max = std::min({ci.size(), ce.size(), cj.size(), std::size_t{sim::city::kNewsIds}});
    for (unsigned n = 1; n <= n_max; ++n) {
        ci[n - 1] = nw.ci(n);
        ce[n - 1] = nw.ce(n);
        cj[n - 1] = nw.cj(n);
    }
}

// The stock base-price inputs of the player's data, or zeros (prices then move against zero bases) without them.
sim::city::BasePriceSource base_inputs(const sim::city::BasePriceSource* bases) {
    if (bases != nullptr) {
        return *bases;
    }
    OA4_LOG_INFO("app", "no stock base-price inputs (PLT1..3.COL, BASE.DAT); the market moves against zero bases");
    return {};
}

// Reserved building sites in the sidecar's "reservations" (transport.md 3.8.5i, issue #230): one object per site with
// the request that builds it, its level and its footprint cells as [x, y] pairs.
save::Json reservations_to_json(const sim::city::CityState& state) {
    save::Json list = save::Json::array();
    for (const sim::city::Reservation& r : state.reservations) {
        save::Json o = save::Json::object();
        o.set("tool", save::Json::number(r.tool));
        o.set("variant", save::Json::number(r.variant));
        o.set("group", save::Json::number(r.group));
        o.set("storeys", save::Json::number(r.storeys));
        o.set("x", save::Json::number(r.x));
        o.set("ys", save::Json::number(r.ys));
        o.set("view_level", save::Json::number(r.view_level));
        o.set("level", save::Json::number(r.level));
        save::Json cells = save::Json::array();
        for (const tr::Cell c : r.cells) {
            save::Json pair = save::Json::array();
            pair.push_back(save::Json::number(c.x));
            pair.push_back(save::Json::number(c.y));
            cells.push_back(std::move(pair));
        }
        o.set("cells", std::move(cells));
        list.push_back(std::move(o));
    }
    return list;
}

// Reads them back; an entry that is not a valid site (fields missing, cells off the map) is dropped with a warning.
void reservations_from_json(const save::Json& list, sim::city::CityState& state) {
    state.reservations.clear();
    if (!list.is_array()) {
        OA4_LOG_WARN("app", "sidecar 'reservations' is not a list; ignored");
        return;
    }
    const auto number = [](const save::Json& o, std::string_view key, std::int64_t lo,
                           std::int64_t hi) -> std::optional<std::int32_t> {
        const save::Json* v = o.find(key);
        if (v == nullptr || v->kind() != save::Json::Kind::number) {
            return std::nullopt;
        }
        const std::int64_t n = v->as_int(lo - 1);
        return n >= lo && n <= hi ? std::optional<std::int32_t>{static_cast<std::int32_t>(n)} : std::nullopt;
    };
    for (const save::Json& o : list.items()) {
        sim::city::Reservation r;
        const auto tool = o.is_object() ? number(o, "tool", 10, 23) : std::nullopt;
        const auto variant = o.is_object() ? number(o, "variant", 0, 31) : std::nullopt;
        const auto group = o.is_object() ? number(o, "group", 0, 2) : std::nullopt;
        const auto storeys = o.is_object() ? number(o, "storeys", 0, 16) : std::nullopt;
        const auto x = o.is_object() ? number(o, "x", 0, 127) : std::nullopt;
        const auto ys = o.is_object() ? number(o, "ys", -30, 127) : std::nullopt;
        const auto view = o.is_object() ? number(o, "view_level", 0, 15) : std::nullopt;
        const auto level = o.is_object() ? number(o, "level", 0, 15) : std::nullopt;
        const save::Json* cells = o.is_object() ? o.find("cells") : nullptr;
        bool ok = tool && variant && group && storeys && x && ys && view && level && cells != nullptr &&
                  cells->is_array() && !cells->items().empty();
        if (ok) {
            r = {.tool = *tool,
                 .variant = *variant,
                 .group = *group,
                 .storeys = *storeys,
                 .x = *x,
                 .ys = *ys,
                 .view_level = *view,
                 .level = *level};
            for (const save::Json& p : cells->items()) {
                const bool pair = p.is_array() && p.items().size() == 2;
                const std::int64_t cx = pair ? p.items()[0].as_int(-1) : -1;
                const std::int64_t cy = pair ? p.items()[1].as_int(-1) : -1;
                if (cx < 0 || cx > 127 || cy < 0 || cy > 127) {
                    ok = false;
                    break;
                }
                r.cells.push_back({.x = static_cast<int>(cx), .y = static_cast<int>(cy)});
            }
        }
        if (ok) {
            state.reservations.push_back(std::move(r));
        } else {
            OA4_LOG_WARN("app", "sidecar 'reservations': an entry is not a valid site; dropped");
        }
    }
    state.reservations_used = !state.reservations.empty();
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
        info.minute = av.state.sub_tick / 5U > 59U ? 0 : static_cast<std::uint16_t>(av.state.sub_tick / 5U);
        info.name = av.name();
        info.company_value = av.state.capital[sim::fiscal_column(av.state.month)];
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
            info.vanilla = sc.vanilla && !sc.remake_only && sc.mods.empty();
            // M9.16, #195: a remake-only catalogue or piece layer hides the scenario number from the original (AV
            // word 0 = 0).
            if (!info.used) {
                info.scenario = save::hidden_scenario(sc);
                info.used = info.scenario != 0;
            }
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

void GameSession::setup_transport(const world::GameTables& tables, const std::string& origin,
                                  bool unlimited_catalogue) {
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
    // M9.16: a set with the remake-only catalogue extension needs tweak.unlimited_catalogue.
    if (const auto problem = save::load_map_layers(set_, net_->map, unlimited_catalogue)) {
        throw SessionError(std::format("{}: {}", origin, *problem));
    }
    if (!set_.read_network(*net_)) {
        throw SessionError("the transport records have the wrong size (see the log)");
    }
    world_ = std::make_unique<tr::TransportWorld>(*net_);
}

std::unique_ptr<GameSession> GameSession::new_game(const fs::path& folder, unsigned scenario,
                                                   const world::GameTables* tables, const sim::RuleOptions& rules_in,
                                                   const RulePatchHook& patch, const GameMods* mods,
                                                   const sim::city::BasePriceSource* bases, bool first_of_run,
                                                   const save::StartOverrides& start) {
    sim::RuleOptions rules = rules_in;
    OA4_LOG_SCOPE("GameSession::new_game", "folder={} scenario={} transport={}", folder.string(), scenario,
                  tables != nullptr);
    return new_game(read_set(folder, save::SetKind::map), folder.string(), scenario, tables, rules, patch, mods, bases,
                    first_of_run, start);
}

std::unique_ptr<GameSession> GameSession::new_game(save::SaveSet files, const std::string& origin, unsigned scenario,
                                                   const world::GameTables* tables, const sim::RuleOptions& rules_in,
                                                   const RulePatchHook& patch, const GameMods* mods,
                                                   const sim::city::BasePriceSource* bases, bool first_of_run,
                                                   const save::StartOverrides& start) {
    sim::RuleOptions rules = rules_in;
    const std::string& folder = origin;
    std::unique_ptr<GameSession> s(new GameSession());
    s->origin_ = {.from_save = false,
                  .files = files,
                  .origin = origin,
                  .scenario = scenario,
                  .rules = rules_in,
                  .first_of_run = first_of_run,
                  .day_night = bases != nullptr && bases->day_night,
                  .new_game_setup = std::nullopt,
                  .start = start};
    s->set_ = std::move(files);
    if (mods != nullptr) {
        s->mods_ = SessionMods::for_new_game(*mods);
    }
    if (tables != nullptr) {
        s->setup_transport(*tables, folder, rules.tweak.unlimited_catalogue);
    }
    s->rules_hash_ = apply_effective_rules(tables, patch, s->mods_.get(), s->net_.get(), rules, s->rule_set_);
    // The new game's random draws (subsidiary list, first prices, volume step; economy.md 12) come from the generator
    // the simulation then continues with. Its nominal clock starts at 0 like the original's BIOS term at program start.
    sim::Rng rng{1, sim::kGameTermSource};
    if (s->net_ && tables != nullptr) {
        s->net_->rules = rules;  // the city rules read the options and parameters there
        save::AvImage map_av;
        try {
            map_av = s->set_.av();
        } catch (const std::exception& e) {
            throw SessionError(std::format("new game on {} (scenario {}) failed: {}", folder, scenario, e.what()));
        }
        s->setup_city(*tables, map_av, bases, rng);
        // A new game reads the map after events_reset (economy.md 12 step 1): the news memory starts cleared; the
        // scenario's outside holder and the cleared majority flags follow in the set-up.
        sim::GameState scratch;
        sim::city::news_reset(*s->city_, scratch);
        s->city_->state.scenario = static_cast<std::uint16_t>(scenario);
        s->city_->state.market.majority_a = 0;
        s->city_->state.market.majority_b = 0;
    }
    save::LoadHooks hooks = s->load_hooks();
    if (first_of_run && s->city_) {
        // DS:0x255A = 1 (the first new game after the program start): news 0x38 after the map is read and the city
        // rebuilt, before the start values and the first prices (economy.md 12 step 2; verified in DOSBox). Its
        // effect sets the A-IV price to 2000 and the economy phase to 1.
        // Before the news: the secretary's greeting, copied into the message buffer by 403b:04d6 whether messages are
        // on or not; its 76 bytes on the German CD run into the tool area and the first subsidiaries' x (issue #160),
        // before the market list of step 4 compares the owned cells.
        sim::city::City* city = s->city_.get();
        std::string greeting = world::dgroup_text(tables->text_windows, kIntroText).value_or(std::string{});
        hooks.after_load = [after = hooks.after_load, city, rules, greeting](sim::GameState& state) {
            if (after) {
                after(state);
            }
            if (greeting.empty()) {
                OA4_LOG_DEBUG("app", "no greeting text DS:{:#06x} in the executable tables", kIntroText);
            } else {
                (void)sim::city::write_message_buffer(*city, greeting, rules);
            }
            const unsigned fired = sim::city::news_event(*city, state, 0x38);
            OA4_LOG_INFO("app", "first new game after the start: news 0x38 {}", fired != 0 ? "fired" : "cancelled");
        };
    }
    save::NewGameResult result;
    try {
        result = save::start_new_game(s->set_, scenario, s->world(), hooks, rules, start);
    } catch (const std::exception& e) {
        throw SessionError(std::format("new game on {} (scenario {}) failed: {}", folder, scenario, e.what()));
    }
    s->av_ = result.av;
    load_names(s->av_);
    if (s->net_) {
        if (!s->city_) {
            s->net_->city.size_class = s->av_.word(kAvCitySizeClass);
        }
        tr::sync_economy(*s->net_, s->av_.state);
    }
    s->sim_ = std::make_unique<sim::Simulation>(s->av_.state, s->world(), rng, rules);
    s->attach_models();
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
                                               const GameMods* mods, const sim::city::BasePriceSource* bases) {
    return load(read_set(folder, save::SetKind::save), folder.string(), tables, rules, patch, mods, bases);
}

std::unique_ptr<GameSession> GameSession::load(save::SaveSet files, const std::string& origin,
                                               const world::GameTables* tables, const sim::RuleOptions& rules,
                                               const RulePatchHook& patch, const GameMods* mods,
                                               const sim::city::BasePriceSource* bases) {
    OA4_LOG_SCOPE("GameSession::load", "folder={} transport={}", origin, tables != nullptr);
    std::unique_ptr<GameSession> s(new GameSession());
    s->origin_ = {.from_save = true,
                  .files = files,
                  .origin = origin,
                  .scenario = 0,
                  .rules = rules,
                  .first_of_run = false,
                  .day_night = bases != nullptr && bases->day_night,
                  .new_game_setup = std::nullopt};
    s->set_ = std::move(files);
    const save::Sidecar* saved = s->set_.sidecar_opt() ? &*s->set_.sidecar_opt() : nullptr;
    if (mods != nullptr) {
        s->mods_ = SessionMods::for_load(*mods, saved);
    } else if (saved != nullptr && !saved->mods.empty()) {
        OA4_LOG_WARN("app", "{}: the game uses {} mod(s), but this session runs without mods; their records are kept",
                     origin, saved->mods.size());
    }
    if (const auto& sc = s->set_.sidecar_opt(); sc && sc->newer_than_supported()) {
        OA4_LOG_WARN("app", "{} was saved by a newer release ({}, save version {}); it may not work correctly", origin,
                     sc->release, sc->version);
    }
    sim::RuleOptions game_rules = rules;
    if (const auto& sc = s->set_.sidecar_opt()) {
        game_rules = save::options_from_json(sc->options);
        if (game_rules != rules) {
            std::string list;
            for (const std::string& o : sim::active_options(game_rules)) {
                list += (list.empty() ? "" : ", ") + o;
            }
            OA4_LOG_INFO("app", "{}: using the rule options stored with the game: {}", origin,
                         list.empty() ? std::string("none (vanilla)") : list);
        }
        const save::Json* extra_buses = sc->unknown.find(save::kExtraBusesKey);
        const save::Json* extra_vehicles = extra_buses != nullptr ? extra_buses->find("vehicles") : nullptr;
        if (!game_rules.tweak.more_buses && extra_vehicles != nullptr && !extra_vehicles->items().empty()) {
            // #390: a save that holds buses 21..30 (e.g. a map editor export) needs the rule; without it they are
            // dropped.
            game_rules.tweak.more_buses = true;
            OA4_LOG_INFO("app", "{}: the save holds buses 21..30; tweak.more_buses is turned on", origin);
        }
        if (save::options_had_retired_cash_cap(sc->options)) {
            // #213: the 21 bn cap is gone; a game that held more than the original cap keeps it with 64-bit cash.
            const sim::GameState saved_state = s->set_.av().state;
            const std::int64_t cap = game_rules.params.cash_max;
            const bool over = saved_state.cash > cap || saved_state.min_cash > cap ||
                              std::ranges::any_of(saved_state.cash_hist, [cap](const auto& row) {
                                  return std::ranges::any_of(row, [cap](std::int64_t v) { return v > cap; });
                              });
            if (over && !game_rules.tweak.cash_64bit) {
                game_rules.tweak.cash_64bit = true;
                OA4_LOG_INFO("app",
                             "{}: the retired option tweak.higher_cash_cap was on and the cash exceeds the "
                             "original cap; tweak.cash_64bit is turned on instead",
                             origin);
            } else {
                OA4_LOG_DEBUG("app", "{}: the retired option tweak.higher_cash_cap is ignored", origin);
            }
        }
    }
    if (tables != nullptr) {
        s->setup_transport(*tables, origin, game_rules.tweak.unlimited_catalogue);
    }
    s->rules_hash_ = apply_effective_rules(tables, patch, s->mods_.get(), s->net_.get(), game_rules, s->rule_set_);
    if (s->net_) {
        s->net_->rules = game_rules;
    }
    sim::Rng rng{1, sim::kGameTermSource};
    bool have_ticks = false;
    if (const auto& sc = s->set_.sidecar_opt()) {
        if (const save::Json* log = sc->unknown.find("message_log"); log != nullptr) {
            s->message_log_.from_json(*log);  // #262: a save without the key starts with an empty log
        }
        if (const save::Json* r = sc->unknown.find("rng"); r != nullptr && r->is_object()) {
            if (const save::Json* st = r->find("state")) {
                rng.set_state(static_cast<std::uint32_t>(st->as_int(1)));
            }
            if (const save::Json* ac = r->find("actions")) {
                rng.set_action_counter(static_cast<std::int16_t>(ac->as_int(0)));
            }
            if (const save::Json* t = r->find("ticks")) {
                rng.set_session_ticks(static_cast<std::uint64_t>(std::max<std::int64_t>(t->as_int(0), 0)));
                have_ticks = true;
            }
        }
    }
    if (!have_ticks) {
        // A vanilla save or one from an older release: the nominal clock starts at 0, like the original's BIOS term
        // after a program start (rng.md "Nominal clock").
        OA4_LOG_INFO("app", "{}: no random clock in the save; the nominal clock starts at 0", origin);
    }
    if (const auto& sc = s->set_.sidecar_opt()) {
        if (const save::Json* h = sc->unknown.find(kInsightsKey); h != nullptr) {
            s->insights_ = Insights::from_json(*h);
        }
    }
    try {
        s->av_ = s->set_.av();
        if (s->net_ && tables != nullptr) {
            s->setup_city(*tables, s->av_, bases, rng);
            load_news_tables(s->set_, *s->city_, s->net_.get());
            if (const auto& sc = s->set_.sidecar_opt()) {
                if (const save::Json* list = sc->unknown.find("reservations"); list != nullptr) {
                    reservations_from_json(*list, s->city_->state);
                }
            }
        }
        s->set_.read_network(s->av_.state);
        save::apply_load_rules(s->av_, s->load_hooks(), true, s->world(), game_rules);
        load_names(s->av_);
    } catch (const SessionError&) {
        throw;
    } catch (const std::exception& e) {
        throw SessionError(std::format("{} cannot be loaded: {}", origin, e.what()));
    }
    if (const auto problem = s->av_.state.validate()) {
        throw SessionError(std::format("{} holds an invalid game state: {}", origin, *problem));
    }
    if (s->net_) {
        if (!s->city_) {
            s->net_->city.size_class = s->av_.word(kAvCitySizeClass);
        }
        tr::sync_economy(*s->net_, s->av_.state);
    }
    if (s->city_) {
        sim::city::stock_on_load(*s->city_);  // saves.md 2.6: the (unsaved) weekly volumes / scenario divisor
    }
    s->sim_ = std::make_unique<sim::Simulation>(s->av_.state, s->world(), rng, game_rules);
    s->attach_models();
    s->start_mods();
    if (s->mods_) {
        s->mods_->game_load(s->state(), saved, s->mod_seed());
    }
    if (const auto& sc = s->set_.sidecar_opt(); sc && !sc->rules_hash.empty() && sc->rules_hash != s->rules_hash_) {
        OA4_LOG_WARN("app", "{}: the rules differ from those the game was saved with (hash {} now, {} then)", origin,
                     s->rules_hash_, sc->rules_hash);
    }
    s->name_ = s->av_.name();
    s->scenario_ = s->av_.scenario();
    const sim::GameState& st = s->state();
    OA4_LOG_INFO("app", "loaded '{}' (scenario {}) from {}: {:03}-{:02}-{:02} {:02}:00, cash {} units", s->name_,
                 s->scenario_, origin, st.year, st.month, st.day, st.hour, st.cash);
    return s;
}

void GameSession::setup_city(const world::GameTables& tables, const save::AvImage& av,
                             const sim::city::BasePriceSource* bases, sim::Rng& rng) {
    city_ = std::make_unique<sim::city::City>(*net_);
    for (const world::DgroupWindow& w : tables.city_windows) {
        city_->tables.load(w.ds, w.bytes);
    }
    // Like the sim run: patched EXE rules into the city tables, then the news memory and building prices.
    if (rule_set_) {
        rule_set_->apply_to(net_->tables, city_->tables);
    }
    city_->init_from_tables();
    city_->bases = base_inputs(bases);
    city_->rng = &rng;
    load_city_av(av, *city_);
    city_world_ = std::make_unique<sim::city::CityWorld>(*city_, *world_);
}

sim::World& GameSession::world() noexcept {
    if (city_world_) {
        return *city_world_;
    }
    return world_ ? static_cast<sim::World&>(*world_) : sim::null_world();
}

save::LoadHooks GameSession::load_hooks() {
    save::LoadHooks hooks;
    if (!net_) {
        return hooks;
    }
    tr::Network* net = net_.get();
    hooks.rebuild_city_blocks = [net] { net->city = tr::rebuild_city_blocks(net->map, net->tables); };
    if (city_) {
        // The original's load rebuilds the city statistics and track length from the map (city-and-market.md 1.9);
        // the new game's daily run already sees them and the stations, like the sim run's set-up.
        sim::city::City* city = city_.get();
        hooks.after_load = [net, city](sim::GameState& state) {
            sim::city::rebuild_on_load(*city, state);
            tr::sync_economy(*net, state);
        };
    }
    return hooks;
}

void GameSession::attach_models() {
    if (city_) {
        city_->rng = &sim_->rng();
        city_world_->bind_state(sim_->state());  // the valuation hooks read the running state from now on
    }
    sim_->attach(net_.get(), city_.get());
}

void GameSession::set_day_night(bool on) noexcept {
    if (city_) {
        city_->bases.day_night = on;
    }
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
    // ui scripts change the game only through player commands, run at step 6 of the next tick like a click.
    mods_->start_ui(
        [this](std::string_view mod, const sim::cmd::Command& command) {
            // Bounded per tick (security re-review R2): ui calls may each issue 64 commands, but the queue of the
            // next tick must not grow without limit. Drops are logged once per tick.
            if (sim_->ticks() != mod_command_tick_) {
                mod_command_tick_ = sim_->ticks();
                mod_commands_in_tick_ = 0;
            }
            if (mod_commands_in_tick_ >= kMaxModCommandsPerTick) {
                if (mod_commands_in_tick_++ == kMaxModCommandsPerTick) {
                    OA4_LOG_WARN("mods",
                                 "more than {} player commands from mods before tick {}; mod '{}' and later "
                                 "ones are dropped until the tick runs",
                                 kMaxModCommandsPerTick, sim_->ticks() + 1, mod);
                }
                return;
            }
            ++mod_commands_in_tick_;
            OA4_LOG_DEBUG("mods", "player command of mod '{}' (ui): {}", mod, sim::cmd::to_string(command));
            sim_->submit(command);
        },
        world);
}

void GameSession::notify_mod_ui(scripting::UiEvent event, std::string_view name) {
    if (mods_) {
        mods_->notify_ui(event, name, sim_->state());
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

std::vector<scripting::UiDialog> GameSession::take_mod_dialogs() {
    return mods_ ? mods_->take_dialogs() : std::vector<scripting::UiDialog>{};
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
        store_city_av(*city_, av_);
        av_.set_word(kAvCitySizeClass, net_->city.size_class);
    }
    set_.set_av(av_, save::AvWriteMode::canonical);
    if (city_) {
        store_news_tables(*city_, set_);
    }
    if (net_) {
        set_.write_network(*net_);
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
    // Game ticks of the nominal clock (ADR 0014 amendment): a loaded game continues the same time term.
    rng.set("ticks", save::Json::number(static_cast<std::int64_t>(sim_->rng().session_ticks())));
    sc.unknown.set("rng", std::move(rng));
    // Ledgers and monthly history of the lists and graphs (#264): the original knows nothing of them.
    if (!insights_.empty()) {
        sc.unknown.set(std::string{kInsightsKey}, insights_.to_json());
    }
    sc.version = std::max(sc.version, save::kSidecarVersion);
    // The message log (#262): only while it holds entries, so a Classic game's sidecar is as before.
    if (save::Json log = message_log_.to_json(); log.is_array()) {
        sc.unknown.set("message_log", std::move(log));
    } else {
        static_cast<void>(sc.unknown.erase("message_log"));
    }
    if (mods_) {
        mods_->write(sc, sim_->state());
    }
    // Rule-changing remake extras used in this game (transport.md 3.8.5g, 4.5a, super-projects.md 12): "remake_extras"
    // lists them and marks the game remake-only. A loaded game keeps the list (the sidecar's unknown keys are written
    // back).
    const auto list_extra = [&sc](std::string_view id) {
        save::Json extras = save::Json::array();
        if (const save::Json* old = sc.unknown.find("remake_extras"); old != nullptr && old->is_array()) {
            extras = *old;
        }
        const bool listed = std::ranges::any_of(extras.items(), [id](const save::Json& j) {
            return j.kind() == save::Json::Kind::string && j.as_string() == id;
        });
        if (!listed) {
            extras.push_back(save::Json::string(std::string{id}));
        }
        sc.unknown.set("remake_extras", std::move(extras));
    };
    if (city_ && city_->state.build_over_used) {
        list_extra("build_over");
    }
    if (city_ && city_->state.sp_build_over_used) {
        list_extra("sp_build_over");
    }
    if (city_ && city_->state.demolish_used) {
        list_extra("demolish");
    }
    if (city_) {
        // Reserved building sites (#230): the original knows nothing of them, so the sidecar holds them and the game
        // counts as remake-only once one was made.
        if (!city_->state.reservations.empty() || sc.unknown.find("reservations") != nullptr) {
            sc.unknown.set("reservations", reservations_to_json(city_->state));
        }
        if (city_->state.reservations_used || !city_->state.reservations.empty()) {
            list_extra("reservations");
        }
        if (city_->state.demolish_town_used) {
            list_extra("demolish_town");  // #191: a town house, field or building nobody owns demolished
        }
        // #363: more ports or airports than the original allows (their ships and planes only the sidecar knows).
        if (sim::city::ports_over_limit(*city_, sim_->state())) {
            list_extra("more_ports");
        }
        if (sim::city::airports_over_limit(*city_)) {
            list_extra("more_airports");
        }
    }
    if (net_ && net_->extra_buses_used()) {
        list_extra("more_buses");  // #377: buses 21..30, whose records only the sidecar knows
    }
    if (net_ && net_->player_portals_used) {
        list_extra("player_portals");  // #133: a portal built or removed by the player
    }
    if (net_ && net_->monorail_station_track_used) {
        list_extra("monorail_station_track");  // #199: S-Bahn track on a station track other than platform 5
    }
    const save::Json* extras = sc.unknown.find("remake_extras");
    const bool extras_used = extras != nullptr && extras->is_array() && !extras->items().empty();
    if (extras_used) {
        sc.remake_only = true;
    }
    // #416: a map's own start cash or date is a remake-only start; Classic refuses such a save.
    const bool start_used = origin_.start.cash.has_value() || origin_.start.date.has_value();
    if (start_used) {
        sc.remake_only = true;
    }
    sc.vanilla = r.vanilla() && sc.mods.empty() && !extras_used && !start_used;
    if (net_) {
        // The layers last: a map beyond 511 stacks marks the sidecar remake-only (catalogue_ext.hpp, M9.16).
        save::store_map_layers(net_->map, set_);
    }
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
    const sim::Outcome outcome = sim_->tick();
    if (sim_->rules().modern_construction) {           // the Modern run only; Classic keeps no extra bookkeeping
        insights_.observe(sim_->state(), net_.get());  // read-only: lists and history (#264)
        if (ticks_ % kReplayCheckpointTicks == 0) {
            checkpoints_.push_back({.tick = ticks_, .hash = state_hash().substr(0, 16)});  // replay recording (#266)
        }
    }
    return outcome;
}

std::string GameSession::state_hash() {
    sync_set();
    Sha256 h;
    // AV.DAT without the words the UI keeps there (cameras, zoom, tool variants, diagram vehicle): they change with
    // the player's view, not with the game, and a replay has another view.
    save::AvImage av = av_;
    for (const auto& [from, to] :
         {std::pair<std::size_t, std::size_t>{0x3E, 0x84}, {0xC8, 0xCA}, {0x106, 0x11A}, {0x131E, 0x1320}}) {
        std::fill(av.raw.begin() + static_cast<std::ptrdiff_t>(from), av.raw.begin() + static_cast<std::ptrdiff_t>(to),
                  std::uint8_t{0});
    }
    h.update(save::encode_av(av, save::AvWriteMode::canonical));
    for (const save::FileSpec& f : save::file_specs()) {
        if (f.id != SaveFile::av) {
            h.update(set_.file(f.id));
        }
    }
    // The ship and plane records beyond the original's tables live only in the sidecar (#363).
    if (const save::Json* limits = set_.sidecar().unknown.find(save::kCountLimitsKey)) {
        h.update(limits->dump(false));
    }
    // So do the buses 21..30 and their per-bus fields (#377).
    if (const save::Json* buses = set_.sidecar().unknown.find(save::kExtraBusesKey)) {
        h.update(buses->dump(false));
    }
    const std::string rng = std::format("rng {} {} {} ticks {}", sim_->rng().state(), sim_->rng().action_counter(),
                                        sim_->rng().session_ticks(), sim_->ticks());
    h.update(rng);
    return to_hex(h.finish());
}

void GameSession::mark_loaded_before_first_game(bool on) {
    sim_->state().new_game_setup = on;
    origin_.new_game_setup = on;
}

void GameSession::message_text(std::string_view text) {
    if (city_) {
        (void)sim::city::write_message_buffer(*city_, text, sim_->rules());
    }
}

sim::cmd::Result GameSession::change_rule(const sim::OptionInfo& info, std::int32_t value) {
    const sim::cmd::SetRule command = sim::cmd::make_set_rule(info.id, value);
    const sim::cmd::Result r = sim_->execute_now(command);
    if (!r.ok()) {
        OA4_LOG_WARN("app", "rule option {} = {} refused in the running game: {} (lock {})", info.id, value,
                     sim::cmd::reason_name(r.reason),
                     sim::cmd::rule_lock_name(static_cast<sim::cmd::RuleLock>(r.code)));
        return r;
    }
    if (rule_set_) {
        rules_hash_ = rule_set_->hash(sim_->rules());
    }
    const std::vector<std::string> active = sim::active_options(sim_->rules());
    OA4_LOG_INFO("app", "rule option {} = {} in the running game (tick {}): {} active, rules hash {}", info.id, value,
                 sim_->ticks(), active.size(), rules_hash_);
    return r;
}

sim::Events GameSession::take_events() {
    // The windows show the results of the commands they issue directly (execute_now); the rest is only logged.
    (void)sim_->take_results();
    sim::Events out = std::move(pending_);
    pending_.clear();
    for (const sim::Event& e : sim_->take_events()) {
        out.push_back(e);
    }
    if (city_) {  // news, broker messages, takeover warnings (and the transport news CityWorld passes on)
        for (const sim::Event& e : city_->take_events()) {
            out.push_back(e);
        }
    }
    if (net_) {
        for (const sim::Event& e : net_->news) {
            out.push_back(e);
        }
        net_->news.clear();
    }
    return out;
}

world::MapData network_map_data(const tr::Network& net, std::vector<std::uint8_t> av, const std::string& origin) {
    // #312: the far platform of an expanded country station shows the mirrored building; the picture only, on a copy.
    const std::vector<tr::MirroredStationCell> mirror = tr::country_station_mirror(net);
    std::optional<tr::MapLayers> shown;
    if (!mirror.empty()) {
        shown = net.map;
        for (const tr::MirroredStationCell& c : mirror) {
            if (c.sprite != 0xFF) {
                (void)shown->set_cell_sprite(c.x, c.y, c.level, c.sprite);
            }
            if (c.piece >= 0) {
                (void)shown->set_track_sprite(c.x, c.y, c.level, static_cast<std::uint8_t>(c.piece));
            }
        }
    }
    const tr::MapLayers& map = shown ? *shown : net.map;
    world::MapFiles f;
    f.mb = map.mb;
    f.mr = u16_le(map.mr);
    f.mh = map.mh;
    f.ma = map.ma;
    f.db = map.db;
    f.dr = map.dr;
    f.dc = u16_le(map.dc);
    f.at = net.at_bytes();
    if (net.extra_buses_used()) {  // #377: buses 21..30 are drawn after the AT records
        for (unsigned slot = tr::kFirstExtraBusSlot; slot < tr::kAllSlots; ++slot) {
            const auto b = net.vehicles[slot].to_bytes();
            f.at_extra.insert(f.at_extra.end(), b.begin(), b.end());
        }
    }
    if (map.extended()) {
        f.mx = map.mx;  // DB above holds the rows >= 512 too
    }
    f.pieces = map.pieces;  // #195: the pieces of freely placed buildings
    f.av = std::move(av);
    return world::MapData::from_files(std::move(f), origin);
}

GameSession::MapAfter GameSession::preview_map(const sim::cmd::Command& command, bool free) {
    MapAfter out;
    out.result = sim_->preview(command, free, [&](const sim::cmd::Target& after) {
        if (after.net == nullptr) {
            return;
        }
        try {
            out.after = network_map_data(*after.net, set_.file(SaveFile::av), name_);
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "preview of {}: map of the copy not readable ({})", sim::cmd::to_string(command),
                          e.what());
        }
    });
    return out;
}

std::optional<world::MapData> GameSession::preview_network(const std::function<void(tr::Network&)>& change) const {
    if (!net_) {
        return std::nullopt;
    }
    tr::Network copy = *net_;
    change(copy);
    try {
        return network_map_data(copy, set_.file(SaveFile::av), name_);
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("app", "network preview: map of the copy not readable ({})", e.what());
        return std::nullopt;
    }
}

world::MapData GameSession::map_data() const {
    if (net_) {
        return network_map_data(*net_, set_.file(SaveFile::av), name_);
    }
    world::MapFiles f;
    f.mb = set_.file(SaveFile::mb);
    f.mr = set_.file(SaveFile::mr);
    f.mh = set_.file(SaveFile::mh);
    f.ma = set_.file(SaveFile::ma);
    f.db = set_.file(SaveFile::db);
    f.dr = set_.file(SaveFile::dr);
    f.dc = set_.file(SaveFile::dc);
    f.at = set_.file(SaveFile::at);
    f.av = set_.file(SaveFile::av);
    return world::MapData::from_files(std::move(f), name_);
}

render::Camera GameSession::start_camera() const {
    return {.cell_x = av_.word(kAvWindow0X), .cell_y = av_.word(kAvWindow0Y)};
}

GameSession::MapWindows GameSession::map_windows() const {
    MapWindows m;
    const auto word = [this](std::size_t at) { return static_cast<std::int16_t>(av_.word(at)); };
    for (std::size_t w = 0; w < m.views.size(); ++w) {
        MapWindowView& v = m.views[w];
        v.camera = {.cell_x = word(kAvWindow0X + 2 * w), .cell_y = word(kAvWindow0Y + 2 * w)};
        const int zoom = word(kAvZoom0 + 2 * w);
        v.zoom = zoom == 2 ? 2 : 1;
        if (zoom != 1 && zoom != 2) {
            OA4_LOG_WARN("app", "AV zoom of map window {} is {}, read as 1", w, zoom);
        }
        // A zoom of 0 is no state the original runs in (R6003): such a block (synthetic data) reads as a new game's.
        const int level = word(kAvLevel0 + 2 * w);
        v.level = (zoom == 1 || zoom == 2) && level >= 0 && level <= 15 ? level : 15;
        const int stage = word(kAvSatelliteStage0 + 2 * w);
        v.stage = stage >= 1 && stage <= 3 ? stage : (w == 0 ? 3 : 1);
        const int last = word(kAvLastStage0 + 2 * w);
        v.last_stage = last >= 1 && last <= 3 ? last : v.stage;
        v.sat_scroll = std::clamp<int>(word(kAvSatScroll0 + 2 * w), 0, 127);
    }
    m.dual = word(kAvDual) != 0;
    const std::int32_t split = word(kAvSplit);
    m.split = split >= kSplitMin && split <= kSplitMax ? split : kDefaultSplit;
    return m;
}

void GameSession::set_map_windows(const MapWindows& m) {
    const auto set = [this](std::size_t at, int v) { av_.set_word(at, static_cast<std::uint16_t>(v)); };
    for (std::size_t w = 0; w < m.views.size(); ++w) {
        const MapWindowView& v = m.views[w];
        if (w == 1) {
            set(kAvWindow0X + 2, v.camera.cell_x);
            set(kAvWindow0Y + 2, v.camera.cell_y);
        }
        set(kAvZoom0 + 2 * w, v.zoom);
        set(kAvLevel0 + 2 * w, v.level);
        set(kAvSatelliteStage0 + 2 * w, v.stage);
        set(kAvLastStage0 + 2 * w, v.last_stage);
        set(kAvSatScroll0 + 2 * w, v.sat_scroll);
    }
    set(kAvDual, m.dual ? 1 : 0);
    set(kAvSplit, m.split);
}

GameSession::ToolChoices GameSession::tool_choices() const {
    // Variants per tool 10..19 (ui.md 16.2: 2, 4, 9, 6, 5, 8, 3, 9 pictures, five office rows, land: none).
    static constexpr std::array<int, 10> kCounts{2, 4, 9, 6, 5, 8, 3, 9, 5, 1};
    ToolChoices c;
    for (std::size_t i = 0; i < c.variants.size(); ++i) {
        const int v = static_cast<std::int16_t>(av_.word(kAvToolVariants + 2 * i));
        if (v < 0 || v >= kCounts[i]) {
            OA4_LOG_WARN("app", "AV {:#06x}: variant {} of tool {} is outside 0..{}, read as 0",
                         kAvToolVariants + 2 * i, v, 10 + i, kCounts[i] - 1);
        }
        c.variants[i] = v >= 0 && v < kCounts[i] ? v : 0;
    }
    const int group = static_cast<std::int16_t>(av_.word(kAvTowerGroup));
    c.tower_group = group >= 0 && group <= 2 ? group : 0;
    return c;
}

void GameSession::set_tool_choices(const ToolChoices& c) {
    for (std::size_t i = 0; i < c.variants.size(); ++i) {
        av_.set_word(kAvToolVariants + 2 * i, static_cast<std::uint16_t>(c.variants[i]));
    }
    av_.set_word(kAvTowerGroup, static_cast<std::uint16_t>(c.tower_group));
}

std::uint16_t GameSession::end_code_word() const {
    return av_.word(kAvEndCodeWord);
}

int GameSession::satellite_stage() const {
    const int stage = av_.word(kAvSatelliteStage0);
    return stage >= 1 && stage <= 3 ? stage : 3;
}

int GameSession::diagram_vehicle() const {
    if (net_ && net_->extra_buses.diagram_vehicle != 0) {
        return net_->extra_buses.diagram_vehicle;
    }
    const int slot = av_.word(kAvDiagramVehicle);
    if (slot >= kDiagramVehicles) {
        OA4_LOG_WARN("app", "AV 0x131E holds diagram vehicle {}, outside 0..49: train 1 is shown", slot);
        return 0;
    }
    return slot;
}

void GameSession::set_diagram_vehicle(int slot) {
    // Buses 21..30 (#377): the original's word would name a record past its table; the transport model keeps them
    // (sidecar "extra_buses", #383) and the AV word keeps the last original vehicle.
    if (slot >= 0 && sim::transport::is_extra_bus_slot(static_cast<unsigned>(slot)) && net_) {
        net_->extra_buses.diagram_vehicle = static_cast<std::uint8_t>(slot);
        return;
    }
    if (slot < 0 || slot >= kDiagramVehicles) {
        OA4_LOG_ERROR("app", "set_diagram_vehicle: slot {} outside 0..49, not stored", slot);
        return;
    }
    if (net_) {
        net_->extra_buses.diagram_vehicle = 0;
    }
    av_.set_word(kAvDiagramVehicle, static_cast<std::uint16_t>(slot));
}

}  // namespace oa4::app
