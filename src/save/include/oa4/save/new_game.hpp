#pragma once
// Starting a new game from a map (docs/spec/formats/saves.md section 11, economy.md section 12): the stored date, cash,
// scenario number, outside A-IV holder and A-IV share count of the map are overwritten, everything else starts as
// stored.

#include <cstdint>
#include <string>

#include "oa4/save/save_set.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::save {

// Per scenario 1..10: A-IV share count (DS:1A76) and the value of 5c31:D728 (0/2000/3000/2000/4000 for 1/2/3/4/>=5).
[[nodiscard]] std::uint16_t scenario_share_count(unsigned scenario);
[[nodiscard]] std::uint16_t scenario_outside_holder(unsigned scenario);

struct NewGameResult {
    AvImage av;          // the game as it starts (state + raw); write it with SaveSet::set_av
    sim::Events events;  // events of the daily run
};

// Turns the map in `set` (13 files, scenario number 1..10 from the folder name MAPnn) into the start of a new game:
// loads AV with the load rules, applies the overrides, runs the new-game money setup and the one daily run, writes
// the result back into `set` (canonical AV, network records) and makes the set a save with empty event tables.
// Throws formats::FormatError for a scenario outside 1..10.
// `rules` are the game's rule options (they change the money setup, e.g. fix.economy.stop_upkeep_size).
NewGameResult start_new_game(SaveSet& set, unsigned scenario, sim::World& world = sim::null_world(),
                             const LoadHooks& hooks = {}, const sim::RuleOptions& rules = {});

// Scenario number from a folder name such as "MAP07" or "map07" (last two digits), 0 if there is none.
[[nodiscard]] unsigned scenario_from_folder_name(const std::string& name);

}  // namespace oa4::save
