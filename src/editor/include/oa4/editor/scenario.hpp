#pragma once
// Scenario settings (docs/design/map-editor.md 4.9, E6; roadmap M9.9). The AV fields the original keeps at a new game
// are edited by commands (commands.hpp); the values only the remake honours live in the `map` object of OPENA4.JSON:
//
//   "remake_only": {"start_cash": 5000000, "start_date": {"year": 3, "month": 1, "day": 1}, "dosbox_ignores": true}
//   "description": {"de": "...", "en": "...", "dosbox_ignores": true}
//
// DOSBox (the original) overwrites date and cash at every new game and has no description, so those fields carry the
// "dosbox_ignores" marker; the editor shows which variant a start uses and the validator reports R-REMAKE-OPTIONS.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "oa4/editor/document.hpp"
#include "oa4/save/new_game.hpp"

namespace oa4::editor {

struct ScenarioOptions {
    std::optional<std::int32_t> start_cash{};             // units of 10 DM; the original's start is 12,500,000
    std::optional<std::array<unsigned, 3>> start_date{};  // year, month, day; the original's start is 1 April year 1
    std::string description_de{};
    std::string description_en{};
    [[nodiscard]] bool empty() const noexcept {
        return !start_cash && !start_date && description_de.empty() && description_en.empty();
    }
    [[nodiscard]] bool operator==(const ScenarioOptions&) const = default;
};

// Reads the options of a `map` object. Malformed values are skipped and named in `problems` (and logged).
[[nodiscard]] ScenarioOptions scenario_options_from_json(const save::Json& map_info,
                                                         std::vector<std::string>* problems = nullptr);
// Returns `map_info` with the option keys replaced (removed when `options` is empty); every other key is kept.
[[nodiscard]] save::Json scenario_options_to_json(save::Json map_info, const ScenarioOptions& options);
// Range check: cash 0..2,000,000,000 units, a calendar date in years 1..999. nullopt = valid, else the reason.
[[nodiscard]] std::optional<std::string> check_scenario_options(const ScenarioOptions& options);

// The new game the remake starts from this document (saves.md 11). With `remake_only` = false the vanilla rules run
// and the options are ignored (what DOSBox does); with true the cash and date options of the document are honoured.
// Throws EditorError for a document without a scenario number or invalid options.
[[nodiscard]] save::NewGameResult new_game(const Document& doc, bool remake_only, sim::World& world = sim::null_world(),
                                           const sim::RuleOptions& rules = {});

// Headless smoke run (roadmap M9.10, `openA4-cli map validate --days N`): the remake's new game from the document
// (remake-only options honoured) and then `days` game days of the transport and economy model on a copy of the map's
// network (vehicles, stations, junctions; the town model is not run). The document does not change.
struct SmokeResult {
    bool ok = false;
    unsigned days = 0;  // days completed
    sim::Outcome outcome = sim::Outcome::running;
    std::string message{};    // why it failed (exception text or the game outcome), with the date
    std::uint64_t moves = 0;  // transport counters over the run
    std::uint64_t arrivals = 0;
    std::uint64_t boardings = 0;
    std::int64_t cash = 0;  // at the end
};
[[nodiscard]] SmokeResult smoke_run(const Document& doc, unsigned days, const sim::RuleOptions& rules = {});

}  // namespace oa4::editor
