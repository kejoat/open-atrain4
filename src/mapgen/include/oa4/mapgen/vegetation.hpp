#pragma once
// Stage 4 of the generator (design 4): forests with growth stages and fields on flat open land. Only flat, free cells
// are painted (the ground tool's rule: slopes, water, tracks and buildings never carry a surface). The catalogue
// budget is guarded so the 511-stack limit cannot be hit.

#include <cstdint>

#include "oa4/editor/document.hpp"
#include "oa4/mapgen/heightfield.hpp"
#include "oa4/mapgen/params.hpp"

namespace oa4::mapgen {

struct VegetationReport {
    unsigned land_cells = 0;  // cells that are not water
    unsigned flat_cells = 0;  // flat open land that could take a surface
    unsigned forest_cells = 0;
    unsigned field_cells = 0;
    unsigned skipped_budget = 0;  // cells left open by the catalogue budget guard
    unsigned stacks_in_use = 0;   // DB rows in use afterwards
};

// Stacks the stage may bring the catalogue to (511 rows exist; the later stages need room for towns and tracks).
inline constexpr unsigned kVegetationStackBudget = 440;

// Pure function of (params, seed, the terrain in `doc`); changes `doc` only through commands, as one undo step.
// Throws MapgenError when a command is refused.
// `reserved`: the plateaus kept free for the main city (#449); no forest or field there.
VegetationReport apply_vegetation(editor::Document& doc, const Params& params, std::uint64_t seed,
                                  const std::vector<CitySite>& reserved = {});

}  // namespace oa4::mapgen
