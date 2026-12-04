#include "oa4/save/new_game.hpp"

#include <array>
#include <cctype>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/sim/clock.hpp"

namespace oa4::save {

namespace {
constexpr std::array<std::uint16_t, 10> kShareCounts{6000, 5500, 5000, 4500, 4000, 3000, 2500, 2500, 1000, 500};
}

std::uint16_t scenario_share_count(unsigned scenario) {
    return kShareCounts.at(scenario - 1);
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

NewGameResult start_new_game(SaveSet& set, unsigned scenario, sim::World& world, const LoadHooks& hooks) {
    OA4_LOG_SCOPE("start_new_game", "scenario={}", scenario);
    if (scenario < 1 || scenario > kShareCounts.size()) {
        throw formats::FormatError(std::format("new game: scenario {} outside 1..10", scenario));
    }
    set.reset_events();  // saves.md 10/11: for a map nothing overwrites the reset tables

    NewGameResult result{set.av(), {}};
    AvImage& av = result.av;
    set.read_network(av.state);
    apply_load_rules(av, hooks, true, world);

    sim::GameState& s = av.state;
    av.set_word(av::scenario, static_cast<std::uint16_t>(scenario));
    av.set_word(av::outside_holder, scenario_outside_holder(scenario));
    s.shares_held[0] = scenario_share_count(scenario);
    s.economy_phase = 1;  // events_reset
    s.share_price[0] = 500;
    av.set_word(av::counter_15fc, 0);
    // The majority-holding flags and the year-overflow bit start cleared (economy.md 12, saves.md 11).
    av.set_word(av::flags_a, 0);
    av.set_word(av::flags_b, 0);

    sim::economy::start_new_game(s, world, result.events,
                                 {.stammkapital = s.stammkapital, .profit = s.profit, .loans = s.loans});
    s.day_type = sim::clock::calendar_day_type(s);

    set.set_save(true);
    set.set_av(av, AvWriteMode::canonical);
    set.write_network(s);
    OA4_LOG_INFO("save", "new game: scenario {} '{}' cash {} date {}-{:02}-{:02}", scenario, av.name(), s.cash, s.year,
                 s.month, s.day);
    return result;
}

}  // namespace oa4::save
