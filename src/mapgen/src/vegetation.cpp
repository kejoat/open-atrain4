#include "oa4/mapgen/vegetation.hpp"

#include <algorithm>
#include <format>
#include <set>
#include <utility>
#include <vector>

#include "noise.hpp"
#include "oa4/core/log.hpp"
#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/ground.hpp"
#include "oa4/mapgen/generator.hpp"
#include "oa4/mapgen/heightfield.hpp"
#include "oa4/mapgen/random.hpp"

namespace oa4::mapgen {

namespace {

constexpr int kOffset = 16 * 512;        // keeps noise positions positive
constexpr unsigned kFieldPermille = 90;  // fields: share of the free flat land

struct Cell {
    int x = 0;
    int y = 0;
    std::int32_t level = 0;
    std::int64_t forest_noise = 0;
    std::int64_t field_noise = 0;
};

// The cell's value on a cluster noise: low frequency, 3 octaves (0..1023).
std::int64_t cluster(std::uint64_t seed, int x, int y, int period) {
    // Gain 1/2: the fine octaves tear the edges of the patches (ragged, like the shipped forests, not blobs).
    return noise::fbm(seed, x * 16 + kOffset, y * 16 + kOffset, period, 4, 1);
}

}  // namespace

VegetationReport apply_vegetation(editor::Document& doc, const Params& params, std::uint64_t seed,
                                  const std::vector<CitySite>& reserved) {
    OA4_LOG_SCOPE("mapgen::apply_vegetation", "seed={} forest_share={}", seed, params.forest_share);
    Rng rng(sub_seed(seed, Stage::vegetation));
    const std::uint64_t seed_forest = rng.next();
    const std::uint64_t seed_field = rng.next();
    const Box box = extent_box(params.extent);

    VegetationReport report;
    std::vector<Cell> cells;
    for (int y = 0; y < kGridSize; ++y) {
        for (int x = 0; x < kGridSize; ++x) {
            const editor::CellInfo info = editor::describe_cell(doc.map(), x, y);
            if (info.kind != editor::CellKind::water) {
                ++report.land_cells;
            }
            const bool kept = std::ranges::any_of(
                reserved, [&](const CitySite& c) { return c.dist2(x, y) <= (c.radius + 1) * (c.radius + 1); });
            if (info.kind == editor::CellKind::open_land && info.flat && !info.track && box.contains(x, y) && !kept) {
                cells.push_back({.x = x,
                                 .y = y,
                                 .level = info.level,
                                 .forest_noise = cluster(seed_forest, x, y, 9),
                                 .field_noise = cluster(seed_field, x, y, 9)});
            }
        }
    }
    report.flat_cells = static_cast<unsigned>(cells.size());

    // Forest: the highest values of the forest noise, as many cells as forest_share % of the land (at most 85 % of the
    // flat land, so towns keep room). Growth stage from the margin above the threshold: young at the edge, tall inside.
    const std::size_t want_forest = std::min<std::size_t>(
        static_cast<std::size_t>(report.land_cells) * params.forest_share / 100, cells.size() * 85 / 100);
    std::vector<std::size_t> order(cells.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::ranges::sort(order, [&](std::size_t a, std::size_t b) {
        return cells[a].forest_noise != cells[b].forest_noise ? cells[a].forest_noise > cells[b].forest_noise : a < b;
    });
    enum class Kind : std::uint8_t { none, forest, field };
    std::vector<Kind> kind(cells.size(), Kind::none);
    std::vector<std::int32_t> stage(cells.size(), 0);
    for (std::size_t r = 0; r < want_forest; ++r) {
        const std::size_t i = order[r];
        kind[i] = Kind::forest;
        const std::int64_t depth =
            want_forest == 0 ? 0 : static_cast<std::int64_t>(r) * 4 / static_cast<std::int64_t>(want_forest);
        std::int32_t s = static_cast<std::int32_t>(3 - depth);  // the first (densest) quarter is tall forest
        if (rng.chance(1, 4)) {
            s += rng.chance(1, 2) ? 1 : -1;
        }
        stage[i] = std::clamp(s, 0, 3);
    }

    // Fields: patches of the field noise on the free flat land.
    std::vector<std::size_t> free_cells;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        if (kind[i] == Kind::none) {
            free_cells.push_back(i);
        }
    }
    std::ranges::sort(free_cells, [&](std::size_t a, std::size_t b) {
        return cells[a].field_noise != cells[b].field_noise ? cells[a].field_noise > cells[b].field_noise : a < b;
    });
    const std::size_t want_field = free_cells.size() * kFieldPermille / 1000;
    for (std::size_t r = 0; r < want_field; ++r) {
        kind[free_cells[r]] = Kind::field;
    }

    doc.begin_bulk("generate vegetation");
    std::set<std::pair<int, int>> combos;  // (surface, level) already in the catalogue
    for (std::size_t i = 0; i < cells.size(); ++i) {
        if (kind[i] == Kind::none) {
            continue;
        }
        const Cell& c = cells[i];
        const editor::Surface surface = kind[i] == Kind::forest ? editor::Surface::forest : editor::Surface::field;
        const std::pair<int, int> combo{static_cast<int>(surface), c.level};
        // Budget guard: a surface on a level not used yet adds a stack row; stop adding variety once the budget is
        // spent.
        if (!combos.contains(combo)) {
            if (editor::catalogue_usage(doc.map()).db_used >= kVegetationStackBudget) {
                ++report.skipped_budget;
                continue;
            }
            combos.insert(combo);
        }
        const editor::SurfacePlan plan = editor::surface_commands(doc.map(), c.x, c.y, surface, stage[i], {});
        if (!plan.ok()) {
            OA4_LOG_ERROR("mapgen", "vegetation: cell ({}, {}) refused: refusal {}", c.x, c.y,
                          static_cast<int>(plan.refusal));
            doc.rollback();
            throw MapgenError(std::format("generator bug: vegetation refused at ({}, {})", c.x, c.y));
        }
        for (const editor::Command& command : plan.commands) {
            const editor::Result r = doc.execute(command);
            if (!r.ok()) {
                OA4_LOG_ERROR("mapgen", "vegetation: command at ({}, {}) refused: {}", c.x, c.y, r.message);
                doc.rollback();
                throw MapgenError(
                    std::format("generator bug: vegetation command at ({}, {}): {}", c.x, c.y, r.message));
            }
        }
        (kind[i] == Kind::forest ? report.forest_cells : report.field_cells) += 1;
    }
    doc.commit();
    report.stacks_in_use = editor::catalogue_usage(doc.map()).db_used;
    OA4_LOG_INFO("mapgen",
                 "vegetation: {} land, {} flat, {} forest, {} field cells, {} skipped by the budget, {} stacks in use",
                 report.land_cells, report.flat_cells, report.forest_cells, report.field_cells, report.skipped_budget,
                 report.stacks_in_use);
    return report;
}

}  // namespace oa4::mapgen
