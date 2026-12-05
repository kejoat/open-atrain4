#pragma once
// Starting a new game from a map (docs/spec/formats/saves.md section 11, economy.md section 12): the stored date, cash,
// scenario number, outside A-IV holder and A-IV share count of the map are overwritten, everything else starts as
// stored.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "oa4/save/save_set.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::save {

// Per scenario 1..10: A-IV share count (DS:1A76) and the value of 5c31:D728 (0/2000/3000/2000/4000 for 1/2/3/4/>=5).
[[nodiscard]] std::uint16_t scenario_share_count(unsigned scenario);
[[nodiscard]] std::uint16_t scenario_outside_holder(unsigned scenario);

// What the scenario number (the slot nn of MAPnn, "scenario profile") changes in a new game (saves.md 4.2, 11, 2.6;
// city-and-market.md 4.1). Listed in the editor so the author sees what a target slot does.
struct ScenarioProfile {
    unsigned slot = 0;
    std::uint16_t outside_holder = 0;  // 5c31:D728 at the start
    std::uint16_t a4_shares = 0;       // A-IV shares held at the start (DS:1A76)
    unsigned volume_divisor = 5;       // DS:1B0A volumes divided by this on every load
    bool news_10_34_off = false;       // news 10 and 34 never fire (scenario 5)
};
// Throws formats::FormatError for a slot outside 1..10.
[[nodiscard]] ScenarioProfile scenario_profile(unsigned slot);
// One line per effect, for the editor panel and logs.
[[nodiscard]] std::vector<std::string> describe_profile(const ScenarioProfile& p);

// Remake-only start values that replace the original's fixed ones (map-editor.md E6); unset = the original's.
struct StartOverrides {
    std::optional<std::int32_t> cash{};
    std::optional<std::array<unsigned, 3>> date{};  // year, month, day
};

struct NewGameResult {
    AvImage av;          // the game as it starts (state + raw); write it with SaveSet::set_av
    sim::Events events;  // events of the daily run
};

// Turns the map in `set` (13 files, scenario number 1..10 from the folder name MAPnn) into the start of a new game:
// loads AV with the load rules, applies the overrides, runs the new-game money setup and the one daily run, writes
// the result back into `set` (canonical AV, network records) and makes the set a save with empty event tables.
// Throws formats::FormatError for a scenario outside 1..10.
// `rules` are the game's rule options (they change the money setup, e.g. fix.economy.stop_upkeep_size). `start`
// holds the remake-only cash and date of a map; a date outside the calendar throws formats::FormatError.
NewGameResult start_new_game(SaveSet& set, unsigned scenario, sim::World& world = sim::null_world(),
                             const LoadHooks& hooks = {}, const sim::RuleOptions& rules = {},
                             const StartOverrides& start = {});

// Scenario number from a folder name such as "MAP07" or "map07" (last two digits), 0 if there is none.
[[nodiscard]] unsigned scenario_from_folder_name(const std::string& name);

}  // namespace oa4::save
