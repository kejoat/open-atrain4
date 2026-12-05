#include "oa4/editor/scenario.hpp"

#include <algorithm>
#include <format>
#include <limits>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/sim/simulation.hpp"
#include "oa4/sim/transport/transport_world.hpp"

namespace oa4::editor {
namespace {

constexpr std::int64_t kMaxCash = 2'000'000'000;
constexpr std::string_view kMarker = "dosbox_ignores";

void note(std::vector<std::string>* problems, std::string message) {
    OA4_LOG_WARN("editor.scenario", "{}", message);
    if (problems != nullptr) {
        problems->push_back(std::move(message));
    }
}

}  // namespace

ScenarioOptions scenario_options_from_json(const save::Json& map_info, std::vector<std::string>* problems) {
    ScenarioOptions out;
    if (const save::Json* r = map_info.find("remake_only"); r != nullptr && r->is_object()) {
        if (const save::Json* v = r->find("start_cash"); v != nullptr) {
            constexpr std::int64_t kBad = std::numeric_limits<std::int64_t>::min();
            const std::int64_t cash = v->kind() == save::Json::Kind::number ? v->as_int(kBad) : kBad;
            if (cash < 0 || cash > kMaxCash) {
                note(problems, "remake_only.start_cash is not a number in 0..2000000000; ignored");
            } else {
                out.start_cash = static_cast<std::int32_t>(cash);
            }
        }
        if (const save::Json* d = r->find("start_date"); d != nullptr) {
            std::array<unsigned, 3> date{};
            bool good = d->is_object();
            const std::array<std::string_view, 3> keys{"year", "month", "day"};
            for (std::size_t k = 0; good && k < 3; ++k) {
                const save::Json* f = d->find(keys[k]);
                constexpr std::int64_t kBad = std::numeric_limits<std::int64_t>::min();
                const std::int64_t n = f != nullptr && f->kind() == save::Json::Kind::number ? f->as_int(kBad) : kBad;
                good = n >= 0 && n <= 65535;
                date[k] = good ? static_cast<unsigned>(n) : 0;
            }
            if (good) {
                out.start_date = date;
            } else {
                note(problems, "remake_only.start_date needs integer year, month and day; ignored");
            }
        }
    }
    if (const save::Json* d = map_info.find("description"); d != nullptr && d->is_object()) {
        if (const save::Json* v = d->find("de"); v != nullptr && v->kind() == save::Json::Kind::string) {
            out.description_de = v->as_string();
        }
        if (const save::Json* v = d->find("en"); v != nullptr && v->kind() == save::Json::Kind::string) {
            out.description_en = v->as_string();
        }
    }
    return out;
}

save::Json scenario_options_to_json(save::Json map_info, const ScenarioOptions& options) {
    // Rebuild without the two keys so their position stays stable for the rest of the object.
    save::Json out = save::Json::object();
    for (std::size_t k = 0; k < map_info.keys().size(); ++k) {
        const std::string& key = map_info.keys()[k];
        if (key != "remake_only" && key != "description") {
            out.set(key, map_info.items()[k]);
        }
    }
    if (options.start_cash || options.start_date) {
        save::Json r = save::Json::object();
        if (options.start_cash) {
            r.set("start_cash", save::Json::number(*options.start_cash));
        }
        if (options.start_date) {
            save::Json d = save::Json::object();
            d.set("year", save::Json::number((*options.start_date)[0]));
            d.set("month", save::Json::number((*options.start_date)[1]));
            d.set("day", save::Json::number((*options.start_date)[2]));
            r.set("start_date", std::move(d));
        }
        r.set(std::string{kMarker}, save::Json::boolean(true));
        out.set("remake_only", std::move(r));
    }
    if (!options.description_de.empty() || !options.description_en.empty()) {
        save::Json d = save::Json::object();
        d.set("de", save::Json::string(options.description_de));
        d.set("en", save::Json::string(options.description_en));
        d.set(std::string{kMarker}, save::Json::boolean(true));
        out.set("description", std::move(d));
    }
    return out;
}

std::optional<std::string> check_scenario_options(const ScenarioOptions& o) {
    if (o.start_cash && (*o.start_cash < 0 || *o.start_cash > kMaxCash)) {
        return std::format("start cash {} outside 0..{}", *o.start_cash, kMaxCash);
    }
    if (o.start_date) {
        sim::GameState probe;
        probe.year = static_cast<std::uint16_t>(std::min((*o.start_date)[0], 65535U));
        probe.month = static_cast<std::uint16_t>(std::min((*o.start_date)[1], 65535U));
        probe.day = static_cast<std::uint16_t>(std::min((*o.start_date)[2], 65535U));
        if (auto bad = probe.validate()) {
            return std::format("start date {}-{}-{}: {}", (*o.start_date)[0], (*o.start_date)[1], (*o.start_date)[2],
                               *bad);
        }
    }
    return std::nullopt;
}

save::NewGameResult new_game(const Document& doc, bool remake_only, sim::World& world, const sim::RuleOptions& rules) {
    OA4_LOG_SCOPE("editor::new_game", "map={} scenario={} remake_only={}", doc.name(), doc.av().scenario(),
                  remake_only);
    save::StartOverrides start;
    if (remake_only) {
        const ScenarioOptions options = scenario_options_from_json(doc.map_info());
        if (auto bad = check_scenario_options(options)) {
            throw EditorError("remake-only options: " + *bad);
        }
        start.cash = options.start_cash;
        start.date = options.start_date;
    }
    const unsigned scenario = doc.av().scenario();
    if (scenario < 1 || scenario > 10) {
        throw EditorError(std::format("scenario number {} outside 1..10", scenario));
    }
    save::SaveSet set = doc.to_save_set();
    try {
        return save::start_new_game(set, scenario, world, {}, rules, start);
    } catch (const formats::FormatError& e) {
        throw EditorError(e.what());
    }
}

SmokeResult smoke_run(const Document& doc, unsigned days, const sim::RuleOptions& rules) {
    OA4_LOG_SCOPE("editor::smoke_run", "map={} days={}", doc.name(), days);
    SmokeResult out;
    sim::transport::Network net = doc.network();
    net.rules = rules;
    sim::transport::TransportWorld world{net};
    try {
        const save::NewGameResult game = new_game(doc, true, world, rules);
        sim::Simulation simulation{game.av.state, world, sim::Rng{}, rules};
        simulation.attach(&net, nullptr);
        const sim::transport::Counters start = net.counters;
        while (out.days < days) {
            out.outcome = simulation.tick();
            if (out.outcome != sim::Outcome::running) {
                break;
            }
            (void)simulation.take_events();
            const sim::GameState& s = simulation.state();
            if (s.sub_tick == 0 && s.hour == 0) {
                ++out.days;
            }
        }
        const sim::GameState& s = simulation.state();
        out.moves = net.counters.moves - start.moves;
        out.arrivals = net.counters.arrivals - start.arrivals;
        out.boardings = net.counters.boardings - start.boardings;
        out.cash = s.cash;
        out.ok = out.outcome == sim::Outcome::running;
        if (!out.ok) {
            out.message = std::format("the game ended on {:04}-{:02}-{:02} after {} days (outcome {})", s.year, s.month,
                                      s.day, out.days, static_cast<int>(out.outcome));
        }
    } catch (const std::exception& e) {
        out.ok = false;
        out.message = std::format("the run stopped after {} days: {}", out.days, e.what());
    }
    if (out.ok) {
        OA4_LOG_INFO("editor.scenario", "smoke run: {} days, {} moves, cash {}", out.days, out.moves, out.cash);
    } else {
        OA4_LOG_ERROR("editor.scenario", "smoke run of {}: {}", doc.name(), out.message);
    }
    return out;
}

}  // namespace oa4::editor
