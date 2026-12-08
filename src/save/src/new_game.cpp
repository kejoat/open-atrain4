#include "oa4/save/new_game.hpp"

#include <algorithm>
#include <cctype>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/sim/clock.hpp"

namespace oa4::save {

std::uint16_t scenario_share_count(unsigned scenario) {
    const std::uint16_t n = sim::economy::scenario_share_count(scenario);
    if (n == 0) {
        throw formats::FormatError(std::format("scenario {} outside 1..10", scenario));
    }
    return n;
}

std::uint16_t scenario_outside_holder(unsigned scenario) {
    switch (scenario) {
        case 1:
            return 0;
        case 2:
            return 2000;
        case 3:
            return 3000;
        case 4:
            return 2000;
        default:
            return 4000;
    }
}

ScenarioProfile scenario_profile(unsigned slot) {
    ScenarioProfile p;
    p.slot = slot;
    p.a4_shares = scenario_share_count(slot);  // throws for a slot outside 1..10
    p.outside_holder = scenario_outside_holder(slot);
    p.volume_divisor = slot == 2 || slot == 3 ? 2 : slot == 4 ? 3 : slot == 5 ? 7 : 5;
    p.news_10_34_off = slot == 5;
    return p;
}

std::vector<std::string> describe_profile(const ScenarioProfile& p) {
    std::vector<std::string> out{
        std::format("outside A-IV holder: {} shares", p.outside_holder),
        std::format("A-IV shares held at the start: {}", p.a4_shares),
        std::format("volume divisor: {}", p.volume_divisor),
    };
    if (p.news_10_34_off) {
        out.emplace_back("news 10 and 34 are switched off");
    }
    return out;
}

unsigned scenario_from_folder_name(const std::string& name) {
    std::string leaf = name;
    while (!leaf.empty() && (leaf.back() == '/' || leaf.back() == '\\')) {
        leaf.pop_back();
    }
    if (leaf.size() < 2 || std::isdigit(static_cast<unsigned char>(leaf[leaf.size() - 1])) == 0 ||
        std::isdigit(static_cast<unsigned char>(leaf[leaf.size() - 2])) == 0) {
        return 0;
    }
    return static_cast<unsigned>((leaf[leaf.size() - 2] - '0') * 10 + (leaf[leaf.size() - 1] - '0'));
}

NewGameResult start_new_game(SaveSet& set, unsigned scenario, sim::World& world, const LoadHooks& hooks,
                             const sim::RuleOptions& rules, const StartOverrides& start) {
    OA4_LOG_SCOPE("start_new_game", "scenario={}", scenario);
    if (scenario < 1 || scenario > 10) {
        throw formats::FormatError(std::format("new game: scenario {} outside 1..10", scenario));
    }
    if (start.date) {
        sim::GameState probe;
        probe.year = static_cast<std::uint16_t>(std::min((*start.date)[0], 65535U));
        probe.month = static_cast<std::uint16_t>(std::min((*start.date)[1], 65535U));
        probe.day = static_cast<std::uint16_t>(std::min((*start.date)[2], 65535U));
        if (auto bad = probe.validate()) {
            throw formats::FormatError(std::format("new game: start date {}-{}-{}: {}", (*start.date)[0],
                                                   (*start.date)[1], (*start.date)[2], *bad));
        }
    }
    set.reset_events();  // saves.md 10/11: for a map nothing overwrites the reset tables

    NewGameResult result{set.av(), {}};
    AvImage& av = result.av;
    set.read_network(av.state);
    apply_load_rules(av, hooks, true, world, rules);

    // events_reset (phase 1, A-IV price 500) runs before the files are read, so the map's AV values stand (economy.md
    // 12 step 1); the scenario's A-IV holding is set after the daily run (step 7).
    sim::GameState& s = av.state;
    av.set_word(av::scenario, static_cast<std::uint16_t>(scenario));
    av.set_word(av::outside_holder, scenario_outside_holder(scenario));
    // The sales counter DS:0x15FC is cleared in the state by economy::start_new_game (step 5); a word written here
    // would be overwritten by the decoded state on the way out. The majority-holding flags and the year-overflow bit
    // start cleared (economy.md 12, saves.md 11).
    av.set_word(av::flags_a, 0);
    av.set_word(av::flags_b, 0);

    sim::economy::start_new_game(s, world, result.events,
                                 {.stammkapital = s.stammkapital,
                                  .profit = sim::clamp_i32(s.profit),  // a map's AV value: i32
                                  .loans = s.loans,
                                  .scenario = scenario,
                                  .start_cash = start.cash,
                                  .start_date = start.date},
                                 rules);
    s.day_type = sim::clock::calendar_day_type(s, rules);

    set.set_save(true);
    set.set_av(av, AvWriteMode::canonical);
    set.write_network(s);
    OA4_LOG_INFO("save", "new game: scenario {} '{}' cash {} date {}-{:02}-{:02}", scenario, av.name(), s.cash, s.year,
                 s.month, s.day);
    return result;
}

}  // namespace oa4::save
