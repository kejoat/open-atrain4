#pragma once
// Stage 5 of the generator (design 4): towns and villages. A town is a blob of small houses (0xBD) and apartment
// blocks (0xBC) around office towers (0x98..0x9F) that grow by their target storeys, as the game's own town growth
// builds them (city-and-market.md 1.5). Placement: flat land near water, spaced apart. Towers are unprotected (no
// subsidiary entry: the player does not own them). There is no road network inside a town: the game's towns have none
// and tracks belong to the network option (G5). Groves of forest grow near the towns when vegetation is on.

#include <cstdint>
#include <vector>

#include "oa4/editor/document.hpp"
#include "oa4/mapgen/heightfield.hpp"
#include "oa4/mapgen/params.hpp"

namespace oa4::mapgen {

struct TownSite {
    int x = 0;  // centre cell
    int y = 0;
    unsigned size_class = 0;  // 0 village, 1 town, 2 city
    unsigned cells = 0;       // cells built (houses, blocks, towers)
    unsigned towers = 0;
    int plaza_x = 0;  // city: the 6 x 6 plaza kept open spans x..x+5, y..y+5 (at the rim, towards the nearest town)
    int plaza_y = 0;
    std::vector<int> streets{};  // cells (y * 128 + x) a city keeps open for its street grid (#449)
};

// Spacing of the street lattice in a city (cells between two parallel streets + 1).
inline constexpr int kStreetSpacing = 8;

struct TownReport {
    std::vector<TownSite> towns{};  // in placement order: the first is the best site (the camera goes there)
    unsigned house_cells = 0;
    unsigned apartment_cells = 0;
    unsigned tower_cells = 0;
    unsigned protected_towers = 0;  // towers the player owns at the start (subsidiary entry)
    unsigned business_cells = 0;    // shops, hotels, offices (single-cell business sprites of the town growth)
    unsigned park_cells = 0;        // city parks (park tool sprites)
    unsigned grove_cells = 0;       // forest next to the towns (only with vegetation on)
    unsigned skipped_budget = 0;    // cells left open by the catalogue budget guard
    unsigned stacks_in_use = 0;
};

// Stacks the stage may bring the catalogue to; the network option (G5) keeps the rest for tracks.
inline constexpr unsigned kTownStackBudget = 480;

// Pure function of (params, seed, the terrain and vegetation in `doc`); changes `doc` only through commands, as one
// undo step. Throws MapgenError when a command is refused.
// `reserved`: the plateau of the main city (#449); the first city grows there and gets a street lattice.
TownReport apply_towns(editor::Document& doc, const Params& params, std::uint64_t seed,
                       const std::vector<CitySite>& reserved = {});

}  // namespace oa4::mapgen
