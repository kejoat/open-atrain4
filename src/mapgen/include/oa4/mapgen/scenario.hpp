#pragma once
// Stage 8 of the generator (design 4): the scenario. Name and slot are set by the blank document; this stage adds the
// start camera (on the best town, else on land, never on open water) and the remake-only start cash and date that
// `difficulty` stands for (stored in OPENA4.JSON map.remake_only, honoured by the remake and by the "scenario as save"
// export; DOSBox ignores them). The seed lives in map.generator.parameters (params.cpp), see params_from_map_info().

#include <cstdint>
#include <optional>
#include <vector>

#include "oa4/editor/document.hpp"
#include "oa4/editor/scenario.hpp"
#include "oa4/mapgen/params.hpp"
#include "oa4/mapgen/towns.hpp"

namespace oa4::mapgen {

// Start cash in units of 10 DM and the start date for a difficulty. The original starts with 12,500,000 on 1 April
// year 1; easy and hard change only the cash. Balancing values: to be tuned after play-tests (design 3).
[[nodiscard]] editor::ScenarioOptions scenario_options(Difficulty d);

// Top-left cell of a map window that centres (cx, cy) in the 448 x 432 main view at zoom 1 (14 columns, 54 rows),
// clamped to the camera limits of maps.md (x 1..111, y 0..60, y even).
struct CameraCell {
    int x = 1;
    int y = 0;
};
[[nodiscard]] CameraCell camera_centred_on(int cx, int cy) noexcept;

struct ScenarioReport {
    int focus_x = 0;  // the cell the camera looks at
    int focus_y = 0;
    bool on_town = false;  // false = a land cell near the middle of the used area
};

// Pure function of (params, document, towns); changes `doc` only through commands and set_map_info, as one undo step.
// Window 0 looks at the first town, window 1 at the second (or the first). Throws MapgenError when a command is
// refused.
ScenarioReport apply_scenario(editor::Document& doc, const Params& params, const std::vector<TownSite>& towns);

// The generator parameters stored in a map's OPENA4.JSON `map` object (map.generator.parameters, seed included), so a
// map can be regenerated or its seed shown. nullopt: the map was not generated, or the parameters do not parse.
[[nodiscard]] std::optional<Params> params_from_map_info(const save::Json& map_info);

}  // namespace oa4::mapgen
